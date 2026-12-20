"""Set up a dongle and this computer, from nothing to "hold to plant".

    python plant.py              do everything, asking before each change
    python plant.py --no-flash   the board already runs this firmware
    python plant.py --board cyd  skip the question: cyd, touch28, round128, rp2040-128, jc3248, c6lcd147, m5plus, dongle or tdisplay (LilyGO T-Display S3)
    python plant.py --classic    dongle: flash the first firmware (no LVGL, no Bluetooth, button answers permissions)

Dongle (ESP32-S3, LVGL firmware with Bluetooth, display only: you answer on the computer): install the Python packages, flash the firmware, draw the
animations, copy them and this whole project to the SD card, connect Claude Code.
CYD (ESP32-2432S028), touch28 (Waveshare ESP32-S3-Touch-LCD-2.8), round128 (Waveshare ESP32-S3-Touch-LCD-1.28, round) and jc3248 (Guition JC3248W535): install the packages, back up and flash the
firmware, connect Claude Code with its status line. Bluetooth: pair on the board, or `python host/setup.py ble-key`.
c6lcd147 (Waveshare ESP32-C6-LCD-1.47) and m5plus (M5StickC Plus 1.1), display only: the same steps, without the question about
the buttons.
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


def flash(tdisplay=False):
    print("\nPlug the board in WHILE HOLDING its button (BOOT on the T-Display; this puts it in download mode).")
    input("Then press Enter...")
    found = ports()
    if len(found) != 1:
        sys.exit(f"Expected one ESP32-S3, found {[p.device for p in found]}. Unplug other boards and retry.")
    port = found[0].device
    print(f"This replaces whatever firmware is on {port}." + ("" if tdisplay else " The SD card is not erased."))
    if not ask("Flash it?"):
        sys.exit("Nothing was changed.")
    folder = Path("release") / "tdisplay" if tdisplay else Path("release") if "--classic" in sys.argv else Path("release") / "dongle-lvgl"
    args = ["-m", "esptool", "--chip", "esp32s3", "--port", port, "--baud", "460800", "write_flash"]
    for address, name in PARTS:
        args += [address, ROOT / folder / name]
    run(*args)
    input("\nNow unplug the dongle, plug it back in WITHOUT the button, and press Enter...")
    time.sleep(4)


def pick_cyd_port():
    from serial.tools import list_ports
    found = [p for p in list_ports.comports() if p.vid and p.vid != 0x303A]
    for p in found:
        print(f"  {p.device}: {p.description}")
    if len(found) != 1:
        sys.exit(f"Expected one serial board, found {len(found)}. Plug in only the one you are setting up and retry.")
    return found[0].device


def lacks_wireless_key(port):
    """True unless this board's Bluetooth address (flash MAC + 2) already has a key on this computer."""
    try:
        sys.path.insert(0, str(ROOT / "host"))
        import blelink
        import setup
        mac = int(setup.identify(port)["mac"].replace(":", ""), 16) + 2
        have = {int(a.replace(":", ""), 16) for a in blelink.load_boards()}
        return mac not in have
    except (SystemExit, Exception):
        return True


def bluetooth():
    """Dongle on USB: give it a key, open pairing, wait for the computer's side, then try the wireless link."""
    setup = ROOT / "host" / "setup.py"
    print("\nThe dongle must be on USB. Pairing opens for two minutes and the dongle shows a six-digit code.")
    run(setup, "ble-pair")
    input("Now, in this computer's Bluetooth settings, add the dongle and type the code. Then press Enter...")
    try:
        run(setup, "ble-test")
    except subprocess.CalledProcessError:
        print("The wireless test failed. Run `python host/setup.py ble-pair` and pair again (the code is shown on the dongle).")


def pick_touch28_port():
    found = ports()
    if len(found) != 1:
        sys.exit(f"Expected one ESP32-S3, found {[p.device for p in found]}. Unplug other boards and retry.")
    return found[0].device


def touch_setup(board, no_flash):
    """The boards with a touch screen: the CYD, the two Waveshare touch boards and the Guition JC3248W535."""
    needs_key = True
    setup = ROOT / "host" / "setup.py"
    if not no_flash:
        print(f"\nPlug the { {'cyd': 'CYD', 'touch28': 'Waveshare board', 'round128': 'round Waveshare board', 'jc3248': 'Guition board'}[board]} in with its USB cable (no button needed).")
        input("Then press Enter...")
        port = pick_cyd_port() if board in ("cyd", "round128") else pick_touch28_port()  # those two use a serial chip
        stop_bridge()
        if ask(f"Back up the whole flash of {port} first (about 2 minutes, recommended)?"):
            run(setup, "backup", "--port", port)
        print(f"This replaces whatever firmware is on {port}.")
        if not ask("Flash it?"):
            sys.exit("Nothing was changed.")
        run(setup, "flash", "--board", board, "--port", port)
        needs_key = board != "cyd" or lacks_wireless_key(port)
    if ask("\nConnect Claude Code, in all your projects?"):
        button = ask("Also let the screen's buttons ALLOW or DENY Claude Code permission requests?", default=False)
        run(setup, "connect", "--statusline", *(["--button"] if button else []))
    print("\nReady. Start Claude Code and send a prompt.")
    if needs_key:
        print("For Bluetooth, pair the board in the computer's settings, then run:\n"
              "python host/setup.py ble-key (with the board on USB).")


