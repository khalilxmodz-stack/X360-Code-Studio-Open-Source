#!/usr/bin/env python3
import pathlib
import sys

if len(sys.argv) != 3:
    raise SystemExit("usage: bin2c.py input.bin output.h")

source = pathlib.Path(sys.argv[1]).read_bytes()
if len(source) != 446:
    raise SystemExit(f"expected 446-byte MBR bootstrap, got {len(source)}")

lines = []
for offset in range(0, len(source), 12):
    lines.append("    " + ", ".join(f"0x{byte:02X}" for byte in source[offset:offset + 12]) + ",")

target = pathlib.Path(sys.argv[2])
target.parent.mkdir(parents=True, exist_ok=True)
target.write_text(
    "#ifndef KIX_MBR_BOOT_H\n#define KIX_MBR_BOOT_H\n"
    "#include <stdint.h>\n"
    "static const uint8_t kix_mbr_boot_code[446] = {\n"
    + "\n".join(lines)
    + "\n};\n#endif\n",
    encoding="ascii"
)
