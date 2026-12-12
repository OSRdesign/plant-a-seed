"""Build the README pictures: renders of the dongle (drawn, not photographed) around real screens."""
import random
import sys
from pathlib import Path

from PIL import Image, ImageDraw, ImageFilter, ImageFont

ROOT = Path(__file__).resolve().parent.parent
DOCS = ROOT / "docs"
sys.path.insert(0, str(ROOT / "sprites"))
sys.dont_write_bytecode = True
import make_savers  # noqa: E402

PAPER, INK, MUTED = (22, 24, 34), (244, 238, 228), (150, 150, 168)
CORAL = (217, 119, 87)


def font(size):
    return ImageFont.load_default(size=size)


def dongle(screen, scale=3):
    """The USB stick, with `screen` (160x80) lit in it."""
    sw, sh = 160 * scale, 80 * scale
    pad, plug = 12 * scale, 30 * scale
    w, h = plug + sw + pad * 3, sh + pad * 2
    img = Image.new("RGBA", (w + 40, h + 40), (0, 0, 0, 0))
    shadow = Image.new("RGBA", img.size, (0, 0, 0, 0))
    ImageDraw.Draw(shadow).rounded_rectangle([plug + 20, 30, w + 20, h + 30], 8 * scale, fill=(0, 0, 0, 170))
    img.alpha_composite(shadow.filter(ImageFilter.GaussianBlur(12)))
    d = ImageDraw.Draw(img)
    mid = 20 + h // 2
    d.rounded_rectangle([20, mid - 15 * scale, 20 + plug + 20, mid + 15 * scale], 2 * scale, fill=(196, 200, 208))
    for y in (mid - 8 * scale, mid + 3 * scale):
        d.rectangle([20 + 7 * scale, y, 20 + 13 * scale, y + 5 * scale], fill=(120, 124, 134))
    d.rounded_rectangle([20 + plug, 20, 20 + w, 20 + h], 8 * scale, fill=(38, 40, 48), outline=(86, 90, 102), width=2)
    x, y = 20 + plug + pad, 20 + pad
    d.rectangle([x - 6, y - 6, x + sw + 5, y + sh + 5], fill=(6, 6, 8))
    img.paste(screen.resize((sw, sh), Image.NEAREST), (x, y))
    d.ellipse([20 + w - pad - 2, mid - 5 * scale, 20 + w - 6, mid + 5 * scale], fill=(70, 73, 84))
    return img