def c6_setup(no_flash):
    """The Waveshare ESP32-C6-LCD-1.47: one button, display only, nothing to upload."""
    setup = ROOT / "host" / "setup.py"
    if not no_flash:
        print("\nPlug the Waveshare C6 board in with its USB cable (no button needed).")
        input("Then press Enter...")
        port = pick_touch28_port()
        stop_bridge()
        if ask(f"Back up the whole flash of {port} first (about 1 minute, recommended)?"):
            run(setup, "backup", "--port", port)
        print(f"This replaces whatever firmware is on {port}.")
        if not ask("Flash it?"):
            sys.exit("Nothing was changed.")
        run(setup, "flash", "--board", "c6lcd147", "--port", port)
    if ask("\nConnect Claude Code, in all your projects?"):
        run(setup, "connect", "--statusline")
    print("\nReady. Start Claude Code and send a prompt.\n"
          "For Bluetooth: on the board, More > Bluetooth, hold on Pair, then add it in the computer's settings.")


def rp2040_setup(no_flash):
    """The Waveshare RP2040-Touch-LCD-1.28: touch, cable only (the chip has no radio)."""
    setup = ROOT / "host" / "setup.py"
    if not no_flash:
        print("\nPlug the RP2040 board in while holding its BOOT button: a drive called RPI-RP2 appears.")
        input("Then press Enter...")
        stop_bridge()
        print("This replaces whatever firmware is on the board. It cannot be backed up from here; Waveshare's demo\n"
              "can be downloaded again from its wiki.")
        if not ask("Flash it?"):
            sys.exit("Nothing was changed.")
        run(setup, "flash", "--board", "rp2040-128")
    if ask("\nConnect Claude Code, in all your projects?"):
        button = ask("Also let the screen's buttons ALLOW or DENY Claude Code permission requests?", default=False)
        run(setup, "connect", "--statusline", *(["--button"] if button else []))
    print("\nReady. Start Claude Code and send a prompt. Keep the board on its USB cable.")


def m5_setup(no_flash):
    """The M5StickC Plus 1.1: two buttons, display only, nothing to upload."""
    setup = ROOT / "host" / "setup.py"
    if not no_flash:
        print("\nPlug the M5StickC Plus in with its USB cable (no button needed).")
        input("Then press Enter...")
        port = pick_cyd_port()  # a serial chip, like the CYD's
        stop_bridge()
        if ask(f"Back up the whole flash of {port} first (a few minutes, recommended)?"):
            run(setup, "backup", "--port", port)
        print(f"This replaces whatever firmware is on {port}.")
        if not ask("Flash it?"):
            sys.exit("Nothing was changed.")
        run(setup, "flash", "--board", "m5plus", "--port", port)
    if ask("\nConnect Claude Code, in all your projects?"):
        run(setup, "connect", "--statusline")
    print("\nReady. Start Claude Code and send a prompt.\n"
          "For Bluetooth: on the stick, More > Bluetooth > Pair, then add it in the computer's settings.")


def main():
    if sys.version_info < (3, 8):
        sys.exit("Python 3.8 or newer is needed.")
    if ask("Install the Python packages (pyserial, psutil, pillow, esptool)?"):
        run("-m", "pip", "install", "-r", ROOT / "requirements.txt")
    stop_bridge()
    board = sys.argv[sys.argv.index("--board") + 1] if "--board" in sys.argv else None
    while board not in ("cyd", "touch28", "round128", "rp2040-128", "jc3248", "c6lcd147", "m5plus", "dongle", "tdisplay"):
        board = input("Which board? cyd (ESP32-2432S028, 2.8\" touch), touch28 (Waveshare ESP32-S3-Touch-LCD-2.8), round128 (Waveshare ESP32-S3-Touch-LCD-1.28, round), rp2040-128 (Waveshare RP2040-Touch-LCD-1.28, round), "
                      "jc3248 (Guition JC3248W535, 3.5\" touch), c6lcd147 (Waveshare ESP32-C6-LCD-1.47), m5plus (M5StickC Plus 1.1), dongle (ESP32-S3, 0.96\" screen) or tdisplay (LilyGO T-Display S3) ").strip().lower()
    if board in ("cyd", "touch28", "round128", "jc3248"):
        return touch_setup(board, "--no-flash" in sys.argv)
    if board == "rp2040-128":
        return rp2040_setup("--no-flash" in sys.argv)
    if board == "c6lcd147":
        return c6_setup("--no-flash" in sys.argv)
    if board == "m5plus":
        return m5_setup("--no-flash" in sys.argv)
    tdisplay = board == "tdisplay"
    if "--no-flash" not in sys.argv:
        flash(tdisplay)
    if not tdisplay:  # the T-Display carries its mascot inside the firmware and draws its scenes live
        print("\nDrawing the animations...")
        run(ROOT / "sprites" / "make_sprites.py")
        run(ROOT / "sprites" / "make_savers.py")
        print("\nCopying them to the SD card (a few minutes)...")
        run(ROOT / "host" / "upload_sprites.py")
        print("\nPacking this project onto the card, so it can seed another computer...")
        run(ROOT / "host" / "pack_card.py")
    classic = "--classic" in sys.argv
    if ask("\nConnect Claude Code, in all your projects?"):
        if classic:
            button = ask("Also let the dongle's button ALLOW or DENY Claude Code permission requests?", default=False)
        else:  # the dongle only displays: it shows what Claude asks and draws your attention, you answer on the computer
            button = ask("Show on the dongle what Claude is asking for? (you still answer on the computer)")
        run(ROOT / "host" / "install.py", "--global", *([] if button else ["--no-button"]))
    if not classic and ask("\nSet up Bluetooth now, so the dongle works without the cable (powered from a charger)?"):
        bluetooth()
    print("\nReady. Start Claude Code and send a prompt, then tap the dongle's button to reach the\n"
          "garden page and hold it there to plant your seed." + (" On the T-Display the other button goes back a page; More has the settings." if tdisplay else ""))


if __name__ == "__main__":
    main()
