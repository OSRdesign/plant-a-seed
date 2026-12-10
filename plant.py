"""Set up a dongle and this computer, from nothing to "hold to plant".

    python plant.py              do everything, asking before each change
    python plant.py --no-flash   the dongle already runs this firmware

Steps: install the Python packages, flash the firmware, draw the animations,
copy them and this whole project to the SD card, connect Claude Code.
Keep this folder where it is afterwards: Claude Code will point to it.
"""
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent
PARTS = (("0x0", "bootloader.bin"), ("0x8000", "partitions.bin"),
         ("0xe000", "boot_app0.bin"), ("0x10000", "firmware.bin"))
QUIT_URL = "http://127.0.0.1:47653/quit"


def ask(question, default=True):
    answer = input(f"{question} [{'Y/n' if default else 'y/N'}] ").strip().lower()
    return default if not answer else answer.startswith("y")


def run(*args):
    subprocess.run([sys.executable, *map(str, args)], check=True, cwd=ROOT)


def stop_bridge():
    """The background program holds the serial port: ask it to leave."""
    import urllib.request
    try:
        opener = urllib.request.build_opener(urllib.request.ProxyHandler({}))
        opener.open(urllib.request.Request(QUIT_URL, b"{}", {"Content-Type": "application/json"}), timeout=2)
        time.sleep(2)
    except OSError:
        pass


def ports():
    from serial.tools import list_ports
    return [p for p in list_ports.comports() if p.vid == 0x303A]


def flash():
    print("\nPlug the dongle in WHILE HOLDING its button (this puts it in download mode).")
    input("Then press Enter...")
    found = ports()
    if len(found) != 1:
        sys.exit(f"Expected one ESP32-S3, found {[p.device for p in found]}. Unplug other boards and retry.")
    port = found[0].device
    print(f"This replaces whatever firmware is on {port}. The SD card is not erased.")
    if not ask("Flash it?"):
        sys.exit("Nothing was changed.")
    args = ["-m", "esptool", "--chip", "esp32s3", "--port", port, "--baud", "460800", "write_flash"]
    for address, name in PARTS:
        args += [address, ROOT / "release" / name]
    run(*args)
    input("\nNow unplug the dongle, plug it back in WITHOUT the button, and press Enter...")
    time.sleep(4)


def main():
    if sys.version_info < (3, 8):
        sys.exit("Python 3.8 or newer is needed.")
    if ask("Install the Python packages (pyserial, psutil, pillow, esptool)?"):
        run("-m", "pip", "install", "-r", ROOT / "requirements.txt")
    stop_bridge()
    if "--no-flash" not in sys.argv:
        flash()
    print("\nDrawing the animations...")
    run(ROOT / "sprites" / "make_sprites.py")
    run(ROOT / "sprites" / "make_savers.py")
    print("\nCopying them to the SD card (a few minutes)...")
    run(ROOT / "host" / "upload_sprites.py")
    print("\nPacking this project onto the card, so it can seed another computer...")
    run(ROOT / "host" / "pack_card.py")
    if ask("\nConnect Claude Code, in all your projects?"):
        button = ask("Also let the dongle's button ALLOW or DENY Claude Code permission requests?", default=False)
        run(ROOT / "host" / "install.py", "--global", *([] if button else ["--no-button"]))
    print("\nReady. Start Claude Code and send a prompt, then tap the dongle's button four times\n"
          "and hold it on the garden page to plant your seed.")


if __name__ == "__main__":
    main()
