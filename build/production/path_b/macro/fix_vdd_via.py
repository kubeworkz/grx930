#!/usr/bin/env python3
"""Connect the floating VDD pad (net 1052) to the real VDD stack.

The pad is M1 x 253.520..255.760, y 1900.170..1902.460 um (inside fill cells).
The M2 under the pad is only a 0.28 um neck at x 253.100..253.380 (the VSS
stripe's top), so a via there would short VDD to VSS.  The VDD M2 collector is
the neck at x 256.460..256.740 (the wide part of that stripe is above and below
this row).  Extend the pad's M1 strip to x 256.740 and put one via1 cut
(0.26 x 0.26 um) at 256.470..256.730, 1901.000..1901.260 um: M1 covers it
(0.01 margin right, 1.0 left, 0.83/1.20 vertical) and the M2 neck covers it
with 0.01 on both sides, the GF180 minimum (V1.3a, V1.4a).

That M2 segment has no via2, so it never reaches M3.  The M3 strap at
 y 1900.160..1901.760 is the VSS strap: its via3 cuts land on the wide M4
 stripes centred at 1529.28 and 2849.28 um, which are on the VSS grid
 (x = 29.28 + 30k).  The VDD strap is y 1910.160..1911.760: its via3 cuts land
 on the M4 stripes on the VDD grid (x = 14.28 + 30k, e.g. the 1.6 um stripe at
 253.480..255.080), and that M4 stripe ties by via4 to the M5 VDD rails.
Add one via2 cut (0.26 x 0.26 um) at 256.470..256.730, 1910.870..1911.130 um:
it sits inside the M2 neck (x 256.460..256.740, continuous y 1867.86..1936.74)
and inside the M3 VDD strap.
"""
import argparse

import pya

GDS = "build/production/path_b/macro/grx930_test_chip_macro_tied.gds"
OUT = "build/production/path_b/macro/grx930_test_chip_macro_tied_via3.gds"
TOP = "grx930_test_chip"
EXT = pya.Box(255760, 1900170, 256740, 1902460)
VIA1 = pya.Box(256470, 1901000, 256730, 1901260)
VIA2 = pya.Box(256470, 1910870, 256730, 1911130)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--gds", default=GDS, help="input tied macro GDS (default: %(default)s)")
    ap.add_argument("--out", default=OUT, help="output macro GDS (default: %(default)s)")
    args = ap.parse_args()
    ly = pya.Layout()
    ly.read(args.gds)
    top = ly.cell(TOP)
    top.shapes(ly.layer(34, 0)).insert(EXT)
    top.shapes(ly.layer(35, 0)).insert(VIA1)
    top.shapes(ly.layer(38, 0)).insert(VIA2)
    ly.write(args.out)
    print("wrote", args.out, "ext", EXT, "via1", VIA1, "via2", VIA2, "top bbox", top.bbox())


if __name__ == "__main__":
    main()
