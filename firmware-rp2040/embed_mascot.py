# Writes src/mascot.h from assets/mascot.bin: this platform has no "embed files".
from pathlib import Path

Import("env")  # noqa: F821
root = Path(env["PROJECT_DIR"])  # noqa: F821
data = (root / "assets" / "mascot.bin").read_bytes()
text = "// Made by embed_mascot.py from assets/mascot.bin.\nstatic const uint8_t mascotData[] = {\n"
text += "".join(",".join(map(str, data[i:i + 32])) + ",\n" for i in range(0, len(data), 32)) + "};\n"
header = root / "src" / "mascot.h"
if not header.exists() or header.read_text() != text:
    header.write_text(text)

