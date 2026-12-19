"""The T-Display's mascot at 90x90, run-length packed for the M5StickC Plus.

Writes assets/mascot.bin (embedded in the firmware). The drawing is in ../../firmware-tdisplay/assets/make_mascot.py.
Layout: 97 little-endian uint32 offsets (frame i of animation a is number a*8+i; the last one is the end of the file),
then per frame runs of 4 bytes: count (1..255), then the pixel: RGB565 big-endian and alpha.
"""
import struct
import sys
from pathlib import Path

from PIL import Image

HERE = Path(__file__).parent
sys.path.insert(0, str(HERE.parent.parent / "firmware-tdisplay" / "assets"))
import make_mascot as art  # noqa: E402

SIZE = 90


def rle(img):
    pixels = []
    for r, g, b, a in img.getdata():
        v = (r >> 3) << 11 | (g >> 2) << 5 | b >> 3
        pixels.append(bytes((v >> 8, v & 255, a)) if a else b"\0\0\0")
    out, i = bytearray(), 0
    while i < len(pixels):
        n = 1
        while n < 255 and i + n < len(pixels) and pixels[i + n] == pixels[i]:
            n += 1
        out += bytes((n,)) + pixels[i]
        i += n
    return bytes(out)


def main():
    frames = []
    for name in art.NAMES:
        for f in range(art.FRAMES):
            pen = art.Pen()
            art.DRAW[name][0](pen, f)
            frames.append(rle(pen.img.resize((SIZE, SIZE), Image.LANCZOS).convert("RGBA")))
    offsets, at = [], 4 * (len(frames) + 1)
    for data in frames:
        offsets.append(at)
        at += len(data)
    (HERE / "mascot.bin").write_bytes(struct.pack(f"<{len(frames) + 1}I", *offsets, at) + b"".join(frames))
    print(f"{at // 1024} KB")


if __name__ == "__main__":
    main()
