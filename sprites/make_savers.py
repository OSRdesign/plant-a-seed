"""Full-screen screensaver scenes (160x80), written next to the other animations.

Every scene loops seamlessly. Spoilers below.
Run this, then host/upload_sprites.py.
"""
import math
import random

from PIL import Image, ImageDraw

from make_sprites import (BG, BLUE, BODY, DARK, EYE, GREEN, GREY, OUT, PINK, RED, SHADE, WHITE,
                          YELLOW, critter, rgb565)

W, H, FRAMES, MS = 160, 80, 80, 100
TAU = math.pi * 2


def hero(d, x, y, **kw):
    """The mascot with its body's top-left corner at x, y (body 20x14, plus legs)."""
    critter(d, dx=int(x) - 6, dy=int(y) - 11, **kw)


def stars(d, f, seed, count, speed, colour, height=H):
    """Stars drifting left; speed is in whole screen widths per loop."""
    rng = random.Random(seed)
    for _ in range(count):
        x, y = rng.randrange(W), rng.randrange(height)
        d.point(((x - f * speed * W // FRAMES) % W, y), fill=colour)


# ---- 1. staying long enough ------------------------------------------------
# Plant a seed, stay through the seasons, carry the next seed onward. The camera
# ends SPACING pixels further on, where the picture matches the first frame, so
# the loop plants an endless orchard.
SPACING = 116
SPOT = 100  # where the seed goes


def mix(a, b, k):
    k = max(0.0, min(1.0, k))
    return tuple(int(x + (y - x) * k) for x, y in zip(a, b))


def span(f, a, b):
    return max(0.0, min(1.0, (f - a) / (b - a)))


def season(f):
    """(leaf colour or None when bare, blossom amount, snow amount)"""
    summer, autumn, pink = (60, 165, 80), (225, 130, 40), (255, 170, 205)
    if f < 60:
        return mix(pink, summer, span(f, 40, 60)), 1 - span(f, 40, 60), 0.0
    if f < 166:
        return mix(summer, autumn, span(f, 132, 148)), 0.0, 0.0
    if f < 190:
        return None, 0.0, span(f, 166, 174)
    return mix((130, 200, 110), pink, span(f, 192, 204)), span(f, 192, 204), 1 - span(f, 190, 196)


def tree(d, x, grown, f):
    if grown <= 0 or x < -40 or x > W + 40:
        return
    leaf, blossom, snow = season(f)
    top = 64 - int(4 + 26 * grown)
    wood = (110, 70, 45)
    d.line([x, 64, x, top], fill=wood, width=1 + int(grown * 4))
    if grown < 0.25:
        d.ellipse([x - 5, top - 2, x, top + 1], fill=(120, 210, 90))
        d.ellipse([x, top - 3, x + 5, top], fill=(120, 210, 90))
        return
    for dx, dy in ((-16, -8), (15, -10), (-6, -18), (7, -3)):
        d.line([x, top + 4, x + int(dx * grown), top + int(dy * grown)], fill=wood, width=2 if grown > 0.6 else 1)
    blobs = ((-15, -8, 11), (14, -9, 12), (0, -18, 14), (-4, -3, 12), (8, -2, 9))
    if leaf is not None:
        for dx, dy, r in blobs:
            cx, cy, r = x + dx * grown, top + dy * grown, r * grown
            d.ellipse([cx - r, cy - r, cx + r, cy + r], fill=leaf)
        rng = random.Random(7)
        for i in range(26):
            dx, dy, r = blobs[i % 5]
            px = x + (dx + rng.uniform(-r, r) * 0.7) * grown
            py = top + (dy + rng.uniform(-r, r) * 0.7) * grown
            if blossom > i / 26:
                d.rectangle([px, py, px + 1, py + 1], fill=WHITE if i % 3 else PINK)
            elif 90 <= f < 132 and i % 4 == 0:  # summer fruit
                d.ellipse([px - 1, py - 1, px + 1, py + 1], fill=RED)
    if snow > 0.5:
        for dx, dy in ((-16, -8), (15, -10), (-6, -18), (7, -3)):
            d.line([x + dx - 3, top + dy - 1, x + dx + 3, top + dy - 1], fill=WHITE)


def wish(d, f):
    # sky: three quick days and nights while the sapling grows
    night = (1 - math.cos(span(f, 48, 96) * 3 * TAU)) / 2 if 48 <= f < 96 else 0.0
    sky = mix((110, 175, 235), (140, 160, 190), span(f, 160, 170) - span(f, 188, 198))
    sky = mix(sky, (14, 18, 48), night)
    d.rectangle([0, 0, W, H], fill=sky)
    if 48 <= f < 96:
        arc = span(f, 48, 96) * 3 % 1
        x, y = arc * 190 - 15, 34 - math.sin(arc * math.pi) * 26
        colour = (240, 240, 210) if night > 0.5 else YELLOW
        d.ellipse([x - 5, y - 5, x + 5, y + 5], fill=colour)
        rng = random.Random(8)
        for _ in range(20):
            sx, sy = rng.randrange(W), rng.randrange(30)
            if night > 0.6:
                d.point((sx, sy), fill=WHITE)
    else:
        d.ellipse([140, 5, 152, 17], fill=(255, 225, 110))

    pan = int(SPACING * span(f, 210, 240))
    leaf, blossom, snow = season(f)
    ground = mix(mix((80, 150, 70), (150, 130, 60), span(f, 134, 150) - span(f, 188, 200)), (225, 232, 245), snow)
    ground = mix(ground, (20, 40, 40), night * 0.6)
    d.rectangle([0, 64, W, H], fill=ground)
    for i in range(14):
        gx = (i * 29 % SPACING - pan) % SPACING
        for base in (gx, gx + SPACING):
            gy = 67 + i * 5 % 11
            d.line([base, gy, base, gy + 1], fill=mix(ground, (0, 0, 0), 0.3))
            if i % 4 == 0 and snow < 0.1:
                d.point((base, gy - 1), fill=YELLOW if i % 8 else WHITE)

    grown = span(f, 34, 96)
    tree(d, SPOT - SPACING - pan, 1.0, f)       # the one planted last time
    tree(d, SPOT - pan, grown, f)               # the one being planted now
    tree(d, SPOT + SPACING - pan, 0.0, f)       # next spot, still empty

    if 134 <= f < 176:  # falling leaves
        for i in range(16):
            age = f - 134 - i * 2
            if 0 <= age:
                y = min(30 + i % 4 * 5 + age * 2, 68 + i % 5 * 2)
                x = SPOT - 26 + i * 37 % 52 + (math.sin(age / 2 + i) * 4 if y < 66 else 0)
                d.rectangle([x, y, x + 2, y + 1], fill=(225, 130, 40) if i % 2 else (200, 80, 40))
    if 164 <= f < 192:
        for i in range(46):
            x = (i * 53 + math.sin((f + i) / 4) * 3) % W
            y = (i * 31 + f * 2) % H
            d.point((x, y), fill=WHITE)

    # the gardener
    x, y, kw = 62, 50, {"look": 1}
    if f < 14:                       # kneel and set the seed down
        k = span(f, 2, 14)
        sx, sy = 86 + k * (SPOT - 86), 54 + k * 11
        kw.update(arms=(0, int(k * 4)), squash=int(k * 3))
        d.ellipse([sx - 1, sy - 1, sx + 2, sy + 2], fill=YELLOW)
    elif f < 24:                     # pat the soil
        kw.update(squash=2, arms=(0, 4 if f % 4 < 2 else 2), eyes="happy")
        d.ellipse([SPOT - 5, 62, SPOT + 5, 66], fill=(110, 70, 45))
    elif f < 46:                     # water it
        kw.update(arms=(0, -2))
        d.rectangle([85, 49, 93, 56], fill=GREY)
        d.line([93, 51, 99, 48], fill=GREY, width=2)
        for i in range(5):
            age = (f + i * 2) % 10
            dx, dy = 99 + age // 3, 49 + age * 1.6
            d.line([dx, dy, dx, dy + 1], fill=(25, 70, 190))
    elif f < 96:                     # wait, day after day
        kw.update(squash=3, eyes="closed" if night > 0.6 else "open")
    elif f < 132:                    # a visitor
        k = span(f, 98, 112)
        bx, by = 10 + k * 60, 8 + k * 38 + (math.sin(f) * 3 if k < 1 else 0)
        kw.update(squash=3, eyes="happy" if k >= 1 else "open", look=0 if k >= 1 else -1)
    elif f < 166:
        kw.update(squash=3, look=1)
    elif f < 190:                    # stays through the winter
        x = 62 + (f % 4 < 2 and f < 180)
        kw.update(squash=3, eyes="closed" if f > 176 else "open")
    elif f < 210:                    # spring: a new seed drifts down
        k = span(f, 196, 208)
        kw.update(eyes="happy", arms=(0, -4), squash=1 if f % 8 < 4 else 0)
        if f >= 196:
            sx, sy = SPOT - 6 - k * 14 + math.sin(k * 9) * 3, 28 + k * 24
            d.ellipse([sx - 1, sy - 1, sx + 2, sy + 2], fill=YELLOW)
    else:                            # carry it on
        walking = f < 238
        kw.update(legs=1 + f // 2 % 2 if walking else 0, arms=(0, 0))
        d.ellipse([85, 53, 88, 56], fill=YELLOW)
    if f < 2:
        d.ellipse([85, 53, 88, 56], fill=YELLOW)
    hero(d, x, y, **kw)
    if 166 <= f < 192:               # scarf
        top = y + 8 + kw.get("squash", 0)
        d.rectangle([x, top, x + 19, top + 2], fill=RED)
        d.rectangle([x + 2, top + 2, x + 5, top + 7], fill=RED)
    if 96 <= f < 134:                # the bird, which ends up on the gardener's head
        if f >= 124:
            bx, by = 70 + (f - 124) * 9, 46 - (f - 124) * 4
        flap = f % 4 < 2 and (f < 112 or f >= 124)
        d.ellipse([bx - 3, by, bx + 3, by + 5], fill=BLUE)
        d.point((bx + 2, by + 1), fill=EYE)
        d.line([bx + 4, by + 2, bx + 5, by + 2], fill=YELLOW)
        d.line([bx - 2, by + 2, bx - 5, by - 2 if flap else by + 3], fill=WHITE)
    if 200 <= f < 214:               # a little heart
        hx, hy = 70, 40 - (f - 200) // 2
        d.rectangle([hx, hy, hx + 2, hy + 2], fill=RED)
        d.rectangle([hx + 4, hy, hx + 6, hy + 2], fill=RED)
        d.polygon([(hx, hy + 2), (hx + 6, hy + 2), (hx + 3, hy + 6)], fill=RED)


# ---- spacewalk -----------------------------------------------------------
def space(d, f):
    t = f / FRAMES
    stars(d, f, 1, 40, 1, (90, 90, 120))
    stars(d, f, 2, 18, 2, WHITE)
    d.ellipse([112, 44, 176, 108], fill=(70, 90, 190))
    d.ellipse([122, 52, 140, 62], fill=GREEN)
    d.ellipse([140, 66, 158, 76], fill=GREEN)
    rx = int(-30 + (t * 2 % 1) * 230)  # a rocket flies past twice per loop
    d.polygon([(rx, 8), (rx + 12, 8), (rx + 17, 11), (rx + 12, 14), (rx, 14)], fill=GREY)
    d.point((rx + 8, 11), fill=BLUE)
    d.polygon([(rx, 9), (rx - 6 - f % 3 * 2, 11), (rx, 13)], fill=YELLOW)
    x = 62 + math.sin(t * TAU) * 18
    y = 32 + math.sin(t * TAU * 2) * 9
    d.line([(0, 70), (x * 0.5, y + 34 + math.sin(t * TAU * 3) * 6), (x, y + 8)], fill=GREY)  # tether
    hero(d, x, y, eyes="happy" if 20 < f < 40 else "open", arms=(-3, 2) if f % 20 < 10 else (2, -3))
    d.arc([x - 4, y - 7, x + 23, y + 17], 150, 390, fill=WHITE)  # helmet
    d.line([x + 1, y - 3, x + 5, y - 5], fill=WHITE)


# ---- campfire ------------------------------------------------------------
def campfire(d, f):
    rng = random.Random(3)
    for i in range(34):
        x, y = rng.randrange(W), rng.randrange(40)
        if (f // 5 + i) % 7:
            d.point((x, y), fill=WHITE if i % 3 else (130, 130, 170))
    d.ellipse([132, 6, 146, 20], fill=(250, 240, 190))
    d.ellipse([137, 4, 151, 18], fill=BG)
    if 30 <= f < 42:  # shooting star
        k = f - 30
        d.line([20 + k * 7, 4 + k * 2, 32 + k * 7, 8 + k * 2], fill=WHITE)
    for x, h in ((6, 30), (20, 22), (146, 28)):
        d.polygon([(x - 9, 68), (x, 68 - h), (x + 9, 68)], fill=(20, 70, 50))
    d.rectangle([0, 68, W, H], fill=(40, 28, 20))
    flick = (0, 3, 1, 4, 2)[f % 5]
    d.ellipse([60, 56, 100, 74], fill=(90, 45, 20))  # glow
    d.polygon([(68, 66), (74, 50 - flick), (78, 58), (82, 44 + flick), (92, 66)], fill=RED)
    d.polygon([(73, 66), (79, 52 + flick), (87, 66)], fill=YELLOW)
    d.line([68, 68, 92, 64], fill=SHADE, width=3)
    d.line([68, 64, 92, 68], fill=SHADE, width=3)
    for i in range(6):
        age = (f * 2 + i * 13) % 40
        d.point((78 + i % 3 * 4 + math.sin(age / 4 + i) * 4, 48 - age), fill=YELLOW if age < 20 else RED)
    toast = (f % 40) / 40
    mallow = (255, int(250 - toast * 130), int(235 - toast * 180))
    eating = f % 40 >= 34
    hero(d, 36, 50, eyes="happy" if eating else "open", look=1, arms=(0, -1))
    if not eating:
        d.line([59, 54, 74, 48], fill=GREY)
        d.rectangle([73, 45, 78, 50], fill=mallow)
    hero(d, 108, 50 + (f % 20 < 10), eyes="closed", look=-1)
    for i in range(2):  # the friend dozes off
        age = (f + i * 20) % 40
        x, y = 130 + age // 5, 46 - age // 2
        d.line([(x, y), (x + 3, y), (x, y + 3), (x + 3, y + 3)], fill=BLUE)


# ---- bug hunt ------------------------------------------------------------
def bughunt(d, f):
    stars(d, f, 4, 20, 1, (90, 90, 120), 40)
    for i in range(3):  # hills, one screen per loop
        x = (i * 80 - f * 3) % 240 - 60
        d.ellipse([x, 52, x + 70, 90], fill=(25, 60, 55))
    d.rectangle([0, 66, W, H], fill=(60, 66, 78))
    for i in range(9):
        x = (i * 20 - f * 4) % 180 - 10
        d.line([x, 72, x + 6, 72], fill=GREY)
    jump = 0
    for start in (0, 40):  # two bugs per loop, each meets the hero at x = 34
        bx = 34 + (start + 20 - f) % FRAMES * 4
        if bx > 200:
            bx -= FRAMES * 4
        dist = bx - 34
        if abs(dist) < 40:
            jump = int(26 * math.cos(dist / 40 * math.pi / 2))
        wiggle = f % 2
        d.ellipse([bx - 6, 57, bx + 6, 65], fill=GREEN)
        d.ellipse([bx - 9, 58, bx - 4, 64], fill=(40, 150, 80))
        d.point((bx - 8, 60), fill=RED)
        for k in (-3, 1, 5):
            d.line([bx + k, 64, bx + k + (wiggle * 2 - 1), 66], fill=GREEN)
    hero(d, 24, 49 - jump, look=1, legs=0 if jump else 1 + f % 2,
         eyes="happy" if jump > 18 else "open", arms=(-5, -5) if jump else ((-2, 2) if f % 2 else (2, -2)))
    score = f // 8
    for i in range(10):
        d.rectangle([106 + i * 5, 5, 108 + i * 5, 9], fill=YELLOW if i < score else DARK)


# ---- deep dive -----------------------------------------------------------
def dive(d, f):
    t = f / FRAMES
    d.rectangle([0, 0, W, H], fill=(8, 30, 70))
    d.rectangle([0, 70, W, H], fill=(150, 125, 80))
    for i, x in enumerate((8, 18, 140, 150)):
        pts = [(x + math.sin(t * TAU * 2 + y / 7 + i) * 3, y) for y in range(72, 38 + i * 5, -4)]
        d.line(pts, fill=(40, 140, 80), width=2)
    for i, (y, colour, speed) in enumerate(((14, YELLOW, 1), (34, PINK, -1), (56, (255, 150, 60), 2))):
        x = (i * 70 + f * speed * 2.5) % 200 - 20  # 200 px per loop per unit of speed
        s = 1 if speed > 0 else -1
        d.ellipse([x - 6, y - 4, x + 6, y + 4], fill=colour)
        flap = 3 + f % 2
        d.polygon([(x - 5 * s, y), (x - 11 * s, y - flap), (x - 11 * s, y + flap)], fill=colour)
        d.point((x + 3 * s, y - 1), fill=EYE)
    x = 70 + math.sin(t * TAU) * 28
    y = 34 + math.sin(t * TAU * 3) * 5
    hero(d, x, y, legs=1 + f // 3 % 2, look=1 if math.cos(t * TAU) > 0 else -1,
         arms=(-2, 2) if f % 16 < 8 else (2, -2))
    d.rectangle([x + 2, y + 1, x + 18, y + 8], outline=YELLOW)  # diving mask
    d.line([(x + 21, y + 6), (x + 22, y - 6), (x + 19, y - 8)], fill=YELLOW)
    for i in range(7):
        age = (f + i * 23) % 40
        bx, by = x + 20 + math.sin(age / 3 + i) * 3, y - 8 - age * 1.3
        r = 1 + age // 14
        d.ellipse([bx - r, by - r, bx + r, by + r], outline=(170, 220, 255))


SCENES = ((wish, 240), (space, FRAMES), (campfire, FRAMES), (bughunt, FRAMES), (dive, FRAMES))
STORY = (8, 34, 72, 112, 148, 182, 204, 226)  # frames shown on the preview sheet


def main():
    OUT.mkdir(exist_ok=True)
    sheet = Image.new("RGB", (W * 4 + 6, H * 2 + 2), WHITE)
    for n, (scene, frames) in enumerate(SCENES):
        data = bytearray(b"ANM1" + bytes((W, H, frames, MS // 10)))
        for f in range(frames):
            img = Image.new("RGB", (W, H), BG)
            scene(ImageDraw.Draw(img), f)
            data += rgb565(img)
            if scene is wish and f in STORY:
                i = STORY.index(f)
                sheet.paste(img, (i % 4 * (W + 2), i // 4 * (H + 2)))
        (OUT / f"saver{n}.anm").write_bytes(data)
    sheet.resize((sheet.width * 2, sheet.height * 2), Image.NEAREST).save(OUT / "savers.png")
    print(f"{len(SCENES)} scenes written to {OUT}")


if __name__ == "__main__":
    main()
