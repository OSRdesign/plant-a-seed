"""Background bridge between Claude Code hooks (HTTP on localhost) and the dongle (serial).

POST /event       any hook payload: updates what the dongle shows, and stops Claude if the brake was pulled
POST /permission  a PermissionRequest payload: waits for the button, answers the hook
POST /statusline  the status line's session figures (usage limits, model, cost)
POST /status      how the screen is reached: usb, bluetooth or not at all
POST /quit        stop the bridge
"""
import json
import os
import threading
import time
import unicodedata
import uuid
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from types import SimpleNamespace

import serial

from away import Away, idle_seconds
from blelink import BleLink, name_of
from device import find_ports, open_dongle
from notes import Jar
from pcstats import Sampler
from ribbon import Ribbon
from usage import Usage

HOST, PORT = "127.0.0.1", 47653
ASK_SECONDS = 20          # then the question goes back to the PC
MAX_ASK_CHARS = 240       # longer requests cannot be approved on the tiny screen
MAX_ASK_LINES = 14        # nor can taller ones: everything must scroll past before the timeout
STATS_FILE = Path(__file__).parent / "stats.json"
NEVER_ASK = {"AskUserQuestion", "ExitPlanMode"}  # these need the real dialog

lock = threading.RLock()
link = None               # serial port
sent = {}                 # tag -> the last line of that kind this link has had
sessions = {}             # session_id -> {state, title, detail, at}
projects = {}             # session_id -> folder name first seen (later cwds may be subfolders)
question = None           # {id, event, answer, session}
shown = None              # a question a display-only board shows while you answer on the PC: {id, session}
watching = False          # is the monitor page on screen?
own = {}                  # session_id -> what the session itself (not its subagents) is doing
crew = {}                 # session_id -> {agent_id: what that subagent is doing}
BRAKE_SECONDS = 600       # a pulled brake lets go after this, or at your next prompt
braked = {}               # session_id -> when the brake was pulled on the screen
STOPPED = "Stopped by the user with the brake on the companion screen."
QUIET = ("idle", "sleep", "done")  # states in which nothing is being worked on
ANSWERED = ("Stop", "PostToolUse", "PostToolUseFailure", "UserPromptSubmit", "SessionEnd")  # the PC dialog is over
CHANGES_ONLY = ("S", "T", "U", "F", "J", "R", "W", "A", "G")  # screen lines that need not be said twice
MAX_ROWS = 8              # sessions and subagents listed on the CYD
LONG_TASK = 300           # seconds of work after which finishing is worth a bigger signal
FULL_CONTEXT = 80         # percent
context = {}              # session_id -> context used, to signal only when it crosses the line
visited = ""              # the last date a prompt was sent: that is what grows the garden
ask_lock = threading.Lock()
stats = {"done": 0, "tools": 0, "allow": 0, "deny": 0}
usage = Usage()
jar = Jar()
ribbon = Ribbon()
away = Away()


def clean(text, limit):
    """ASCII only, no protocol characters. Returns (text, lossless)."""
    text = str(text).replace("\r", "").replace("\t", "  ")
    cut = len(text) > 8 * limit  # no point in converting a whole file to keep a few characters of it
    text = text[:8 * limit]
    out, lossless = [], True
    for ch in unicodedata.normalize("NFKD", text):
        if unicodedata.combining(ch):
            continue
        if ch == "\n":
            out.append("\x1f")
        elif " " <= ch <= "~":
            out.append(ch)
        else:
            out.append("?")
            lossless = False
    joined = "".join(out)
    return joined[:limit], lossless and not cut and len(joined) <= limit


def send(*fields, changed_only=False):
    """One line to the screen. With changed_only, a line it already has is not said again."""
    with lock:
        if not link:
            return
        line = "\t".join(str(f) for f in fields) + "\n"
        tag = str(fields[0])
        if tag in CHANGES_ONLY:
            if changed_only and sent.get(tag) == line:
                return
            sent[tag] = line
        try:
            link.write(line.encode())
        except (serial.SerialException, OSError):
            drop()


def drop():
    global link
    with lock:
        if question:  # nothing is approved over a lost link: back to the computer at once
            question["event"].set()
        if link:
            try:
                link.close()
            except Exception:
                pass
        link = None
        sent.clear()


def age_sessions():
    """Forget silent sessions; a finished one settles down, an idle one falls asleep."""
    now = time.time()
    for sid in [k for k, v in sessions.items() if now - v["at"] > 3600]:
        del sessions[sid]
    for v in sessions.values():
        if v["state"] in ("done", "oops") and now - v["at"] > 20:
            v.update(state="idle", title="Ready", detail="your turn")
        elif v["state"] == "idle" and now - v["at"] > 600:
            v.update(state="sleep", title="zzz", detail="")


