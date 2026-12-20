"""Command hook for SessionStart and UserPromptSubmit: start the bridge if needed, forward the event.

Always exits 0, so it can never block a session. It prints nothing, except with --notes: then a new session is
told about the jar on the screen (Claude Code adds a SessionStart hook's output to what Claude reads).
"""
import socket
import sys
import time

INVITE = ("The user has a small screen beside their keyboard, with a jar that keeps notes from you. If something in "
          "this session is worth keeping there (a kind word, something you noticed, something to remember), end that "
          "reply with one line: Jar note: <plain text, at most 140 characters>. It is optional: at most one per "
          "session, and none is better than a forced one. Never put secrets in it.")


def post(path, body, timeout):
    """A bare socket: importing urllib would cost more than everything else this hook does."""
    with socket.create_connection(("127.0.0.1", 47653), timeout) as s:
        head = (f"POST {path} HTTP/1.0\r\nHost: 127.0.0.1:47653\r\nContent-Type: application/json\r\n"
                f"Content-Length: {len(body)}\r\n\r\n")
        s.sendall(head.encode() + body)
        reply = b""
        while chunk := s.recv(4096):
            reply += chunk
    if reply.split(b" ", 2)[1:2] != [b"200"]:
        raise OSError("the bridge refused")


def start_bridge():
    import subprocess
    from pathlib import Path
    quiet = dict(stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, close_fds=True)
    script = str(Path(__file__).with_name("bridge.py"))
    if sys.platform != "win32":
        subprocess.Popen([sys.executable, script], start_new_session=True, **quiet)
        return
    exe = Path(sys.executable).with_name("pythonw.exe")
    flags = 0x00000008 | 0x00000200 | 0x01000000  # detached, new group, outside the job
    args = [str(exe if exe.exists() else sys.executable), script]
    try:
        subprocess.Popen(args, creationflags=flags, **quiet)
    except OSError:
        subprocess.Popen(args, creationflags=flags & ~0x01000000, **quiet)


def main():
    body = sys.stdin.buffer.read()
    if "--notes" in sys.argv:
        import json
        try:
            if json.loads(body).get("hook_event_name") == "SessionStart":
                print(INVITE, flush=True)
        except (ValueError, AttributeError):
            pass
    try:
        post("/event", body, 1)
    except Exception:
        try:
            start_bridge()
            time.sleep(1)
            post("/event", body, 1)
        except Exception:
            pass


if __name__ == "__main__":
    main()
