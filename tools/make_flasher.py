"""Write the web flasher's manifests (flash/manifests/) from the boards listed in host/setup.py.

    python tools/make_flasher.py VERSION      for example 1.5
"""
import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "host"))
from setup import BOARDS  # noqa: E402

# the boards offered on the page; "dongle" (the first firmware) is left to the command line
NAMES = {"cyd": "CYD ESP32-2432S028", "touch28": "Waveshare ESP32-S3-Touch-LCD-2.8",
         "round128": "Waveshare ESP32-S3-Touch-LCD-1.28", "jc3248": "Guition JC3248W535",
         "c6lcd147": "Waveshare ESP32-C6-LCD-1.47", "m5plus": "M5StickC Plus 1.1", "atoms3": "M5Stack AtomS3", "tdisplay": "LilyGO T-Display S3",
         "dongle-lvgl": "ESP32-S3 USB dongle, 160x80"}

out = ROOT / "flash" / "manifests"
out.mkdir(parents=True, exist_ok=True)
for key, name in NAMES.items():
    board = BOARDS[key]
    parts = []
    for offset, file in board["parts"]:
        assert (ROOT / board["folder"] / file).is_file(), f"{board['folder']}/{file} is missing"
        parts.append({"path": f"../../{board['folder']}/{file}", "offset": int(offset, 16)})
    manifest = {"name": f"Plant a seed - {name}", "version": sys.argv[1],
                # without these two, the tool erases the whole chip (and a planted garden) without asking
                "new_install_prompt_erase": True, "new_install_improv_wait_time": 0,
                "builds": [{"chipFamily": board["chip"], "parts": parts}]}
    (out / f"{key}.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8", newline="\n")
print(len(NAMES), "manifests written")
