"""Draw the T-Display's mascot: 12 animations of 8 frames at 120x120, smooth edges and a real alpha channel.

Writes assets/mascot.bin (embedded in the firmware, no upload needed) and assets/preview.png.
Layout of mascot.bin: for each animation in NAMES order, for each of the 8 frames, 120*120 pixels of 3 bytes:
RGB565 big-endian (which is LVGL's byte-swapped colour) then the alpha. Edit the drawing code and run it again.
"""
import math
from pathlib import Path

from PIL import Image, ImageDraw

SIZE, FRAMES, S = 120, 8, 4  # frame size, frames per animation, supersampling
HERE = Path(__file__).parent

NAMES = ["sleep", "idle", "think", "type", "read", "search", "run", "web", "agents", "ask", "done", "oops"]

BODY, SHADE, LIGHT = (222, 124, 90), (168, 84, 60), (244, 156, 118)
EYE, WHITE, GREY, DARK = (34, 22, 18), (255, 255, 255), (150, 158, 172), (58, 64, 78)
BLUE, YELLOW, GREEN = (90, 170, 255), (255, 214, 64), (90, 220, 120)
RED, PINK, PAPER = (255, 80, 80), (255, 140, 200), (236, 238, 244)


class Pen:
    """Everything is given in 120x120 units and drawn four times larger, then shrunk, so edges are smooth."""

    def __init__(self):
        self.img = Image.new("RGBA", (SIZE * S, SIZE * S), (0, 0, 0, 0))
        self.d = ImageDraw.Draw(self.img)

    def _paint(self, fn, fill):
        """Shapes with some transparency are drawn on their own layer, then blended in."""
        if len(fill) == 4 and fill[3] < 255:
            layer = Image.new("RGBA", self.img.size, (0, 0, 0, 0))
            fn(ImageDraw.Draw(layer))
            self.img.alpha_composite(layer)
        else:
            fn(self.d)

    def box(self, x, y, w, h, fill, r=0):
        self._paint(lambda d: d.rounded_rectangle([x * S, y * S, (x + w) * S - 1, (y + h) * S - 1], r * S, fill=fill), fill)

    def disc(self, x, y, r, fill):
        self._paint(lambda d: d.ellipse([(x - r) * S, (y - r) * S, (x + r) * S, (y + r) * S], fill=fill), fill)

    def oval(self, x, y, rx, ry, fill):
        self._paint(lambda d: d.ellipse([(x - rx) * S, (y - ry) * S, (x + rx) * S, (y + ry) * S], fill=fill), fill)

    def line(self, pts, fill, w=2):
        def draw(d):
            d.line([(px * S, py * S) for px, py in pts], fill=fill, width=int(w * S), joint="curve")
            for px, py in (pts[0], pts[-1]):
                d.ellipse([(px - w / 2) * S, (py - w / 2) * S, (px + w / 2) * S, (py + w / 2) * S], fill=fill)
        self._paint(draw, fill)

    def poly(self, pts, fill):
        self._paint(lambda d: d.polygon([(px * S, py * S) for px, py in pts], fill=fill), fill)

    def arc(self, x, y, rx, ry, a0, a1, fill, w=2):
        self._paint(lambda d: d.arc([(x - rx) * S, (y - ry) * S, (x + rx) * S, (y + ry) * S], a0, a1, fill=fill, width=int(w * S)), fill)

    def done(self):
        return self.img.resize((SIZE, SIZE), Image.LANCZOS)