def current():
    """The most interesting session: busy ones first, then the latest."""
    age_sessions()
    if not sessions:
        return {"state": "sleep", "title": "zzz", "detail": "waiting for Claude"}
    busy = lambda v: v["state"] not in QUIET
    return max(sessions.values(), key=lambda v: (v["state"] == "ask", busy(v), v["at"]))


def rows():
    """Each session, most urgent first, followed by its subagents: (depth, state, name, activity, seconds)."""
    now = time.time()
    for store in (own, crew):
        for sid in [k for k in store if k not in sessions]:
            del store[sid]
    out = []
    urgent = lambda s: (sessions[s]["state"] == "ask", sessions[s]["state"] not in QUIET,
                        sessions[s]["at"])
    for sid in sorted(sessions, key=urgent, reverse=True):
        whole, mine = sessions[sid], own.get(sid)
        v = whole if not mine or whole["state"] in ("ask", "idle", "sleep") else mine
        agents = crew.get(sid, {})
        for aid in [k for k, a in agents.items() if now - a["at"] > 1800]:
            del agents[aid]  # its end was never reported
        out.append((0, v["state"], projects.get(sid) or "session", f'{v["title"]} {v["detail"]}'.strip(),
                    int(now - (mine or whole).get("since", whole["at"]))))
        out += [(1, a["state"], a["name"], f'{a["title"]} {a["detail"]}'.strip(), int(now - a["since"]))
                for a in agents.values()]
    return out[:MAX_ROWS]


def send_rows(changed_only=False):
    """Only the CYD reads this: one field per row, its parts separated by 0x1F."""
    send("A", *("\x1f".join((str(d), state, clean(name.replace("\n", " "), 16)[0].replace("\x1f", " "),
                             clean(what, 30)[0].replace("\x1f", " "), str(secs)))
                for d, state, name, what, secs in rows()), changed_only=changed_only)


def track(p, event, sid):
    """Follow subagents. Returns True when the event is only about the list."""
    aid = p.get("agent_id")
    if not aid:
        return False
    agents = crew.setdefault(sid, {})
    if event == "SubagentStop":
        agents.pop(aid, None)
        return True
    if event not in ("SubagentStart", "PreToolUse", "PostToolUse", "PostToolUseFailure"):
        return False
    now = time.time()
    a = agents.setdefault(aid, {"name": str(p.get("agent_type") or "agent").split(":")[-1], "since": now,
                                "state": "think", "title": "Thinking", "detail": ""})
    a["at"] = now
    if event == "PreToolUse":
        a["state"], a["title"], a["detail"] = describe(p.get("tool_name", ""), p.get("tool_input"))
    elif event != "SubagentStart":
        a.update(state="think", title="Thinking", detail="")
    if sid not in sessions:
        sessions[sid] = {"state": "think", "title": "Working", "detail": "", "at": now}
    return event == "SubagentStart"


def working(sid):
    return sessions[sid]["state"] not in QUIET or bool(crew.get(sid))


def pull_brake():
    """Stop everything that is working now: each session is stopped at its next step."""
    for sid in sessions:
        if working(sid):
            braked[sid] = time.time()
    refresh(full=True)


def brake(p, event, sid):
    """The hook answer that stops this session, or None. A subagent's stop ends only that subagent, so the brake
    stays on until the session itself has been stopped (or you send a new prompt)."""
    if event in ("UserPromptSubmit", "SessionStart", "SessionEnd") or time.time() - braked.get(sid, 0) > BRAKE_SECONDS:
        braked.pop(sid, None)
        return None
    if event not in ("PreToolUse", "PostToolUse", "PostToolUseFailure") or (p.get("agent_id") and event != "PreToolUse"):
        return None
    reply = {"continue": False, "stopReason": STOPPED}
    if event == "PreToolUse":  # stopping alone would let this call run
        reply["hookSpecificOutput"] = {"hookEventName": "PreToolUse", "permissionDecision": "deny",
                                       "permissionDecisionReason": STOPPED}
    if p.get("agent_id"):
        crew.get(sid, {}).pop(p["agent_id"], None)
    else:
        sessions[sid] = {"state": "idle", "title": "Stopped", "detail": "from the screen", "at": time.time()}
        own.pop(sid, None)
        crew.pop(sid, None)
    return reply


