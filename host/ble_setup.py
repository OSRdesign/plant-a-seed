"""Run with the board plugged in over USB (stop the bridge first): its wireless key, pairing, forgetting.

    python host/ble_setup.py            give the board a wireless key (once per board)
    python host/ble_setup.py --pair     the key, then open pairing: the board shows a six-digit code
    python host/ble_setup.py --forget   the board forgets every paired computer and the key; so does this computer
"""
import secrets
import sys
import time

from blelink import CONFIG, forget, load_boards, name_of, remember
from device import open_usb as open_dongle


def ask(s, line, want, seconds=3):
    """Send a line, return the answer fields of the first reply that starts with `want`."""
    s.write((line + "\n").encode())
    end = time.time() + seconds
    while time.time() < end:
        parts = s.readline().decode("ascii", "replace").strip().split("\t")
        if parts[:2] == want:
            return parts
    return None


def main():
    s = open_dongle()
    if not s:
        sys.exit("Board not found over USB (is the bridge holding the port?)")
    if "--forget" in sys.argv:
        reply = ask(s, "FORGET", ["FORGET", "ok"])
        if not reply:
            sys.exit("The board did not answer: does it run the firmware with Bluetooth (a recent one)?")
        if len(reply) > 2:
            gone = forget(reply[2].upper())
            print("Forgotten on this computer:", ", ".join(gone) if gone else "nothing (no key was kept here)")
        print("The board forgot its paired computers. Also remove it in this computer's Bluetooth settings.")
        return
    key = secrets.token_hex(32)
    parts = ask(s, f"KEY\t{key}", ["KEY", "ok"])
    if not parts:
        sys.exit("The board did not take the key: does it run the firmware with Bluetooth?")
    address = parts[2].upper()
    remember(address, bytes.fromhex(key))
    print("Key set.", name_of(address), "- boards set up:", len(load_boards()), "- keys are in", CONFIG)
    if "--pair" in sys.argv:
        if not ask(s, "PAIR", ["PAIR", "ok"]):
            sys.exit("The board did not open pairing: does it run a recent firmware?")
        print("Pairing is open for two minutes. The board shows a six-digit code: type it when this computer asks.")
        print("On this computer: Bluetooth settings, Add device, then choose", name_of(address))
    else:
        print("Now pair the board in your Bluetooth settings, if you have not (python host/ble_setup.py --pair).")


if __name__ == "__main__":
    main()
