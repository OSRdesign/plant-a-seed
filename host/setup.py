"""The setup, one non-interactive step at a time, so that Claude can guide it (see .claude/skills/plant-setup).

    check                          what is here: Python, packages, boards, Claude Code settings, bridge
    packages                       install the Python packages
    identify --port P              ask the chip what it is (restarts the board, writes nothing)
    backup   --port P              save the whole flash to backup/ and verify it
    flash    --port P --board B    write the ready-made firmware (B: cyd, touch28, round128, rp2040-128, jc3248, c6lcd147, m5plus, dongle, dongle-lvgl or tdisplay). Replaces what is there
    restore  --port P --file F     put a backup back
    hello    --port P              is the companion answering?
    content                        dongle only: draw the animations, copy them and the project to its SD card
    connect  [--button] [--statusline] [--notes]  add the hooks to Claude Code (button = may allow/deny)
    bridge   start|stop            the background program
    status                         how the bridge reaches the screen
    demo                           show a few states on the screen
    ask-test                       put a harmless permission question on the screen and report the answer
    ble-key                        board on USB: give it a wireless key (once per board)
    ble-enroll                     no cable: after pairing with the code shown on the board, collect its key
    ble-pair                       board on USB: the key, then open pairing (the board shows a six-digit code)
    ble-reset                      board on USB: it forgets its paired computers and the key (so does this computer)
    saver CHOICE                   dongle-lvgl on USB: what the screensaver keeps: all, 1..5, or zen
    ble-test [--board NAME]        reach a cyd over Bluetooth (default: the last one set up or used)
    ble-forget --board NAME        remove a board's key from this computer

Every command that needs the serial port stops the bridge first.
"""
import argparse
import importlib.util
import json
import re
import shutil
import subprocess
import sys
import time
import urllib.request
from pathlib import Path

HOST = Path(__file__).resolve().parent
ROOT = HOST.parent
BASE = "http://127.0.0.1:47653"
PACKAGES = {"serial": "pyserial", "psutil": "psutil", "PIL": "pillow", "esptool": "esptool", "bleak": "bleak"}
BOARDS = {
    "cyd": {"chip": "ESP32", "mb": 4, "baud": "460800", "folder": "release/cyd",
            "parts": (("0x1000", "bootloader.bin"), ("0x8000", "partitions.bin"),
                      ("0xe000", "boot_app0.bin"), ("0x10000", "firmware.bin"))},
    "touch28": {"chip": "ESP32-S3", "mb": 16, "baud": "460800", "folder": "release/touch28",
                "parts": (("0x0", "bootloader.bin"), ("0x8000", "partitions.bin"),
                          ("0xe000", "boot_app0.bin"), ("0x10000", "firmware.bin"))},
    "round128": {"chip": "ESP32-S3", "mb": 16, "baud": "460800", "folder": "release/round128",
                 "parts": (("0x0", "bootloader.bin"), ("0x8000", "partitions.bin"),
                           ("0xe000", "boot_app0.bin"), ("0x10000", "firmware.bin"))},
    # an RP2040 is not an ESP32: it takes one file, copied onto the drive it shows in boot mode
    "rp2040-128": {"chip": "RP2040", "mb": 4, "folder": "release/rp2040-128", "uf2": "firmware.uf2"},
    "jc3248": {"chip": "ESP32-S3", "mb": 16, "baud": "460800", "folder": "release/jc3248",
               "parts": (("0x0", "bootloader.bin"), ("0x8000", "partitions.bin"),
                         ("0xe000", "boot_app0.bin"), ("0x10000", "firmware.bin"))},
    "c6lcd147": {"chip": "ESP32-C6", "mb": 4, "baud": "460800", "folder": "release/c6lcd147",
                 "parts": (("0x0", "bootloader.bin"), ("0x8000", "partitions.bin"),
                           ("0xe000", "boot_app0.bin"), ("0x10000", "firmware.bin"))},
    "m5plus": {"chip": "ESP32", "mb": 4, "baud": "750000", "folder": "release/m5plus",  # its serial chip refuses 460800
               "parts": (("0x1000", "bootloader.bin"), ("0x8000", "partitions.bin"),
                         ("0xe000", "boot_app0.bin"), ("0x10000", "firmware.bin"))},
    "tdisplay": {"chip": "ESP32-S3", "mb": 16, "baud": "460800", "folder": "release/tdisplay",
                 "parts": (("0x0", "bootloader.bin"), ("0x8000", "partitions.bin"),
                           ("0xe000", "boot_app0.bin"), ("0x10000", "firmware.bin"))},
    "dongle-lvgl": {"chip": "ESP32-S3", "mb": 16, "baud": "460800", "folder": "release/dongle-lvgl",
                    "parts": (("0x0", "bootloader.bin"), ("0x8000", "partitions.bin"),
                              ("0xe000", "boot_app0.bin"), ("0x10000", "firmware.bin"))},
    "dongle": {"chip": "ESP32-S3", "mb": 16, "baud": "460800", "folder": "release",
               "parts": (("0x0", "bootloader.bin"), ("0x8000", "partitions.bin"),
                         ("0xe000", "boot_app0.bin"), ("0x10000", "firmware.bin"))},
}


