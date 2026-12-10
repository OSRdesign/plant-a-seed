"""Show every state on the dongle, then ask a pretend permission question.

Nothing is executed: the demo only reports which button answer came back.
"""
import json
import subprocess
import sys
import time
import urllib.request
from pathlib import Path

BASE = "http://127.0.0.1:47653"
opener = urllib.request.build_opener(urllib.request.ProxyHandler({}))


def post(path, payload, timeout=30):
    req = urllib.request.Request(BASE + path, json.dumps(payload).encode(), {"Content-Type": "application/json"})
    return json.loads(opener.open(req, timeout=timeout).read())


def event(name, **extra):
    post("/event", {"hook_event_name": name, "session_id": "demo", **extra})


def main():
    # The hook starts the bridge if it is not running yet.
    subprocess.run([sys.executable, str(Path(__file__).with_name("hook.py"))],
                   input=json.dumps({"hook_event_name": "SessionStart", "session_id": "demo", "cwd": "demo"}).encode())
    time.sleep(3)
    steps = [("UserPromptSubmit", {}),
             ("PreToolUse", {"tool_name": "Read", "tool_input": {"file_path": "README.md"}}),
             ("PreToolUse", {"tool_name": "Grep", "tool_input": {"pattern": "TODO"}}),
             ("PreToolUse", {"tool_name": "Edit", "tool_input": {"file_path": "main.cpp"}}),
             ("PreToolUse", {"tool_name": "Bash", "tool_input": {"description": "Run the tests"}}),
             ("PreToolUse", {"tool_name": "WebSearch", "tool_input": {"query": "ESP32-S3 sprites"}}),
             ("PreToolUse", {"tool_name": "Agent", "tool_input": {"description": "Review the code"}}),
             ("PostToolUseFailure", {"tool_name": "Bash"}),
             ("Stop", {})]
    for name, extra in steps:
        print(name, extra.get("tool_name", ""))
        event(name, **extra)
        time.sleep(3)
    print("\nQuestion on the dongle (20 s): hold = yes, double tap = no, single tap = PC")
    reply = post("/permission", {"session_id": "demo", "tool_name": "Bash",
                                 "tool_input": {"command": "echo this is only a demo"}})
    decision = reply.get("hookSpecificOutput", {}).get("decision", {}).get("behavior", "handed back to the PC")
    print("Answer:", decision)
    event("SessionEnd")


if __name__ == "__main__":
    main()