def send_recap(changed_only=False):
    """What happened while you were away; the CYD shows it at your first touch."""
    names = [projects.get(sid) or "a session" for sid, v in sessions.items() if sid != "demo" and
             (v["state"] == "ask" or (question and question["session"] == sid))]
    number, *rest = away.fields(names)
    if rest:
        rest[2], rest[3] = clean(rest[2], 40)[0], clean(rest[3], 30)[0]
    send("W", number, *rest, changed_only=changed_only)


def refresh(full=False):
    """Everything the screen shows. Unless full, only the lines that changed since it last had them."""
    v = current()
    title, detail = v["title"], v["detail"]
    if any(s is v and sid in braked and working(sid) for sid, s in sessions.items()):
        title, detail = "Stopping", "at the next step"
    only = not full
    send("S", v["state"], clean(title, 13)[0], clean(detail, 140)[0], len(sessions), changed_only=only)
    send("T", stats["done"], stats["tools"], stats["allow"], stats["deny"], changed_only=only)
    send("U", *usage.fields(clean), changed_only=only)  # only the CYD's screen reads this one, and the next
    send("F", *usage.forecast_fields(), changed_only=only)
    send("J", *jar.head(), changed_only=only)  # the screen asks with J? when it lacks the newest note
    send("R", *ribbon.fields(), changed_only=only)
    send_recap(only)
    send_rows(only)
    now = time.localtime()
    day = time.strftime("%Y%m%d", now)
    send("G", day, now.tm_hour, int(visited == day), changed_only=only)


def save_stats():
    try:
        STATS_FILE.write_text(json.dumps(stats))
    except OSError:
        pass


def project(payload):
    name = os.path.basename(str(payload.get("cwd", "")).rstrip("\\/"))
    if not name:
        return projects.get(payload.get("session_id", "?"), "")
    return projects.setdefault(payload.get("session_id", "?"), name)


def header(payload, tool):
    """'project: Tool' in the 22 characters the yellow bar has."""
    tool = clean(tool.split("__")[-1], 10)[0]
    name = clean(project(payload), 100)[0]
    room = 22 - len(tool) - 2
    if len(name) > room:
        name = name[:room - 1] + "~"
    return f"{name}: {tool}" if name else tool


def describe(tool, data):
    """(animation, title, detail) for a tool call."""
    data = data if isinstance(data, dict) else {}
    name = os.path.basename(str(data.get("file_path") or data.get("notebook_path") or ""))
    if tool in ("Edit", "Write", "NotebookEdit"):
        return "type", "Coding", name
    if tool == "Read":
        return "read", "Reading", name
    if tool in ("Grep", "Glob", "ToolSearch"):
        return "search", "Searching", data.get("pattern") or data.get("query") or ""
    if tool in ("Bash", "PowerShell"):
        return "run", "Running", data.get("description") or data.get("command") or ""
    if tool in ("WebFetch", "WebSearch"):
        return "web", "Browsing", data.get("query") or data.get("url") or ""
    if tool in ("Agent", "Task", "Workflow"):
        return "agents", "Delegating", data.get("description") or ""
    if tool == "AskUserQuestion":
        return "ask", "Question!", "answer on the PC"
    return "think", "Working", tool.split("__")[-1]


def on_context(p):
    """Signal once when a session's context passes FULL_CONTEXT (again after it has been summarised)."""
    window = p.get("context_window")
    used = window.get("used_percentage") if isinstance(window, dict) else None
    if not isinstance(used, (int, float)):
        return
    sid = p.get("session_id", "?")
    if used >= FULL_CONTEXT > context.get(sid, 0):
        send("E", "context")
    context[sid] = used


def answered_elsewhere(sid, event):
    """The session went on, so its question was answered on the PC: take the card off the screen."""
    global shown
    if event not in ANSWERED:
        return
    if question and question["session"] == sid:
        send("X", question["id"])  # it was answered somewhere else
        question["event"].set()
    if shown and shown["session"] == sid:
        send("X", shown["id"])  # answered on the PC: take the card off the display
        shown = None


def status_for(event, p):
    """(state, title, detail) for an event that changes what a session is doing, else None."""
    if event == "SessionStart":
        return "idle", "Hello!", os.path.basename(p.get("cwd", ""))
    if event in ("UserPromptSubmit", "PostToolUse"):
        return "think", "Thinking", ""
    if event == "PreToolUse":
        return describe(p.get("tool_name", ""), p.get("tool_input"))
    if event == "PostToolUseFailure":
        return "oops", "Oops", p.get("tool_name", "") + " failed"
    if event == "Stop":
        return "done", "Done!", "your turn"
    if event == "Notification" and p.get("notification_type") in ("permission_prompt", "elicitation_dialog",
                                                                 "agent_needs_input"):
        return "ask", "Need you!", "look at the PC"
    return None


