#!/usr/bin/env python3
"""Convert a raw binary image to byte-addressed Verilog hex for the SoC smoke test."""
import sys
from pathlib import Path


def main(argv):
    if len(argv) != 3:
        print(f"usage: {argv[0]} <in.bin> <out.hex>", file=sys.stderr)
        return 1
    data = Path(argv[1]).read_bytes()
    lines = ["@00000000"]
    for i in range(0, len(data), 16):
        lines.append(" ".join(f"{b:02x}" for b in data[i:i + 16]))
    Path(argv[2]).write_text("\n".join(lines) + "\n")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