def post(path, payload, timeout=3):
    req = urllib.request.Request(BASE + path, data=json.dumps(payload).encode(),
                                 headers={"Content-Type": "application/json"})
    opener = urllib.request.build_opener(urllib.request.ProxyHandler({}))
    return json.loads(opener.open(req, timeout=timeout).read() or b"{}")


def bridge_status():
    try:
        return post("/status", {})
    except OSError:
        return None


def stop_bridge():
    try:
        post("/quit", {})
        time.sleep(3)
    except OSError:
        pass


def start_bridge():
    if bridge_status() is None:
        sys.path.insert(0, str(HOST))
        import hook
        hook.start_bridge()
    for _ in range(40):  # it may take a while to find the screen, longer over Bluetooth
        status = bridge_status()
        if status and status.get("link"):
            return status
        time.sleep(0.5)
    return bridge_status()


def esptool(*args, quiet=False):
    result = subprocess.run([sys.executable, "-m", "esptool", *map(str, args)], capture_output=True, text=True,
                            errors="replace")
    if result.returncode:
        sys.exit("esptool failed:\n" + (result.stdout + result.stderr)[-1500:])
    if not quiet:
        print("\n".join(line for line in result.stdout.splitlines()[-4:]))
    return result.stdout


def identify(port):
    stop_bridge()
    out = esptool("--port", port, "flash_id", quiet=True)
    chip = re.search(r"Chip is (\S+)", out)
    size = re.search(r"Detected flash size: (\d+)MB", out)
    mac = re.search(r"MAC: ([0-9a-f:]+)", out)
    name = chip.group(1) if chip else "unknown"
    family = "ESP32-S3" if "S3" in name else "ESP32" if name.startswith(("ESP32-D0", "ESP32-U4", "ESP32-PICO")) or name == "ESP32" else name
    return {"chip": name, "family": family, "flash_mb": int(size.group(1)) if size else 0,
            "mac": mac.group(1) if mac else ""}


def wireless_boards():
    sys.path.insert(0, str(HOST))
    import blelink
    return [blelink.name_of(a) for a in blelink.load_boards()]


