"""Copy the whole project onto the dongle's SD card (folder /kit), so the card can seed another computer."""
import sys
import time
from pathlib import Path

from device import open_usb as open_dongle
from upload_sprites import put

ROOT = Path(__file__).resolve().parent.parent
TOP = ("README.md", "SEED.md", "LETTER.md", "LICENSE", "plant.py", "requirements.txt")
FOLDERS = {"host": "*.py", "sprites": "*.py", "tools": "*.py", "release": "*.bin",
           "firmware": "*.[ip][ny]*", "firmware/src": "*.*", "docs": "*.[pg][ni][gf]", "docs/screens": "*.png",
           "firmware-cyd": "*.ini", "firmware-cyd/include": "*.h", "firmware-cyd/src": "*.*",
           "firmware-waveshare": "*.[ic][ns][iv]", "firmware-waveshare/include": "*.h", "firmware-waveshare/src": "*.*",
           "firmware-waveshare/assets": "*.*",
           "release/cyd": "*.bin", "release/touch28": "*.bin", "release/jc3248": "*.bin",
           "firmware-jc3248": "*.[ic][ns][iv]", "firmware-jc3248/include": "*.h", "firmware-jc3248/src": "*.*",
           "firmware-jc3248/assets": "*.*", "firmware-jc3248/test-bringup": "*.cpp",
           "release/c6lcd147": "*.bin", "firmware-c6": "*.[icp][nsy]*", "firmware-c6/include": "*.h",
           "firmware-c6/src": "*.*", "firmware-c6/assets": "*.*",
           "release/round128": "*.bin", "firmware-round": "*.[icp][nsy]*", "firmware-round/include": "*.h",
           "firmware-round/src": "*.*", "firmware-round/assets": "*.*",
           "release/rp2040-128": "*.uf2", "firmware-rp2040": "*.[ip][ny]*", "firmware-rp2040/include": "*.h",
           "firmware-rp2040/src": "*.*", "firmware-rp2040/assets": "*.*",
           "release/atoms3": "*.bin", "firmware-atoms3": "*.[icp][nsy]*", "firmware-atoms3/include": "*.h",
           "firmware-atoms3/src": "*.*", "firmware-atoms3/assets": "*.*",
           "release/m5plus": "*.bin", "firmware-m5": "*.[icp][nsy]*", "firmware-m5/include": "*.h",
           "firmware-m5/src": "*.*", "firmware-m5/assets": "*.*",
           "firmware-cyd/assets": "*.*",
           "release/dongle-lvgl": "*.bin", "firmware-lvgl": "*.[icp][nsy]*", "firmware-lvgl/include": "*.h",
           "firmware-lvgl/src": "*.*",
           "release/tdisplay": "*.bin", "firmware-tdisplay": "*.[icp][nsy]*", "firmware-tdisplay/include": "*.h",
           "firmware-tdisplay/src": "*.*", "firmware-tdisplay/assets": "*.*",
           ".claude/skills/plant-setup": "*.md"}


def kit_files():
    files = [ROOT / name for name in TOP]
    for folder, pattern in FOLDERS.items():
        files += sorted((ROOT / folder).glob(pattern))
    return [f for f in files if f.is_file()]


def main():
    s = open_dongle()
    if not s:
        sys.exit("Dongle not found (is the bridge holding the port?)")
    time.sleep(2.5)
    files = kit_files()
    for path in files:
        name = "kit/" + path.relative_to(ROOT).as_posix()
        for attempt in range(1, 4):
            time.sleep(2.5 if attempt > 1 else 0)
            s.reset_input_buffer()
            try:
                put(s, name, path.read_bytes())
                break
            except IOError as error:
                print(f"{name}, attempt {attempt}: {error}")
        else:
            sys.exit(f"gave up on {name}")
    print(f"{len(files)} files are on the card, in /kit")


if __name__ == "__main__":
    main()
