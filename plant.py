"""Set up a dongle and this computer, from nothing to "hold to plant".

    python plant.py              do everything, asking before each change
    python plant.py --no-flash   the board already runs this firmware
    python plant.py --board cyd  skip the question: cyd, touch28, round128, rp2040-128, jc3248, c6lcd147, m5plus, atoms3, dongle or tdisplay (LilyGO T-Display S3)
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


# board: (what to plug in, how its port shows (a serial chip, the chip's own USB, or none: an RP2040 in boot mode),
#         how long a backup takes, can its buttons answer permissions?, the closing words)
READY = "\nReady. Start Claude Code and send a prompt."
SETUPS = {
    "cyd": ("CYD", "serial", "about 2 minutes", True, READY),
    "touch28": ("Waveshare board", "usb", "about 2 minutes", True, READY),
    "round128": ("round Waveshare board", "serial", "about 2 minutes", True, READY),  # like the CYD, a serial chip
    "jc3248": ("Guition board", "usb", "about 2 minutes", True, READY),
    # touch, cable only (the chip has no radio)
    "rp2040-128": ("RP2040 board", None, None, True, READY + " Keep the board on its USB cable."),
    # one button, display only, nothing to upload
    "c6lcd147": ("Waveshare C6 board", "usb", "about 1 minute", False,
                 READY + "\nFor Bluetooth: on the board, More > Bluetooth, hold on Pair, then add it in the computer's settings."),
    # one button (the screen), it answers permissions: click Deny, hold Allow. Nothing to upload
    "atoms3": ("M5Stack AtomS3", "usb", "about 2 minutes", True,
               READY + "\nFor Bluetooth: on the board, More > Bluetooth, hold on Pair, then add it in the computer's settings."),
    # two buttons, display only, nothing to upload
    "m5plus": ("M5StickC Plus", "serial", "a few minutes", False,
               READY + "\nFor Bluetooth: on the stick, More > Bluetooth > Pair, then add it in the computer's settings."),
}
TOUCH_BOARDS = ("cyd", "touch28", "round128", "jc3248")  # their Bluetooth key is set up from here


def flash_board(board):
    """Back up (when the board can be read) and flash it. Returns its port, or None for an RP2040."""
    name, usb, backup_time = SETUPS[board][:3]
    setup = ROOT / "host" / "setup.py"
    if usb:
        print(f"\nPlug the {name} in with its USB cable (no button needed).")
    else:
        print(f"\nPlug the {name} in while holding its BOOT button: a drive called RPI-RP2 appears.")
    input("Then press Enter...")
    port = None
    if usb:
        port = pick_cyd_port() if usb == "serial" else pick_touch28_port()
    stop_bridge()
    if port:
        if ask(f"Back up the whole flash of {port} first ({backup_time}, recommended)?"):
            run(setup, "backup", "--port", port)
        print(f"This replaces whatever firmware is on {port}.")
    else:
        print("This replaces whatever firmware is on the board. It cannot be backed up from here; Waveshare's demo\n"
              "can be downloaded again from its wiki.")
    if not ask("Flash it?"):
        sys.exit("Nothing was changed.")
    run(setup, "flash", "--board", board, *(["--port", port] if port else []))
    return port


def board_setup(board, no_flash):
    """Every board but the dongle and the T-Display: flash it, then connect Claude Code."""
    buttons, closing = SETUPS[board][3:]
    needs_key = board in TOUCH_BOARDS
    if not no_flash:
        port = flash_board(board)
        if board == "cyd":  # it may have been given its key before
            needs_key = lacks_wireless_key(port)
    if ask("\nConnect Claude Code, in all your projects?"):
        button = buttons and ask("Also let the screen's buttons ALLOW or DENY Claude Code permission requests?",
                                 default=False)
        run(ROOT / "host" / "setup.py", "connect", "--statusline", *(["--button"] if button else []))
    print(closing)
    if needs_key:
        print("For Bluetooth, pair the board in the computer's settings, then run:\n"
              "python host/setup.py ble-key (with the board on USB).")


def main():
    if sys.version_info < (3, 8):
        sys.exit("Python 3.8 or newer is needed.")
    if ask("Install the Python packages (pyserial, psutil, pillow, esptool)?"):
        run("-m", "pip", "install", "-r", ROOT / "requirements.txt")
    stop_bridge()
    board = sys.argv[sys.argv.index("--board") + 1] if "--board" in sys.argv else None
    while board not in ("cyd", "touch28", "round128", "rp2040-128", "jc3248", "c6lcd147", "m5plus", "atoms3", "dongle", "tdisplay"):
        board = input("Which board? cyd (ESP32-2432S028, 2.8\" touch), touch28 (Waveshare ESP32-S3-Touch-LCD-2.8), round128 (Waveshare ESP32-S3-Touch-LCD-1.28, round), rp2040-128 (Waveshare RP2040-Touch-LCD-1.28, round), "
                      "jc3248 (Guition JC3248W535, 3.5\" touch), c6lcd147 (Waveshare ESP32-C6-LCD-1.47), m5plus (M5StickC Plus 1.1), atoms3 (M5Stack AtomS3, 0.85\" square screen), dongle (ESP32-S3, 0.96\" screen) or tdisplay (LilyGO T-Display S3) ").strip().lower()
    if board in SETUPS:
        return board_setup(board, "--no-flash" in sys.argv)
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