def cmd_check(_):
    missing = [pip for module, pip in PACKAGES.items() if not importlib.util.find_spec(module)]
    boards = []
    if "pyserial" not in missing:
        from serial.tools import list_ports
        kinds = {(0x303A, 0x1001): "ESP32-S3 or C6 USB (dongle and others)", (0x1A86, 0x55D3): "CH343 serial: likely the round Waveshare 1.28",
                 (0x2E8A, 0x000A): "RP2040 USB: likely the round Waveshare RP2040 1.28", (0x1A86, 0x7523): "CH340 serial: likely a CYD",
                 (0x0403, 0x6001): "FTDI serial: likely an M5StickC Plus", (0x1A86, 0x55D4): "CH9102 serial: likely an M5StickC Plus"}
        boards = [{"port": p.device, "looks_like": kinds.get((p.vid, p.pid), "other"), "name": p.description}
                  for p in list_ports.comports() if p.vid]
    settings = Path.home() / ".claude" / "settings.json"
    try:
        data = json.loads(settings.read_text(encoding="utf-8"))
    except (OSError, ValueError):
        data = {}
    sys.path.insert(0, str(HOST))
    import install
    installed = install.installed_in(data)
    hooks = json.dumps(data.get("hooks", {}))
    line = data.get("statusLine")
    folders = {install.hook_folder(h, installed) for groups in data.get("hooks", {}).values()
               for group in groups for h in group.get("hooks", [])}
    folders.add(install.statusline_folder(line, installed))
    folders = sorted(str(f.parent) for f in folders if f)
    print(json.dumps({
        "python": sys.version.split()[0], "os": sys.platform, "folder": str(ROOT), "missing_packages": missing,
        "serial_devices": boards, "rp2040_drives": uf2_drives(),
        "claude": {"hooks_installed": installed, "points_to": folders,
                   "points_here": folders == [str(ROOT)], "button_can_approve": BASE + "/permission" in hooks,
                   "status_line": "none" if line is None else
                                  "ours" if install.statusline_folder(line, installed) else "someone else's"},
        "bridge": bridge_status(), "wireless_boards": wireless_boards(),
    }, indent=2))


def cmd_packages(_):
    subprocess.run([sys.executable, "-m", "pip", "install", "-r", str(ROOT / "requirements.txt")], check=True)


def cmd_identify(a):
    print(json.dumps(identify(a.port)))


def cmd_backup(a):
    info = identify(a.port)
    if not info["flash_mb"]:
        sys.exit("Could not read the flash size.")
    folder = ROOT / "backup"
    folder.mkdir(exist_ok=True)
    path = folder / f"{info['family'].lower()}-{info['mac'].replace(':', '')}-{time.strftime('%Y%m%d-%H%M%S')}.bin"
    size = info["flash_mb"] * 1024 * 1024
    for baud in ("230400", "115200"):  # some USB chips corrupt long reads at higher speeds
        try:
            esptool("--port", a.port, "--baud", baud, "read_flash", "--no-progress", "0", hex(size), path, quiet=True)
            break
        except SystemExit:
            if baud == "115200":
                raise
    for check in ("230400", "115200"):
        try:
            esptool("--port", a.port, "--baud", check, "verify_flash", "0", path, quiet=True)
            break
        except SystemExit:
            if check == "115200":
                raise
    print(f"Backed up and verified: {path}")


def uf2_drives():
    """The drives an RP2040 shows in boot mode (BOOT held while plugging in)."""
    if sys.platform == "win32":
        roots = [Path(f"{letter}:/") for letter in "DEFGHIJKLMNOPQRSTUVWXYZ"]
    else:
        roots = [p for pattern in ("Volumes/*", "media/*/*", "run/media/*/*") for p in Path("/").glob(pattern)]
    found = []
    for root in roots:
        try:
            if "RPI-RP2" in (root / "INFO_UF2.TXT").read_text(errors="replace"):
                found.append(str(root))
        except OSError:
            pass
    return found


def rp2040_ports():
    from serial.tools import list_ports
    return [p.device for p in list_ports.comports() if (p.vid, p.pid) == (0x2E8A, 0x000A)]


def flash_uf2(a, board):
    stop_bridge()
    if not uf2_drives() and a.port:  # a running board restarts into boot mode when its port is opened at 1200 baud
        if a.port not in rp2040_ports():
            sys.exit(f"Not writing: {a.port} is not an RP2040.")
        import serial
        try:
            s = serial.Serial()
            s.port, s.baudrate, s.dtr = a.port, 1200, True
            s.open()
            time.sleep(0.2)
            s.dtr = False
            s.close()
        except serial.SerialException:
            pass  # the port vanishes as the board restarts
    for _ in range(20):
        if uf2_drives():
            break
        time.sleep(0.5)
    drives = uf2_drives()
    if len(drives) != 1:
        sys.exit(f"Expected one RPI-RP2 drive, found {len(drives)}. Unplug the board, hold BOOT, plug it in, and retry.")
    shutil.copy(ROOT / board["folder"] / board["uf2"], Path(drives[0]) / board["uf2"])
    for _ in range(30):
        time.sleep(0.5)
        if rp2040_ports():
            break
    if len(rp2040_ports()) != 1:
        sys.exit("Written, but the board has not come back as one serial port: unplug it and plug it in again.")
    a.port = rp2040_ports()[0]
    time.sleep(2)
    cmd_hello(a)


