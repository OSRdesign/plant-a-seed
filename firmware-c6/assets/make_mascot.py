"""The T-Display's mascot, run-length packed to fit this board's 4 MB flash.

Reads ../../firmware-tdisplay/assets/mascot.bin (96 frames of 120x120, RGB565 + alpha) and writes assets/mascot.bin:
97 little-endian uint32 offsets (frame i of animation a is number a*8+i; the last one is the end of the file), then
per frame runs of 4 bytes: count (1..255), then the pixel's 3 bytes as LVGL wants them.
"""
import struct
from pathlib import Path

HERE = Path(__file__).parent
SIZE, FRAMES = 120, 96


def rle(frame):
    pixels = [frame[i:i + 3] if frame[i + 2] else b"\0\0\0" for i in range(0, len(frame), 3)]
    out, i = bytearray(), 0
    while i < len(pixels):
        n = 1
        while n < 255 and i + n < len(pixels) and pixels[i + n] == pixels[i]:
            n += 1
        out += bytes((n,)) + pixels[i]
        i += n
    return bytes(out)


def main():
    art = (HERE.parent.parent / "firmware-tdisplay" / "assets" / "mascot.bin").read_bytes()
    step = SIZE * SIZE * 3
    assert len(art) == step * FRAMES
    frames = [rle(art[f * step:(f + 1) * step]) for f in range(FRAMES)]
    offsets, at = [], 4 * (FRAMES + 1)
    for data in frames:
        offsets.append(at)
        at += len(data)
    (HERE / "mascot.bin").write_bytes(struct.pack(f"<{FRAMES + 1}I", *offsets, at) + b"".join(frames))
    print(f"{at // 1024} KB")


if __name__ == "__main__":
    main()
