"""Add (or remove) the companion's hooks in Claude Code settings.

    python host/install.py              this project only
    python host/install.py --global     every project
    python host/install.py --remove     (combine with --global if installed that way)
    add --no-button to show status only, never answer permission requests
    add --statusline to also send usage limits to the screen (kept if you have your own status line)
    add --notes to let Claude leave short notes in the jar on the screen (--no-notes to stop; else kept as it is)

Entries left by another copy of the project (moved or downloaded again) are replaced, not kept beside.
"""
import json
import re
import shutil
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
BASE = "http://127.0.0.1:47653"
HOOK = str(HERE / "hook.py").replace("\\", "/")


def copy_folder(script, installed):
    """The host/ folder of the companion copy that this script belongs to, or None if it is not ours."""
    path = Path(script)
    if path.parent.name != "host":
        return None
    if path.parent == HERE:
        return path.parent
    if path.exists():
        return path.parent if (path.parent / "bridge.py").exists() else None
    return path.parent if installed else None  # that copy is gone: ours if our other hooks are there


def hook_folder(hook, installed):
    args = hook.get("args") or []
    if args[1:] in ([], ["--notes"]) and args and str(args[0]).replace("\\", "/").endswith("/host/hook.py"):
        return copy_folder(args[0], installed)
    return None


def statusline_folder(current, installed):
    found = re.search(r'"([^"]+[\\/]host[\\/]statusline\.py)"$', str((current or {}).get("command", "")))
    return copy_folder(found.group(1), installed) if found else None


def installed_in(settings):
    return BASE in json.dumps(settings.get("hooks", {}))


def ours(hook, installed):
    return str(hook.get("url", "")).startswith(BASE) or hook_folder(hook, installed) is not None


def main():
    root = Path.home() if "--global" in sys.argv else HERE.parent
    path = root / ".claude" / ("settings.json" if "--global" in sys.argv else "settings.local.json")
    settings = json.loads(path.read_text(encoding="utf-8")) if path.exists() else {}
    if path.exists():
        shutil.copy(path, path.with_suffix(".json.bak"))
    hooks = settings.get("hooks", {})
    installed = installed_in(settings)
    had_notes = any("--notes" in (h.get("args") or []) and hook_folder(h, installed)
                    for groups in hooks.values() for group in groups for h in group.get("hooks", []))
    notes = "--no-notes" not in sys.argv and ("--notes" in sys.argv or had_notes)

    for event in list(hooks):  # drop earlier companion entries
        groups = []
        for group in hooks[event]:
            kept = [h for h in group.get("hooks", []) if not ours(h, installed)]
            if kept:
                groups.append({**group, "hooks": kept})
        if groups:
            hooks[event] = groups
        else:
            del hooks[event]

    if "--remove" not in sys.argv:
        python = sys.executable.replace("\\", "/")
        command = {"type": "command", "command": python, "args": [HOOK] + (["--notes"] if notes else []), "timeout": 10}
        event = {"type": "http", "url": BASE + "/event", "timeout": 3}
        for name in ("SessionStart", "UserPromptSubmit"):
            hooks.setdefault(name, []).append({"hooks": [command]})
        for name in ("PreToolUse", "PostToolUse", "PostToolUseFailure", "Notification", "Stop", "SessionEnd",
                     "SubagentStart", "SubagentStop"):
            hooks.setdefault(name, []).append({"hooks": [event]})
        if "--no-button" not in sys.argv:
            ask = {"type": "http", "url": BASE + "/permission", "timeout": 30}
            hooks.setdefault("PermissionRequest", []).append({"hooks": [ask]})

    script = str(HERE / "statusline.py").replace("\\", "/")
    current = settings.get("statusLine")
    mine = statusline_folder(current, installed) is not None
    if "--remove" in sys.argv:
        if mine:
            del settings["statusLine"]
    elif "--statusline" in sys.argv or mine:
        if current is None or mine:
            python = sys.executable.replace("\\", "/")
            exe = f'"{python}"' if " " in python else python  # unquoted also runs in PowerShell
            settings["statusLine"] = {"type": "command", "command": f'{exe} "{script}"'}
        else:
            print("You already have a status line: left as it is, so usage limits will not reach the screen.")

    if hooks:
        settings["hooks"] = hooks
    else:
        settings.pop("hooks", None)
    path.parent.mkdir(exist_ok=True)
    path.write_text(json.dumps(settings, indent=2) + "\n", encoding="utf-8")
    print(("Removed from " if "--remove" in sys.argv else "Installed in ") + str(path))


if __name__ == "__main__":
    main()
