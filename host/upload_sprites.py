"""Copy sprites/out/*.anm to the dongle's SD card (the T-Display's flash). --states: only the mascot, no saver files. Stop the bridge first."""
import sys
import time
from pathlib import Path

from device import open_usb as open_dongle


def expect(s, wanted):
    for _ in range(25):
        line = s.readline().strip()
        # skip greetings, page reports and the firmware's own log lines
        if line and not line.startswith((b"HELLO", b"V\t", b"[")):
            if not line.startswith(wanted):
                raise IOError(f"dongle said: {line!r}")
            return line
    raise IOError("dongle did not answer")


def put(s, name, data):
    s.write(f"PUT\t{name}\t{len(data)}\n".encode())
    expect(s, b"K")
    for i in range(0, len(data), 512):
        s.write(data[i:i + 512])
        expect(s, b"K")
    expect(s, b"OK")


def main():
    s = open_dongle()
    if not s:
        sys.exit("Dongle not found (is the bridge holding the port?)")
    for path in sorted((Path(__file__).parent.parent / "sprites" / "out").glob("*.anm")):
        if "--states" in sys.argv and path.name.startswith("saver"):
            continue  # the LVGL boards draw their scenes live
        data = path.read_bytes()
        for attempt in range(1, 4):
            time.sleep(2.5 if attempt > 1 else 0)  # let a broken transfer time out
            s.reset_input_buffer()
            try:
                put(s, path.name, data)
                break
            except IOError as error:
                print(f"{path.name}, attempt {attempt}: {error}")
        else:
            sys.exit(f"gave up on {path.name}")
        print("sent", path.name, len(data))
    s.write(b"RELOAD\n")
    print("dongle:", expect(s, b"OK").decode())


if __name__ == "__main__":
    main()