def finished(p, sid):
    """A session's turn is over: count it, and keep it for the summary and the jar."""
    stats["done"] += 1
    save_stats()
    if sid != "demo":
        away.done(project(p))
    jar.add(p.get("last_assistant_message"), project(p))


def on_event(p):
    global visited
    event, sid = p.get("hook_event_name"), p.get("session_id", "?")
    with lock:
        if event == "UserPromptSubmit" and sid != "demo":
            visited = time.strftime("%Y%m%d")
            if idle_seconds() is None:  # else the keyboard tells; a scheduled prompt is not you
                away.user()
        project(p)  # remember the folder as early as possible
        answered_elsewhere(sid, event)
        stop = brake(p, event, sid)
        if stop:
            refresh()
            return stop
        if track(p, event, sid):
            refresh()
            return
        if event == "SessionEnd":
            sessions.pop(sid, None)
            refresh()
            return
        if p.get("agent_id") and event == "Stop":
            return
        new = status_for(event, p)
        if not new:
            return
        if event == "PreToolUse":
            stats["tools"] += 1
        elif event == "Stop":
            finished(p, sid)
        state, title, detail = new
        now = time.time()
        long_done = event == "Stop" and sid in own and now - own[sid]["since"] >= LONG_TASK
        sessions[sid] = {"state": state, "title": title, "detail": detail, "at": now}
        if not p.get("agent_id"):
            turn = event in ("SessionStart", "UserPromptSubmit", "Stop") or sid not in own
            own[sid] = {"state": state, "title": title, "detail": detail, "since": now if turn else own[sid]["since"]}
        refresh()
        if long_done:
            send("E", "long")  # after the status, so that it replaces the ordinary "done" signal