def critter(p, dx=0, dy=0, eyes="open", look=0, arms=(0, 0), legs=0, squash=0, shadow=True):
    x, y = 24 + dx, 34 + dy + squash * 3.4
    h = 50 - squash * 3.4
    if shadow:
        p.oval(60 + dx, 103, 40, 5, (0, 0, 0, 60))
    for i, lx in enumerate((4, 19, 47, 62)):  # legs
        lift = 5 if legs and (i + legs) % 2 else 0
        p.box(x + lx, y + h - 6, 9, 18 - lift, SHADE, 3)
    for side, ax in enumerate((x - 14, x + 72)):  # arms
        p.box(ax, y + 17 + arms[side] * 3.4, 14, 14, BODY, 6)
        p.box(ax + 2, y + 27 + arms[side] * 3.4, 10, 3, SHADE, 1.5)
    p.box(x, y, 72, h, SHADE, 11)  # body: the shade shows at the bottom
    p.box(x, y, 72, h - 7, BODY, 11)
    p.box(x + 5, y + 4, 62, h * 0.30, LIGHT + (150,), 8)  # a soft light on top
    for cx in (x + 9, x + 63):  # cheeks
        p.oval(cx, y + 28, 5, 3.2, PINK + (95,))
    for ex in (x + 20 + look * 3.4, x + 52 + look * 3.4):
        ey = y + 10
        if eyes == "open":
            p.box(ex - 5, ey - 1, 10, 18, EYE, 5)
            p.disc(ex - 1.5, ey + 4, 2.6, WHITE)
        elif eyes == "closed":
            p.arc(ex, ey + 8, 6, 5, 20, 160, EYE, 3)
        elif eyes == "happy":
            p.arc(ex, ey + 12, 7, 8, 200, 340, EYE, 3)
        elif eyes == "wide":
            p.disc(ex, ey + 8, 9, WHITE)
            p.disc(ex + look, ey + 8, 5, EYE)
            p.disc(ex + look - 1.5, ey + 6, 1.8, WHITE)
        elif eyes == "dizzy":
            p.line([(ex - 5, ey + 3), (ex + 5, ey + 13)], EYE, 3)
            p.line([(ex + 5, ey + 3), (ex - 5, ey + 13)], EYE, 3)


def sleep(p, f):
    critter(p, eyes="closed", squash=2 if f >= 4 else 1)
    for i in range(2):
        t = (f + i * 4) % 8
        x, y, s = 88 + t * 2, 38 - t * 3.2, 8 + t
        p.line([(x, y), (x + s, y), (x, y + s), (x + s, y + s)], BLUE + (max(60, 255 - t * 22),), 3)


def idle(p, f):
    critter(p, dy=2 if f in (2, 3, 6, 7) else 0, eyes="closed" if f == 5 else "open", look=(-1, -1, 0, 0, 1, 1, 0, 0)[f])


def think(p, f):
    critter(p, dy=2, look=1 if f < 4 else -1, arms=(0, -4))
    for i, (x, y, r) in enumerate(((92, 38, 4), (101, 27, 6), (108, 11, 9))):
        if f % 4 > i:
            p.disc(x, y, r, WHITE)


def type_(p, f):
    critter(p, dy=-10, arms=(3 + f % 2 * 2, 5 - f % 2 * 2))
    p.box(6, 90, 108, 22, DARK, 5)
    p.box(8, 91, 104, 3, (255, 255, 255, 40), 2)
    for row in range(2):
        for i in range(12):
            on = (i + row * 5) % 12 == (f * 5) % 12
            p.box(11 + i * 8.4, 97 + row * 7, 6.4, 5, WHITE if on else GREY, 1.5)


def read(p, f):
    critter(p, dy=-10, look=(-1, -1, 0, 0, 1, 1, 0, -1)[f], arms=(5, 5))
    p.box(18, 82, 84, 32, PAPER, 4)
    p.box(59, 82, 2, 32, GREY, 0)
    for y in (90, 97, 104):
        p.line([(25, y), (52, y)], GREY, 2.2)
        p.line([(68, y), (95, y)], GREY, 2.2)
    if f >= 6:  # a page turns
        p.poly([(60, 82), (92, 76), (94, 108), (60, 114)], (200, 204, 214))


def search(p, f):
    dx = (-3, -2, 0, 2, 3, 2, 0, -2)[f] * 2
    critter(p, dx=dx, look=1, arms=(0, 2))
    cx, cy = 96 + dx * 0.4, 70 + (f % 4 > 1) * 3
    p.line([(cx + 10, cy + 10), (cx + 22, cy + 22)], SHADE, 6)
    p.disc(cx, cy, 15, WHITE)
    p.disc(cx, cy, 11.5, BLUE)
    p.disc(cx - 4, cy - 4, 3.2, (255, 255, 255, 200))


