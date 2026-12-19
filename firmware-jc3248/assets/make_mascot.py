"""The T-Display's mascot for the JC3248W535: 128x128, already laid on the card colour, run-length packed to fit its flash.

Writes assets/mascot.bin (embedded in the firmware) and assets/preview.png. The drawing itself is in
../../firmware-tdisplay/assets/make_mascot.py. Layout of mascot.bin: 97 little-endian uint32 offsets (frame i of
animation a is number a*8+i; the last one is the end of the file), then per frame runs of 3 bytes:
count (1..255), RGB565 big-endian.
"""
import struct
import sys
from pathlib import Path

from PIL import Image

HERE = Path(__file__).parent
sys.path.insert(0, str(HERE.parent.parent / "firmware-tdisplay" / "assets"))
import make_mascot as art  # noqa: E402

SIZE = 128
CARD = (0x1A, 0x20, 0x29, 255)  # C_CARD in src/main.cpp


def rle(img):
    pixels = [(r >> 3) << 11 | (g >> 2) << 5 | b >> 3 for r, g, b in img.getdata()]
    out, i = bytearray(), 0
    while i < len(pixels):
        n = 1
        while n < 255 and i + n < len(pixels) and pixels[i + n] == pixels[i]:
            n += 1
        out += bytes((n, pixels[i] >> 8, pixels[i] & 255))
        i += n
    return out


def main():
    frames = []
    sheet = Image.new("RGB", (SIZE * art.FRAMES, SIZE * len(art.NAMES)))
    for row, name in enumerate(art.NAMES):
        for f in range(art.FRAMES):
            pen = art.Pen()
            art.DRAW[name][0](pen, f)
            img = Image.new("RGBA", (SIZE, SIZE), CARD)
            img.alpha_composite(pen.img.resize((SIZE, SIZE), Image.LANCZOS))  # from the large drawing: stays sharp
            img = img.convert("RGB")
            frames.append(rle(img))
            sheet.paste(img, (f * SIZE, row * SIZE))
    offsets, at = [], 4 * (len(frames) + 1)
    for data in frames:
        offsets.append(at)
        at += len(data)
    (HERE / "mascot.bin").write_bytes(struct.pack(f"<{len(frames) + 1}I", *offsets, at) + b"".join(frames))
    sheet.save(HERE / "preview.png")
    print(f"{at // 1024} KB, durations (ms): {[art.DRAW[n][1] for n in art.NAMES]}")


if __name__ == "__main__":
    main()
