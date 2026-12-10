"""Draw the critter animations and export them for the dongle.

Each .anm file: b"ANM1", width, height, frame count (u8 each), frame duration in
10 ms units (u8), then the frames as little-endian RGB565, row by row.
Edit the drawing code, run this, then run host/upload_sprites.py.
"""
import math
import struct
from pathlib import Path

from PIL import Image, ImageDraw

SIZE = 32
FRAMES = 8
OUT = Path(__file__).parent / "out"

BG = (0, 0, 0)
BODY = (217, 119, 87)
SHADE = (168, 84, 60)
EYE = (30, 20, 16)
WHITE = (255, 255, 255)
GREY = (120, 128, 140)
DARK = (60, 66, 78)
BLUE = (90, 170, 255)
YELLOW = (255, 214, 64)
GREEN = (90, 220, 120)
RED = (255, 80, 80)
PINK = (255, 130, 200)


def critter(d, dx=0, dy=0, eyes="open", look=0, arms=(0, 0), legs=0, squash=0):
    """The little orange creature. dx/dy move it, squash flattens it."""
    x, y = 6 + dx, 11 + dy + squash
    h = 14 - squash
    d.rectangle([x, y, x + 19, y + h - 1], fill=BODY)
    d.rectangle([x, y + h - 2, x + 19, y + h - 1], fill=SHADE)
    for side, ax in enumerate((x - 4, x + 20)):
        ay = y + 5 + arms[side]
        d.rectangle([ax, ay, ax + 3, ay + 3], fill=BODY)
    for i, lx in enumerate((x + 1, x + 5, x + 13, x + 17)):
        lift = 1 if legs and (i + legs) % 2 else 0
        d.rectangle([lx, y + h, lx + 1, y + h + 3 - lift], fill=SHADE)
    for ex in (x + 4 + look, x + 14 + look):
        ey = y + 3
        if eyes == "open":
            d.rectangle([ex, ey, ex + 1, ey + 3], fill=EYE)
        elif eyes == "closed":
            d.rectangle([ex - 1, ey + 2, ex + 2, ey + 2], fill=EYE)
        elif eyes == "happy":
            d.point([(ex - 1, ey + 2), (ex, ey + 1), (ex + 1, ey + 1), (ex + 2, ey + 2)], fill=EYE)
        elif eyes == "wide":
            d.rectangle([ex - 1, ey, ex + 2, ey + 3], fill=WHITE)
            d.rectangle([ex, ey + 1, ex + 1, ey + 2], fill=EYE)
        elif eyes == "dizzy":
            d.line([ex - 1, ey, ex + 2, ey + 3], fill=EYE)
            d.line([ex + 2, ey, ex - 1, ey + 3], fill=EYE)


def sleep(d, f):
    critter(d, eyes="closed", squash=2 if f >= 4 else 1)
    for i in range(2):
        t = (f + i * 4) % 8
        x, y, s = 22 + t, 10 - t, 2 + t // 3
        d.line([x, y, x + s, y], fill=BLUE)
        d.line([x + s, y, x, y + s], fill=BLUE)
        d.line([x, y + s, x + s, y + s], fill=BLUE)


def idle(d, f):
    critter(d, dy=1 if f in (2, 3, 6, 7) else 0, eyes="closed" if f == 5 else "open",
            look=(-1, -1, 0, 0, 1, 1, 0, 0)[f])


def think(d, f):
    critter(d, dy=1, look=1 if f < 4 else -1, arms=(0, -4))
    for i, (x, y, r) in enumerate(((21, 8, 1), (24, 5, 2), (27, 2, 2))):
        if f % 4 > i:
            d.ellipse([x - r, y - r, x + r, y + r], fill=WHITE)


def type_(d, f):
    critter(d, dy=-3, eyes="open", arms=(3 + f % 2 * 2, 5 - f % 2 * 2))
    d.rectangle([2, 25, 29, 30], fill=DARK)
    for i in range(12):
        d.point((4 + i * 2, 27 + i % 2), fill=WHITE if i == (f * 5) % 12 else GREY)


def read(d, f):
    critter(d, dy=-3, look=(-1, -1, 0, 0, 1, 1, 0, -1)[f], arms=(5, 5))
    d.rectangle([6, 22, 25, 30], fill=WHITE)
    d.line([15, 22, 15, 30], fill=GREY)
    for y in (24, 26, 28):
        d.line([8, y, 13, y], fill=GREY)
        d.line([18, y, 23, y], fill=GREY)
    if f >= 6:
        d.polygon([(16, 22), (22, 20), (23, 28), (16, 30)], fill=GREY)


