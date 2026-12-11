"""Run once per board, with that CYD plugged in over USB (stop the bridge first): give it a wireless key.

    python host/ble_setup.py
"""
import secrets
import sys
import time

from blelink import CONFIG, load_boards, name_of, remember
from device import open_usb as open_dongle


def main():
    s = open_dongle()
    if not s:
        sys.exit("Board not found over USB (is the bridge holding the port?)")
    key = secrets.token_hex(32)
    s.write(f"KEY\t{key}\n".encode())
    end = time.time() + 3
    while time.time() < end:
        parts = s.readline().decode("ascii", "replace").strip().split("\t")
        if parts[:2] == ["KEY", "ok"]:
            address = parts[2].upper()
            remember(address, bytes.fromhex(key))
            print("Done.", name_of(address), "- boards set up:", len(load_boards()), "- keys are in", CONFIG)
            print("Now pair the board in your Bluetooth settings, if you have not (More > Bluetooth on its screen).")
            return
    sys.exit("The board did not take the key: does it run the CYD firmware with Bluetooth?")


if __name__ == "__main__":
    main()
