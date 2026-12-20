# The platform builds C as C23, where LovyanGFX 1.2.7's QR code header no longer compiles (it declares its own
# "bool"): keep that declaration for the older C standards only.
from pathlib import Path

Import("env")  # noqa: F821
header = Path(env["PROJECT_LIBDEPS_DIR"]) / env["PIOENV"] / "LovyanGFX" / "src" / "lgfx" / "utility" / "lgfx_qrcode.h"  # noqa: F821
if header.exists():
    old, new = "#ifndef __cplusplus\ntypedef", "#if !defined(__cplusplus) && __STDC_VERSION__ < 202311L\ntypedef"
    text = header.read_bytes().decode("utf-8").replace("\r\n", "\n")
    if old in text:
        header.write_bytes(text.replace(old, new).encode("utf-8"))