def run(p, f):
    critter(p, dy=-3 - (f % 2) * 3, legs=1 + f % 2, arms=((-2, 2) if f % 2 else (2, -2)), look=1)
    for i, y in enumerate((30, 60, 90)):
        x = 112 - (f * 22 + i * 40) % 128
        p.line([(x, y), (x + 14, y)], GREEN + (200,), 3)


def web(p, f):
    critter(p, dy=6, look=-1, arms=(0, -3))
    p.disc(92, 22, 21, BLUE)
    p.arc(92, 22, 21, 21, 0, 360, (200, 230, 255), 2)
    for k in (0, 1):
        x = 78 + (f + k * 4) % 8 * 2.5
        p.box(x, 10 + k * 14, 10, 6, GREEN, 3)
        p.box(x + 8, 14 + k * 10, 8, 5, GREEN, 2.5)
    p.arc(92, 22, 21, 8, 0, 360, (200, 230, 255, 160), 1.5)


def agents(p, f):
    critter(p, dy=-14, eyes="happy" if f % 4 < 2 else "open")
    for i, ox in enumerate((4, 44, 84)):
        y = 90 + 4 * ((f + i * 2) % 4 < 2)
        p.box(ox, y, 32, 20, SHADE, 6)
        p.box(ox, y, 32, 16, BODY, 6)
        p.box(ox + 7, y + 4, 4, 7, EYE, 2)
        p.box(ox + 21, y + 4, 4, 7, EYE, 2)


def ask(p, f):
    critter(p, dy=-(7 if f % 4 < 2 else 0), eyes="wide", look=1, arms=(0, -6 if f % 2 else -3))
    c = YELLOW if f % 4 < 2 else RED
    p.box(100, 4, 11, 26, c, 5)
    p.disc(105.5, 40, 6, c)


def done(p, f):
    jump = (0, -3, -6, -7, -6, -3, 0, 0)[f]
    critter(p, dy=jump * 3.4, eyes="happy", arms=(-5, -5) if jump else (0, 0), squash=2 if f == 7 else 0)
    cols = (YELLOW, GREEN, BLUE, PINK, RED)
    for i in range(16):
        x = (i * 47 + 9) % 112 + math.sin(f + i) * 6
        y = (i * 27 + f * 14) % 108
        p.box(x, y, 6, 3, cols[i % 5], 1)


def oops(p, f):
    critter(p, dx=(-3, 3)[f % 2] if f < 4 else 0, eyes="dizzy")
    y = 28 + f * 3
    p.poly([(104, y), (111, y + 13), (104, y + 20), (97, y + 13)], BLUE)
    p.disc(103, y + 14, 2, (255, 255, 255, 190))
    for i in range(3):  # little stars going round
        a = f / 8 * 2 * math.pi + i * 2.1
        p.disc(60 + math.cos(a) * 30, 24 + math.sin(a) * 6, 3, YELLOW)


DRAW = {"sleep": (sleep, 300), "idle": (idle, 220), "think": (think, 180), "type": (type_, 110), "read": (read, 200),
        "search": (search, 150), "run": (run, 90), "web": (web, 150), "agents": (agents, 150), "ask": (ask, 130),
        "done": (done, 100), "oops": (oops, 140)}


def pack(img):
    out = bytearray()
    for r, g, b, a in img.getdata():
        v = (r >> 3) << 11 | (g >> 2) << 5 | b >> 3
        out += bytes((v >> 8, v & 255, a))
    return out


def main():
    data = bytearray()
    sheet = Image.new("RGBA", (SIZE * FRAMES, SIZE * len(NAMES)), (14, 17, 22, 255))
    for row, name in enumerate(NAMES):
        for f in range(FRAMES):
            p = Pen()
            DRAW[name][0](p, f)
            img = p.done()
            data += pack(img)
            sheet.alpha_composite(img, (f * SIZE, row * SIZE))
    (HERE / "mascot.bin").write_bytes(data)
    sheet.convert("RGB").save(HERE / "preview.png")
    print(f"{len(data) // 1024} KB, durations (ms): {[DRAW[n][1] for n in NAMES]}")


if __name__ == "__main__":
    main()