def save_gif(frames, path, duration):
    """One palette for the whole animation: per-frame palettes made some viewers show wrong colours."""
    picks = frames[::max(1, len(frames) // 12)]
    sample = Image.new("RGB", (picks[0].width, picks[0].height * len(picks)))
    for i, frame in enumerate(picks):
        sample.paste(frame, (0, i * picks[0].height))
    palette = sample.quantize(colors=255, dither=Image.Dither.NONE)
    out = [frame.quantize(palette=palette, dither=Image.Dither.NONE) for frame in frames]
    out[0].save(path, save_all=True, append_images=out[1:], duration=duration, loop=0, optimize=False, disposal=1)


def screen(name):
    return Image.open(DOCS / "screens" / f"{name}.png").convert("RGB")


def wish_frame(f):
    img = Image.new("RGB", (160, 80))
    make_savers.wish(ImageDraw.Draw(img), f)
    return img


def centred(d, x, y, text, size, colour):
    d.text((x, y), text, font=font(size), fill=colour, anchor="mm")


def sheet(names_and_captions, columns, path, title):
    one = dongle(screen(names_and_captions[0][0]), 2)
    rows = (len(names_and_captions) + columns - 1) // columns
    cell_w, cell_h = one.width + 10, one.height + 36
    img = Image.new("RGBA", (cell_w * columns + 30, cell_h * rows + 80), PAPER)
    d = ImageDraw.Draw(img)
    centred(d, img.width // 2, 38, title, 30, INK)
    for i, (name, caption) in enumerate(names_and_captions):
        x, y = 15 + i % columns * cell_w, 70 + i // columns * cell_h
        img.alpha_composite(dongle(screen(name), 2), (x, y))
        centred(d, x + cell_w // 2 + 20, y + one.height + 6, caption, 18, MUTED)
    img.convert("RGB").save(path)


def social():
    """1280x640 card for the repository's social preview: the companion at work and the tree it keeps."""
    img = Image.new("RGBA", (1280, 640), PAPER)
    d = ImageDraw.Draw(img)
    rng = random.Random(5)
    for _ in range(110):
        x, y = rng.randrange(1280), rng.randrange(640)
        d.ellipse([x, y, x + 2, y + 2], fill=(70, 72, 98))
    centred(d, 640, 62, "Plant a seed", 72, INK)
    centred(d, 640, 128, "A desk companion for Claude Code, and a tree that grows with your days", 26, CORAL)
    for i, (name, caption) in enumerate((("run", "Shows what Claude is doing"), ("garden4", "Keeps a tree that grows"))):
        one = dongle(screen(name), 3)
        one = one.resize((one.width * 4 // 5, one.height * 4 // 5), Image.LANCZOS)
        x = 40 + i * 620
        img.alpha_composite(one, (x, 190))
        centred(d, x + one.width // 2 + 14, 190 + one.height + 22, caption, 26, INK)
    centred(d, 640, 612, "ESP32 USB dongle  /  CYD touch screen  /  Bluetooth  /  open source", 20, MUTED)
    img.convert("RGB").save(DOCS / "social.png")


def main():
    DOCS.mkdir(exist_ok=True)
    hero = Image.new("RGBA", (1280, 720), PAPER)
    d = ImageDraw.Draw(hero)
    rng = random.Random(11)
    for i in range(130):
        x, y = rng.randrange(1280), rng.randrange(330)
        d.ellipse([x, y, x + 2, y + 2], fill=(90, 92, 120))
    centred(d, 640, 80, "Plant a seed", 76, INK)
    centred(d, 640, 148, "A tiny tree that grows with the days you spend with Claude Code", 28, CORAL)
    big = dongle(wish_frame(204), 4)
    hero.alpha_composite(big, ((1280 - big.width) // 2, 180))
    centred(d, 640, 680, "ESP32-S3 USB dongle  /  0.96 inch screen  /  one button  /  no hurry", 22, MUTED)
    hero.convert("RGB").save(DOCS / "hero.png")

    frames = []
    for f in range(0, 240, 2):
        card = Image.new("RGBA", dongle(wish_frame(0), 3).size, PAPER)
        card.alpha_composite(dongle(wish_frame(f), 3))
        frames.append(card.convert("RGB"))
    save_gif(frames, DOCS / "wish.gif", 200)

    scenes = (make_savers.space, make_savers.campfire, make_savers.bughunt, make_savers.dive)
    frames = []
    for f in range(0, 80, 2):
        card = Image.new("RGB", (160 * 4 + 5 * 6, 80 + 12), PAPER)
        for i, scene in enumerate(scenes):
            img = Image.new("RGB", (160, 80))
            scene(ImageDraw.Draw(img), f)
            card.paste(img, (6 + i * 166, 6))
        card = card.resize((card.width * 2, card.height * 2), Image.NEAREST)
        frames.append(card)
    save_gif(frames, DOCS / "scenes.gif", 200)

    sheet([("type", "coding"), ("run", "running"), ("done", "done"),
           ("ask", "needs you"), ("monitor", "your PC"), ("stats", "your plan")], 3, DOCS / "companion.png", "A companion while you work")
    sheet([("garden1", "the day you plant it"), ("garden2", "a few days in"),
           ("garden3", "summer"), ("garden4", "spring")], 2, DOCS / "garden.png", "...and the rest you find out by staying")
    social()
    print("renders written to", DOCS)


if __name__ == "__main__":
    main()
