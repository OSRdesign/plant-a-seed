"""Save real screenshots from the dongle to docs/screens (made-up content, nothing personal). Stop the bridge first."""
import sys
import time
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "host"))
from device import open_dongle  # noqa: E402

OUT = ROOT / "docs" / "screens"


def send(s, *fields):
    s.write(("\t".join(map(str, fields)) + "\n").encode())


def grab(s, *command):
    for _ in range(4):
        try:
            return grab_once(s, *command)
        except (ValueError, SystemExit):
            time.sleep(0.5)
    sys.exit("screenshot failed")


def grab_once(s, *command):
    s.reset_input_buffer()
    send(s, *command)
    s.timeout = 3
    while True:
        line = s.readline()
        if not line:
            sys.exit("no screenshot")
        if line.startswith(b"SHOT"):
            break
    img = Image.new("RGB", (160, 80))
    for y in range(80):
        row = s.readline().strip().decode()
        if len(row) != 640:
            raise ValueError("short row")
        for x in range(160):
            v = int(row[x * 4:x * 4 + 4], 16)
            img.putpixel((x, y), (((v >> 11) & 31) * 255 // 31, ((v >> 5) & 63) * 255 // 63, (v & 31) * 255 // 31))
    return img


def main():
    s = open_dongle()
    if not s:
        sys.exit("Dongle not found")
    OUT.mkdir(parents=True, exist_ok=True)

    def shot(name, *commands):
        for c in commands:
            send(s, *c)
        time.sleep(0.45)
        grab(s, "SHOT").save(OUT / f"{name}.png")

    for name, title, detail in (("think", "Thinking", ""), ("type", "Coding", "garden.py"),
                                ("run", "Running", "Run the tests"), ("done", "Done!", "your turn")):
        shot(name, ("PAGE", 0), ("S", name, title, detail, 1))
    shot("ask", ("P", "r1", "Bash", "npm run test", 1, 20))
    send(s, "X", "r1")
    send(s, "S", "run", "Running", "", 1)
    shot("monitor", ("PAGE", 1), ("M", 9400, 16384, 412000, 953000, 12, 3, 41, 1400000, 52000))
    shot("stats", ("PAGE", 2), ("U", 42, 8100, 18, "Thu 18:00", 3, "Opus", 38, 1.2, 120, 30, 1))
    send(s, "PAGE", 0)
    for name, days, month, day, hour in (("garden1", 1, 12, 10, 14), ("garden2", 4, 12, 14, 14),
                                         ("garden3", 6, 6, 10, 14), ("garden4", 20, 4, 10, 14)):
        grab(s, "PEEK", days, month, day, hour, 0).save(OUT / f"{name}.png")
    send(s, "PAGE", 0)
    send(s, "S", "idle", "Ready", "your turn", 0)
    print("screens saved to", OUT)


if __name__ == "__main__":
    main()