def cmd_flash(a):
    board = BOARDS[a.board]
    if "uf2" in board:
        return flash_uf2(a, board)
    if not a.port:
        sys.exit("--port is needed for this board.")
    info = identify(a.port)
    if info["family"] != board["chip"] or info["flash_mb"] < board["mb"]:
        sys.exit(f"Not writing: this is {info['chip']} with {info['flash_mb']} MB, "
                 f"the {a.board} firmware needs {board['chip']} with {board['mb']} MB.")
    args = []
    for address, name in board["parts"]:
        args += [address, ROOT / board["folder"] / name]
    chip = board["chip"].lower().replace("-", "")
    esptool("--chip", chip, "--port", a.port, "--baud", board["baud"], "write_flash",
            "--flash_size", "detect", *args)
    time.sleep(4)
    cmd_hello(a)


def cmd_restore(a):
    if not Path(a.file).is_file():
        sys.exit("No such backup file.")
    stop_bridge()
    for baud in ("460800", "115200"):  # some serial chips (the M5StickC Plus's) refuse the faster speed
        try:
            esptool("--port", a.port, "--baud", baud, "write_flash", "0", a.file)
            break
        except SystemExit:
            if baud == "115200":
                raise


def cmd_hello(a):
    stop_bridge()
    import serial
    s = serial.Serial()
    s.port, s.baudrate, s.timeout = a.port, 115200, 0.3
    s.dtr = s.rts = False
    s.open()
    for _ in range(20):
        s.write(b"?\n")
        line = s.readline().decode("ascii", "replace").strip()
        if line.startswith("HELLO companion"):
            print("The companion answers:", line)
            return
    sys.exit("No answer. Unplug the board, plug it back in without touching any button, and try again.")


def cmd_content(_):
    stop_bridge()
    for script in ("sprites/make_sprites.py", "sprites/make_savers.py", "host/upload_sprites.py", "host/pack_card.py"):
        print("running", script, flush=True)
        subprocess.run([sys.executable, str(ROOT / script)], check=True)


def cmd_connect(a):
    args = ["--global"] + ([] if a.button else ["--no-button"]) + (["--statusline"] if a.statusline else [])
    args += ["--notes"] if a.notes else []
    subprocess.run([sys.executable, str(HOST / "install.py"), *args], check=True)


def cmd_bridge(a):
    stop_bridge()
    print(json.dumps(start_bridge()) if a.action == "start" else "stopped")


def cmd_status(_):
    print(json.dumps(start_bridge()))


def need_link():
    status = start_bridge()
    if not status or not status.get("link"):
        sys.exit("The bridge does not reach any screen (plugged in? paired?).")
    return status


def cmd_demo(_):
    need_link()
    event = lambda name, **more: post("/event", {"hook_event_name": name, "session_id": "demo",
                                                  "cwd": "setup-test", **more})
    event("SessionStart")
    time.sleep(2)
    for tool, data in (("Edit", {"file_path": "hello.py"}), ("Grep", {"pattern": "seed"}),
                       ("Bash", {"description": "say hello"})):
        event("PreToolUse", tool_name=tool, tool_input=data)
        time.sleep(3)
    event("Stop")
    time.sleep(4)
    event("SessionEnd")
    print("Shown: Hello, Coding, Searching, Running, Done.")


def cmd_ask_test(_):
    need_link()
    reply = post("/permission", {"session_id": "demo", "cwd": "setup-test", "tool_name": "Bash",
                                 "tool_input": {"command": "echo this is only a test"}}, timeout=30)
    answer = reply.get("hookSpecificOutput", {}).get("decision", {}).get("behavior")
    print("answer:", answer or "none (sent to the computer, timed out, or the screen was busy)")


