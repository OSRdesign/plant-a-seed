"""Command hook for SessionStart and UserPromptSubmit: start the bridge if needed, forward the event.

Always exits 0 and prints nothing, so it can never block or alter a session.
"""
import subprocess
import sys
import time
import urllib.request
from pathlib import Path

URL = "http://127.0.0.1:47653/event"


def post(body):
    req = urllib.request.Request(URL, data=body, headers={"Content-Type": "application/json"})
    opener = urllib.request.build_opener(urllib.request.ProxyHandler({}))
    opener.open(req, timeout=1).read()


def start_bridge():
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
    try:
        post(body)
    except Exception:
        try:
            start_bridge()
            time.sleep(1)
            post(body)
        except Exception:
            pass


if __name__ == "__main__":
    main()