def search(d, f):
    dx = (-3, -2, 0, 2, 3, 2, 0, -2)[f]
    critter(d, dx=dx, look=1, arms=(0, 2))
    cx, cy = 24 + dx // 2, 19 + (f % 4 > 1)
    d.line([cx + 3, cy + 3, cx + 6, cy + 6], fill=SHADE, width=2)
    d.ellipse([cx - 4, cy - 4, cx + 4, cy + 4], fill=BLUE, outline=WHITE)
    d.point((cx - 2, cy - 2), fill=WHITE)


def run(d, f):
    critter(d, dy=-(f % 2) - 1, legs=1 + f % 2, arms=((-2, 2) if f % 2 else (2, -2)), look=1)
    for i, y in enumerate((8, 17, 25)):
        x = 30 - (f * 6 + i * 11) % 34
        d.line([x, y, x + 3, y], fill=GREEN)


def web(d, f):
    critter(d, dy=2, look=-1, arms=(0, -3))
    d.ellipse([20, 0, 31, 11], fill=BLUE)
    for k in (0, 1):
        x = 21 + (f + k * 4) % 8
        d.line([x, 3, x + 2, 4], fill=GREEN, width=2)
        d.line([x, 8, x + 1, 8], fill=GREEN, width=2)


def agents(d, f):
    critter(d, dy=-4, eyes="happy" if f % 4 < 2 else "open")
    for i, ox in enumerate((2, 12, 22)):
        y = 25 + ((f + i * 2) % 4 < 2)
        d.rectangle([ox, y, ox + 7, y + 4], fill=BODY)
        d.point([(ox + 2, y + 1), (ox + 5, y + 1)], fill=EYE)
        d.point([(ox + 1, y + 5), (ox + 6, y + 5)], fill=SHADE)


def ask(d, f):
    critter(d, dy=-(2 if f % 4 < 2 else 0), eyes="wide", arms=(0, -6 if f % 2 else -3))
    colour = YELLOW if f % 4 < 2 else RED
    d.rectangle([27, 0, 29, 6], fill=colour)
    d.rectangle([27, 8, 29, 10], fill=colour)


def done(d, f):
    jump = (0, -3, -6, -7, -6, -3, 0, 0)[f]
    critter(d, dy=jump, eyes="happy", arms=(-5, -5) if jump else (0, 0), squash=2 if f == 7 else 0)
    colours = (YELLOW, GREEN, BLUE, PINK, RED)
    for i in range(14):
        x = (i * 13 + 3) % 32 + int(math.sin(f + i) * 2)
        y = (i * 7 + f * 4) % 30
        d.rectangle([x, y, x + 1, y], fill=colours[i % 5])


def oops(d, f):
    critter(d, dx=(-1, 1)[f % 2] if f < 4 else 0, eyes="dizzy")
    y = 8 + f
    d.polygon([(27, y), (29, y + 4), (27, y + 6), (25, y + 4)], fill=BLUE)


ANIMS = {  # name: (draw function, milliseconds per frame)
    "sleep": (sleep, 300), "idle": (idle, 220), "think": (think, 180), "type": (type_, 110),
    "read": (read, 200), "search": (search, 150), "run": (run, 90), "web": (web, 150),
    "agents": (agents, 150), "ask": (ask, 130), "done": (done, 100), "oops": (oops, 140),
}


def rgb565(img):
    return b"".join(struct.pack("<H", (r >> 3) << 11 | (g >> 2) << 5 | b >> 3)
                    for r, g, b in img.getdata())


def main():
    OUT.mkdir(exist_ok=True)
    sheet = Image.new("RGB", (SIZE * FRAMES, SIZE * len(ANIMS)), BG)
    for row, (name, (draw, ms)) in enumerate(ANIMS.items()):
        data = bytearray(b"ANM1" + bytes((SIZE, SIZE, FRAMES, ms // 10)))
        for f in range(FRAMES):
            img = Image.new("RGB", (SIZE, SIZE), BG)
            draw(ImageDraw.Draw(img), f)
            data += rgb565(img)
            sheet.paste(img, (f * SIZE, row * SIZE))
        (OUT / f"{name}.anm").write_bytes(data)
    sheet.resize((sheet.width * 3, sheet.height * 3), Image.NEAREST).save(OUT / "preview.png")
    print(f"{len(ANIMS)} animations written to {OUT}")


if __name__ == "__main__":
    main()