def cmd_ble_key(_):
    stop_bridge()
    subprocess.run([sys.executable, str(HOST / "ble_setup.py")], check=True)


def cmd_ble_pair(_):
    stop_bridge()
    subprocess.run([sys.executable, str(HOST / "ble_setup.py"), "--pair"], check=True)


def cmd_ble_enroll(_):
    stop_bridge()
    sys.path.insert(0, str(HOST))
    import blelink
    print("On the board: More, Bluetooth, Pair. Then add it in this computer's Bluetooth settings and type the code.")
    got = blelink.enroll(force=True)
    print("Key received from: " + ", ".join(got) + ". Start the bridge (setup.py bridge start)." if got else
          "No board offered its key. Open Pair on the board (it stays open for two minutes) and try again.")


def cmd_ble_reset(_):
    stop_bridge()
    subprocess.run([sys.executable, str(HOST / "ble_setup.py"), "--forget"], check=True)


def cmd_saver(a):
    stop_bridge()
    sys.path.insert(0, str(HOST))
    from device import open_usb
    value = {"all": -1, "zen": 100}.get(a.choice.lower())
    if value is None:
        value = int(a.choice) - 1 if a.choice.isdigit() and 1 <= int(a.choice) <= 5 else None
    if value is None:
        sys.exit("CHOICE is all, zen, or a scene number from 1 to 5.")
    s = open_usb()
    if not s:
        sys.exit("Board not found over USB.")
    s.write(f"SAVER\t{value}\n".encode())
    time.sleep(0.5)
    print("Screensaver:", a.choice)


def cmd_ble_test(a):
    stop_bridge()
    sys.path.insert(0, str(HOST))
    import blelink
    boards = list(blelink.load_boards())
    if a.board:
        boards = [x for x in boards if blelink.name_of(x).endswith(a.board.upper()[-4:])]
    if not boards:
        sys.exit("No wireless key for that board: run ble-key with it on USB.")
    name = blelink.name_of(boards[0])
    for _ in range(3):
        link = blelink.open_ble(only=boards[0])
        if link:
            link.close()
            time.sleep(2)
            print(f"Bluetooth works: {name} was reached and proved it holds its key.")
            return
        time.sleep(2)
    if blelink.no_proof:
        sys.exit(f"{name} is paired and in range but does not hold its key (\"Hold to forget\" erases it): "
                 "run ble-key with it on USB, then ble-test again. The pairing stays.")
    sys.exit(f"Could not reach {name} over Bluetooth. Is it paired in the computer's settings, powered and nearby?")


def cmd_ble_forget(a):
    stop_bridge()
    sys.path.insert(0, str(HOST))
    import blelink
    gone = blelink.forget(a.board)
    print("Forgotten: " + ", ".join(gone) if gone else "No such board.")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = parser.add_subparsers(dest="command", required=True)
    for name in ("check", "packages", "identify", "backup", "flash", "restore", "hello", "content", "connect",
                 "bridge", "status", "demo", "ask-test", "ble-key", "ble-enroll", "ble-pair", "ble-reset", "saver", "ble-test", "ble-forget"):
        p = sub.add_parser(name)
        if name in ("identify", "backup", "flash", "restore", "hello"):
            p.add_argument("--port", required=name != "flash")  # an RP2040 in boot mode has none
        if name in ("ble-test", "ble-forget"):
            p.add_argument("--board", required=name == "ble-forget")
        if name == "flash":
            p.add_argument("--board", required=True, choices=BOARDS)
        if name == "saver":
            p.add_argument("choice")
        if name == "restore":
            p.add_argument("--file", required=True)
        if name == "connect":
            p.add_argument("--button", action="store_true")
            p.add_argument("--statusline", action="store_true")
            p.add_argument("--notes", action="store_true")
        if name == "bridge":
            p.add_argument("action", choices=("start", "stop"))
    a = parser.parse_args()
    globals()["cmd_" + a.command.replace("-", "_")](a)


if __name__ == "__main__":
    main()
