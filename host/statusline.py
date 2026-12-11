"""Claude Code status line: pass the session's figures to the bridge and print a short usage summary.

Claude Code sends a JSON description of the session on stdin. Only what the screen shows is kept.
Never starts the bridge, never fails: with nothing to say it prints the model's name.
"""
import json
import sys
import urllib.request

URL = "http://127.0.0.1:47653/statusline"


def pick(data, *path):
    for key in path:
        data = data.get(key) if isinstance(data, dict) else None
    return data


def summary(data):
    parts = []
    for key, label in (("five_hour", "session"), ("seven_day", "week")):
        used = pick(data, "rate_limits", key, "used_percentage")
        if isinstance(used, (int, float)):
            parts.append(f"{label} {used:.0f}%")
    return " | ".join(parts) or str(pick(data, "model", "display_name") or "")


def main():
    try:
        data = json.loads(sys.stdin.buffer.read())
    except ValueError:
        return
    print(summary(data))
    keep = {k: data.get(k) for k in ("session_id", "model", "context_window", "cost", "rate_limits")}
    try:
        req = urllib.request.Request(URL, data=json.dumps(keep).encode(), headers={"Content-Type": "application/json"})
        urllib.request.build_opener(urllib.request.ProxyHandler({})).open(req, timeout=0.5).read()
    except Exception:
        pass


if __name__ == "__main__":
    main()
