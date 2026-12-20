"""Build the README pictures of the round boards: drawn devices around real screens (docs/screens/round-*)."""
import random
import sys

from PIL import Image, ImageDraw, ImageFilter

sys.dont_write_bytecode = True
from make_renders import CORAL, DOCS, INK, MUTED, PAPER, centred, save_gif  # noqa: E402


def device(screen, size):
    """A round board in a metal ring, `size` pixels across, with `screen` (240x240) lit in it."""
    big = size * 3  # drawn large and scaled down for smooth edges
    img = Image.new("RGBA", (big, big), (0, 0, 0, 0))
    shadow = Image.new("RGBA", img.size, (0, 0, 0, 0))
    ImageDraw.Draw(shadow).ellipse([big * 0.07, big * 0.11, big * 0.95, big * 0.99], fill=(0, 0, 0, 180))
    img.alpha_composite(shadow.filter(ImageFilter.GaussianBlur(big * 0.025)))
    d = ImageDraw.Draw(img)

    def disc(radius, colour):
        d.ellipse([big / 2 - radius * big, big / 2 - radius * big, big / 2 + radius * big, big / 2 + radius * big], fill=colour)

    disc(0.46, (150, 156, 170))
    disc(0.447, (84, 88, 100))
    disc(0.432, (38, 40, 48))
    disc(0.395, (4, 4, 6))
    across = int(big * 0.75)
    mask = Image.new("L", (across, across), 0)
    ImageDraw.Draw(mask).ellipse([0, 0, across - 1, across - 1], fill=255)
    img.paste(screen.resize((across, across), Image.LANCZOS), ((big - across) // 2, (big - across) // 2), mask)
    return img.resize((size, size), Image.LANCZOS)


def stars(width, height, count, seed):
    img = Image.new("RGBA", (width, height), PAPER)
    d, rng = ImageDraw.Draw(img), random.Random(seed)
    for _ in range(count):
        x, y = rng.randrange(width), rng.randrange(height)
        d.ellipse([x, y, x + 1, y + 1], fill=(80, 82, 110))
    return img


def screen(name):
    return Image.open(DOCS / "screens" / f"round-{name}.png").convert("RGB")


def main():
    hero = stars(1280, 600, 120, 3)
    d = ImageDraw.Draw(hero)
    centred(d, 640, 56, "Plant a seed, in the round", 46, INK)
    centred(d, 640, 102, "Little mascots circle the big one: one for each Claude Code session", 23, CORAL)
    for i, (name, caption) in enumerate((("main", "Who is working"), ("ask", "Who needs you"), ("usage", "What is left"))):
        hero.alpha_composite(device(screen(name), 400), (20 + i * 420, 125))
        centred(d, 220 + i * 420, 545, caption, 22, INK)
    centred(d, 640, 580, "Waveshare 1.28 inch round touch boards  /  ESP32-S3 or RP2040", 18, MUTED)
    hero.convert("RGB").save(DOCS / "round.png", optimize=True)

    strips = [screen(name) for name in ("space", "campfire", "dive")]
    base = stars(840, 300, 50, 8)
    frames = []
    for f in range(strips[0].width // 240):
        card = base.copy()
        for i, strip in enumerate(strips):
            card.alpha_composite(device(strip.crop((f * 240, 0, f * 240 + 240, 240)), 280), (i * 280, 10))
        frames.append(card.convert("RGB"))
    save_gif(frames, DOCS / "round.gif", 200)
    print("round renders written to", DOCS)


if __name__ == "__main__":
    main()