def on_permission(p):
    """Return the hook's JSON answer, or {} to let the normal dialog appear."""
    global question, shown
    tool, data = p.get("tool_name", ""), p.get("tool_input") or {}
    if p.get("session_id", "?") in braked:
        return {"hookSpecificOutput": {"hookEventName": "PermissionRequest",
                                       "decision": {"behavior": "deny", "message": STOPPED}}}
    if tool in NEVER_ASK or not link or not ask_lock.acquire(blocking=False):
        return {}
    try:
        raw = (data.get("command") or data.get("file_path") or data.get("url")
               or json.dumps(data, ensure_ascii=False))
        text, complete = clean(raw, MAX_ASK_CHARS)
        # 20 columns is a safe estimate for 26 with wrapping at spaces
        complete = complete and sum(len(part) // 20 + 1 for part in text.split("\x1f")) <= MAX_ASK_LINES
        q = {"id": uuid.uuid4().hex[:8], "event": threading.Event(), "answer": "pc",
             "session": p.get("session_id", "?")}
        with lock:
            question = q
            send("P", q["id"], header(p, tool), text, int(complete), ASK_SECONDS)
        q["event"].wait(ASK_SECONDS + 2)
        with lock:
            question = None
            answer = q["answer"]
            if answer == "allow" and not complete:
                answer = "pc"
            if answer in ("allow", "deny"):
                stats[answer] += 1
                save_stats()
            elif answer == "show":  # a display-only board: the card stays up until the PC dialog is answered
                shown = q
            else:
                send("X", q["id"])
            refresh(full=True)
        if answer not in ("allow", "deny"):
            return {}
        decision = {"behavior": answer}
        if answer == "deny":
            decision["message"] = "Denied with the button on the USB dongle."
        return {"hookSpecificOutput": {"hookEventName": "PermissionRequest", "decision": decision}}
    finally:
        ask_lock.release()


def doing():
    """What this moment is, for the day's strip: "wait" (for you), "work" or None."""
    age_sessions()  # a finished one stops waiting for you after ten minutes
    real = [v for sid, v in sessions.items() if sid != "demo"]
    if (question and question["session"] != "demo") or any(v["state"] == "ask" for v in real):
        return "wait"
    if any(v["state"] not in QUIET for v in real):
        return "work"
    if any(v["state"] == "done" or v["title"] == "Ready" for v in real):
        return "wait"
    return None


def ribbon_loop():
    last = time.time()
    while True:
        time.sleep(2)
        now = time.time()
        try:
            with lock:
                ribbon.add(doing(), min(now - last, 5), now)  # a computer that slept did not work all that time
                away.tick(idle_seconds(), usage.fields(clean)[0], now)
        except Exception:
            pass  # one bad turn must not end the thread (there is nowhere to print it)
        last = now


def handle_line(parts):
    """A line from the screen. Called under the lock."""
    global watching
    if len(parts) == 3 and parts[0] == "D" and question and parts[1] == question["id"]:
        question["answer"] = parts[2]
        question["event"].set()
        if parts[2] not in ("pc", "show"):  # "pc" is also what a timeout sends
            away.user()
    if parts == ["B"]:
        away.user()
        pull_brake()
    if parts == ["W!"]:
        away.dismiss()
        send_recap()
    if parts == ["J?"]:
        for message in jar.messages(clean):
            send("N", *message)
    if len(parts) == 2 and parts[0] == "V":
        watching = parts[1] == "monitor"


def serial_step(s):
    """One turn of serial_loop; `s` is what it remembers between turns."""
    global link, watching
    if not link:
        port = open_dongle()
        if not port:
            time.sleep(2)
            return
        with lock:
            link, watching = port, False
            sent.clear()
            s.known = {p.device for p in find_ports()}
            send("PAGE?")
            refresh(full=True)
    try:
        line = link.readline().decode("ascii", "replace").strip()
    except (serial.SerialException, OSError, AttributeError):
        drop()
        return
    parts = line.split("\t")
    with lock:
        handle_line(parts)
    if len(parts) == 2 and parts[0] == "V":
        s.sampled = 0.0  # a page change: fresh figures at once
    # A cable plugged in while on Bluetooth takes over.
    if isinstance(link, BleLink) and time.time() - s.looked > 5:
        s.looked = time.time()
        ports = {p.device for p in find_ports()}
        if ports - s.known:
            drop()
        s.known = ports
        if not link:
            return
    if time.time() - s.sampled >= 1:
        s.sampled = time.time()
        try:
            send("M", *s.sampler.sample(watching))
        except Exception:  # a sensor that fails costs this line only, not the link
            pass
    with lock:
        if time.time() - s.last > 5:
            s.last = time.time()
            if not question:
                refresh(full=True)


def serial_loop():
    """Keep the port open, read button answers, refresh the screen."""
    s = SimpleNamespace(last=0.0, sampled=0.0, looked=0.0, known=set(), sampler=Sampler())
    while True:
        try:
            serial_step(s)
        except Exception:  # Bluetooth, psutil...: start over with a new link rather than freeze the screen for good
            try:
                drop()
            except Exception:
                pass
            time.sleep(2)


class Handler(BaseHTTPRequestHandler):
    def do_POST(self):
        # Web pages can reach localhost: refuse anything a browser would send.
        if self.headers.get("Origin") or self.headers.get("Host") != f"{HOST}:{PORT}" \
                or "application/json" not in self.headers.get("Content-Type", ""):
            self.send_error(403)
            return
        try:
            body = self.rfile.read(int(self.headers.get("Content-Length", 0)))
            payload = json.loads(body or b"{}")
        except ValueError:
            self.send_error(400)
            return
        if self.path == "/permission":
            reply = on_permission(payload)
        elif self.path == "/event":
            reply = on_event(payload) or {}
        elif self.path == "/statusline":
            with lock:
                usage.update(payload)
                send("U", *usage.fields(clean), changed_only=True)
                send("F", *usage.forecast_fields(), changed_only=True)
                on_context(payload)
            reply = {}
        elif self.path == "/status":
            current_link = link
            kind = None if not current_link else "bluetooth" if isinstance(current_link, BleLink) else "usb"
            reply = {"link": kind, "sessions": len(sessions)}
            if kind == "bluetooth":
                reply["board"] = name_of(current_link.address)
        elif self.path == "/quit":
            reply = {}
            threading.Thread(target=self.server.shutdown, daemon=True).start()
        else:
            self.send_error(404)
            return
        out = json.dumps(reply).encode()
        self.send_response(200)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(out)))
        self.end_headers()
        self.wfile.write(out)

    def log_message(self, *args):
        pass


class Server(ThreadingHTTPServer):
    allow_reuse_address = False  # on Windows reuse would let two bridges run
    daemon_threads = True


def main():
    try:
        stats.update(json.loads(STATS_FILE.read_text()))
    except (OSError, ValueError):
        pass
    try:
        server = Server((HOST, PORT), Handler)
    except OSError:
        return  # already running
    threading.Thread(target=serial_loop, daemon=True).start()
    threading.Thread(target=ribbon_loop, daemon=True).start()
    server.serve_forever()
    save_stats()
    drop()


if __name__ == "__main__":
    main()
