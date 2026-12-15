#!/usr/bin/env python3
"""Build the Path B core macro from the stitched G0 core (tap + fill + PDN stitch).

- clip the top cell's shapes at CORE_AREA (442,442)-(3490,4680) um; cut the 9 signal
  routes and the VDD/VSS taps at the boundary;
- drop every instance that is not fully inside CORE_AREA (the die-edge via cells);
- rebase the top cell to (0,0); the macro boundary is 0 0 3048 4238 um;
- add the 11 pin labels (9 signals + VDD + VSS);
- write the macro GDS, the pin JSON, the LEF, the .vh, the .lib, the pin DEF and the
  macro CDL (the G0 CDL with the top ports connected and VDD/VSS added).
The G0 GDS, DEF and CDL are read only.
"""
import argparse
import json
import os
import re

import pya

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", "..", "..", ".."))
GDS = os.path.join(ROOT, "build", "lvs_chip", "rebased_tap_stream_out_filled_stitched_fix16.gds")
DEF = os.path.join(ROOT, "build", "lvs_chip", "eco_drop_2x2", "stage6", "eco_routed.def")
CDL = os.path.join(ROOT, "c930", "asic_gf180mcu", "build", "lvs_chip",
                   "rebased_tap_grx930_test_chip.cdl")
OUT = HERE
OUT_GDS = os.path.join(OUT, "grx930_test_chip_macro_tied.gds")
OUT_JSON = os.path.join(OUT, "macro_pins_tied.json")
OUT_LEF = os.path.join(OUT, "grx930_test_chip_macro_tied.lef")
OUT_VH = os.path.join(OUT, "grx930_test_chip_macro_tied.vh")
OUT_LIB = os.path.join(OUT, "grx930_test_chip_macro_tied.lib")
OUT_DEF = os.path.join(OUT, "grx930_test_chip_macro_tied.def")
OUT_CDL = os.path.join(OUT, "grx930_test_chip_macro_tied.cdl")

DBU = 1000                # 0.001 um
ORIGIN = (442, 442)       # CORE_AREA origin, um
BOX = pya.Box(442 * DBU, 442 * DBU, 3490 * DBU, 4680 * DBU)

# name, label layer, label x, label y (macro coords, um), side, old pin layer
PINS = [
    ("i_clk",        (36, 10), 2684.20, 0.26,   "bottom"),
    ("i_rst_n",      (36, 10), 2092.28, 4237.74, "top"),
    ("i_uart_rxd",   (34, 10), 3047.74, 2115.80, "right"),
    ("i_ext_irq",    (42, 10), 0.26,   3558.92, "left"),
    ("o_uart_txd",   (46, 10), 2188.04, 0.26,   "bottom"),
    ("o_gpio[0]",    (36, 10), 1889.56, 0.26,   "bottom"),
    ("o_gpio[1]",    (36, 10), 2707.72, 0.26,   "bottom"),
    ("o_gpio[2]",    (46, 10), 2661.80, 4237.74, "top"),
    ("o_gpio[3]",    (34, 10), 3047.74, 1787.64, "right"),
]
LABEL_TO_METAL = {(34, 10): (34, 0), (36, 10): (36, 0), (42, 10): (42, 0),
                  (46, 10): (46, 0), (81, 10): (81, 0)}
METALS = [(34, 0), (36, 0), (42, 0), (46, 0), (81, 0)]


def parse_specialnets(path):
    """VDD/VSS M5 strap y and VSS M4 stripe x, in macro coords (um)."""
    text = open(path, encoding="utf-8", errors="replace").read()
    s = text.index("SPECIALNETS")
    e = text.index("END SPECIALNETS", s)
    cur = None
    vdd_m5, vss_m5, vss_m4 = [], [], []
    shp = re.compile(
        r"(?:ROUTED|NEW|FIXED|COVER)\s+(Metal\d)\s+(?:(\d+)\s+)?\+\s*SHAPE\s+\w+\s*"
        r"\(\s*(-?\d+)\s+(-?\d+)\s*\)\s*\(\s*(-?\d+)\s+(-?\d+)\s*\)")
    for line in text[s:e].splitlines():
        m = re.match(r"\s+-\s+(\S+)\s", line)
        if m:
            cur = m.group(1)
            continue
        for mm in shp.finditer(line):
            lay = mm.group(1)
            x1, y1, x2, y2 = (int(mm.group(i)) for i in (3, 4, 5, 6))
            if lay == "Metal5":
                y = round((y1 + y2) / 2.0 / 2000.0 - ORIGIN[1], 3)
                if cur == "VDD":
                    vdd_m5.append(y)
                elif cur == "VSS":
                    vss_m5.append(y)
            elif lay == "Metal4" and cur == "VSS":
                x = round((x1 + x2) / 2.0 / 2000.0 - ORIGIN[0], 3)
                vss_m4.append(x)
    return sorted(set(vdd_m5)), sorted(set(vss_m5)), sorted(set(vss_m4))


def main():
    global GDS, OUT_GDS, OUT_JSON, OUT_LEF, OUT_VH, OUT_LIB, OUT_DEF, OUT_CDL
    ap = argparse.ArgumentParser()
    ap.add_argument("--gds", default=GDS, help="input die GDS (default: the fix16 stitched GDS)")
    ap.add_argument("--out-dir", default=OUT, help="output folder (default: this folder)")
    args = ap.parse_args()
    GDS = args.gds
    os.makedirs(args.out_dir, exist_ok=True)
    OUT_GDS = os.path.join(args.out_dir, os.path.basename(OUT_GDS))
    OUT_JSON = os.path.join(args.out_dir, os.path.basename(OUT_JSON))
    OUT_LEF = os.path.join(args.out_dir, os.path.basename(OUT_LEF))
    OUT_VH = os.path.join(args.out_dir, os.path.basename(OUT_VH))
    OUT_LIB = os.path.join(args.out_dir, os.path.basename(OUT_LIB))
    OUT_DEF = os.path.join(args.out_dir, os.path.basename(OUT_DEF))
    OUT_CDL = os.path.join(args.out_dir, os.path.basename(OUT_CDL))
    print("read", GDS, flush=True)
    ly = pya.Layout()
    ly.read(GDS)
    top = ly.cell("grx930_test_chip")
    print("top", top.name, "cells", ly.cells(), "dbu", ly.dbu, flush=True)

    # 1. instances: keep only those fully inside CORE_AREA
    n_in = n_cross = n_out = 0
    to_del = []
    for inst in top.each_inst():
        b = inst.bbox()
        inside = (b.left >= 442000 and b.bottom >= 442000 and b.right <= 3490000
                  and b.top <= 4680000)
        if inside:
            n_in += 1
        elif not (b.right < 442000 or b.left > 3490000 or b.top < 442000
                  or b.bottom > 4680000):
            n_cross += 1
            to_del.append(inst)
        else:
            n_out += 1
            to_del.append(inst)
    print(f"instances inside={n_in} crossing={n_cross} outside={n_out}", flush=True)
    allowed = ("via", "fill", "tap", "decap", "tie")
    non_via = sorted({i.cell.name for i in to_del
                      if not any(k in i.cell.name.lower() for k in allowed)})
    assert not non_via, "delete set contains cells that are not vias or fill/tap: %s" % non_via
    for inst in to_del:
        inst.delete()

    # 2. clip the top's own shapes; keep the inside labels
    n_lab_drop = n_lab_keep = 0
    for li in list(ly.layer_indexes()):
        sh = top.shapes(li)
        if sh.size() == 0:
            continue
        info = ly.get_info(li)
        if info.datatype == 10:
            keep = []
            for s in sh.each():
                if s.is_text():
                    pos = s.text.trans.disp
                    if BOX.contains(pos.x, pos.y):
                        keep.append(s.text)
                    else:
                        n_lab_drop += 1
            sh.clear()
            for t in keep:
                sh.insert(t)
                n_lab_keep += 1
        else:
            clip = pya.Region(sh) & pya.Region(BOX)
            sh.clear()
            for p in clip.each():
                sh.insert(p)
    print(f"labels kept={n_lab_keep} dropped={n_lab_drop}", flush=True)

    # The bottom VSS M5 strap's via row (VIA_via4_5_3200_6400_4_2_1240_1240) straddles
    # the boundary (its enclosure reaches 0.33 um outside). Drop that strap so the macro
    # has no metal outside the boundary; the bottom VSS tap is then the M4 stripes
    # (the findings' 1.44 um tap).
    shm5 = top.shapes(ly.layer(81, 0))
    n_m5_strap = 0
    for s in list(shm5.each()):
        if s.bbox().top < 447000:  # die coords: bottom strap top at 444.56 um
            shm5.erase(s)
            n_m5_strap += 1
    print(f"M5 bottom VSS strap shapes removed={n_m5_strap}", flush=True)

    # 3. rebase to the macro origin
    top.transform(pya.Trans(pya.Vector(-ORIGIN[0] * DBU, -ORIGIN[1] * DBU)))

    # 4. new pin labels
    for name, lab, x, y, side in PINS:
        li = ly.layer(*lab)
        top.shapes(li).insert(
            pya.Text(name, pya.Trans(pya.Vector(int(round(x * DBU)), int(round(y * DBU))))))
    vdd_m5, vss_m5, vss_m4 = parse_specialnets(DEF)
    vdd_top = max(vdd_m5)
    vss_bot = min(y for y in vss_m5 if y > 5)
    for name, x, y in (("VDD", 0.5, vdd_top), ("VSS", 0.5, vss_bot)):
        li = ly.layer(81, 10)
        top.shapes(li).insert(
            pya.Text(name, pya.Trans(pya.Vector(int(round(x * DBU)), int(round(y * DBU))))))
    print(f"power: VDD M5 straps={len(vdd_m5)} VSS M5={len(vss_m5)} VSS M4={len(vss_m4)}",
          f"VDD top={vdd_top} VSS bottom={vss_bot}", flush=True)

    # 5. measure the signal cut widths from the final metal
    regions = {}
    for m in METALS:
        regions[m] = pya.Region(top.shapes(ly.layer(*m)))
    pins = []
    for name, lab, x, y, side in PINS:
        metal = LABEL_TO_METAL[lab]
        if side == "bottom":
            win = pya.Box(int((x - 0.35) * DBU), 0, int((x + 0.35) * DBU), int(1 * DBU))
        elif side == "top":
            win = pya.Box(int((x - 0.35) * DBU), int(4237 * DBU), int((x + 0.35) * DBU),
                          int(4238 * DBU))
        elif side == "left":
            win = pya.Box(0, int((y - 0.35) * DBU), int(1 * DBU), int((y + 0.35) * DBU))
        else:
            win = pya.Box(int(3047 * DBU), int((y - 0.35) * DBU), int(3048 * DBU),
                          int((y + 0.35) * DBU))
        hit = regions[metal] & pya.Region(win)
        b = hit.bbox() if hit.size() else None
        if side in ("bottom", "top"):
            width = (b.width() / DBU) if b else None
        else:
            width = (b.height() / DBU) if b else None
        pins.append({"name": name, "metal": "%d/%d" % metal, "label": "%d/%d" % lab,
                     "x": x, "y": y, "side": side, "wire_width_um": width})
    print(json.dumps(pins, indent=1), flush=True)

    # 6. write the macro GDS
    ly.write(OUT_GDS)
    print("wrote", OUT_GDS, "top bbox", top.bbox(), flush=True)
    data = {"gds": os.path.basename(OUT_GDS), "top": "grx930_test_chip",
            "bbox_um": [0, 0, 3048, 4238],
            "instances": {"inside": n_in, "deleted_crossing": n_cross,
                          "deleted_outside": n_out},
            "labels": {"kept": n_lab_keep, "dropped": n_lab_drop},
            "pins": pins,
            "power": {"vdd_m5_y": vdd_m5, "vss_m5_y": vss_m5, "vss_m4_x": vss_m4,
                      "note": "bottom VSS M5 strap (y=0.96) removed: its via row straddles the "
                              "boundary by 0.33 um; bottom VSS tap is the M4 stripes"}}
    json.dump(data, open(OUT_JSON, "w"), indent=1)

    # 7. LEF
    def f(v):
        return ("%.3f" % v).rstrip("0").rstrip(".")

    lef = ["VERSION 5.8 ;", 'BUSBITCHARS "[]" ;', 'DIVIDERCHAR "/" ;',
           "UNITS", "  DATABASE MICRONS 1000 ;", "END UNITS", "",
           "MACRO grx930_test_chip", "  CLASS BLOCK ;",
           "  FOREIGN grx930_test_chip 0 0 ;", "  ORIGIN 0 0 ;",
           "  SIZE 3048 BY 4238 ;", "  SYMMETRY X Y ;"]
    for p in pins:
        w = p["wire_width_um"] or 0.28
        x, y, side = p["x"], p["y"], p["side"]
        lef.append("  PIN %s" % p["name"])
        lef.append("    DIRECTION %s ;" % ("INPUT" if p["name"].startswith("i_") else "OUTPUT"))
        lef.append("    USE SIGNAL ;")
        lef.append("    PORT")
        lef.append("      LAYER Metal%d ;" % {"34": 1, "36": 2, "42": 3, "46": 4,
                                                 "81": 5}[p["metal"].split("/")[0]])
        if side == "bottom":
            r = (x - w / 2, 0, x + w / 2, 0.52)
        elif side == "top":
            r = (x - w / 2, 4237.48, x + w / 2, 4238)
        elif side == "left":
            r = (0, y - w / 2, 0.52, y + w / 2)
        else:
            r = (3047.48, y - w / 2, 3048, y + w / 2)
        lef.append("        RECT %s %s %s %s ;" % tuple(f(v) for v in r))
        lef.append("    END")
        lef.append("  END %s" % p["name"])
    lef.append("  PIN VDD")
    lef.append("    DIRECTION INOUT ;")
    lef.append("    USE POWER ;")
    lef.append("    PORT")
    lef.append("      LAYER Metal5 ;")
    for y in vdd_m5:
        lef.append("        RECT 0 %s 0.5 %s ;" % (f(y - 1.6), f(y + 1.6)))
        lef.append("        RECT 3047.5 %s 3048 %s ;" % (f(y - 1.6), f(y + 1.6)))
    lef.append("    END")
    lef.append("  END VDD")
    lef.append("  PIN VSS")
    lef.append("    DIRECTION INOUT ;")
    lef.append("    USE GROUND ;")
    lef.append("    PORT")
    lef.append("      LAYER Metal5 ;")
    for y in vss_m5:
        if y < 5:
            continue  # bottom strap removed (its via row straddles the boundary)
        lef.append("        RECT 0 %s 0.5 %s ;" % (f(y - 1.6), f(y + 1.6)))
        lef.append("        RECT 3047.5 %s 3048 %s ;" % (f(y - 1.6), f(y + 1.6)))
    lef.append("    END")
    lef.append("    PORT")
    lef.append("      LAYER Metal4 ;")
    for x in vss_m4:
        lef.append("        RECT %s 0 %s 0.5 ;" % (f(x - 0.8), f(x + 0.8)))
    lef.append("    END")
    lef.append("  END VSS")
    lef.append("  OBS")
    for m in METALS:
        lef.append("    LAYER Metal%d ;" % int({"34": 1, "36": 2, "42": 3, "46": 4, "81": 5}[str(m[0])]))
        lef.append("      RECT 0 0 3048 4238 ;")
    lef.append("  END")
    lef.append("END grx930_test_chip")
    lef.append("")
    open(OUT_LEF, "w").write("\n".join(lef))

    # 8. .vh
    vh = ["// Path B macro black box: grx930_test_chip (built from the stitched G0 core).",
          "module grx930_test_chip (",
          "    input  wire i_clk,",
          "    input  wire i_rst_n,",
          "    input  wire i_uart_rxd,",
          "    input  wire i_ext_irq,",
          "    output wire o_uart_txd,",
          "    output wire [3:0] o_gpio,",
          "    inout  wire VDD,",
          "    inout  wire VSS",
          ");",
          "endmodule",
          ""]
    open(OUT_VH, "w").write("\n".join(vh))

    # 9. minimal .lib
    lib = ["library (grx930_test_chip) {", "  delay_model : table_lookup ;",
           "  cell (grx930_test_chip) {", "    area : 0 ;"]
    for n in ("i_clk", "i_rst_n", "i_uart_rxd", "i_ext_irq"):
        lib.append("    pin (%s) { direction : input ; }" % n)
    lib.append("    pin (o_uart_txd) { direction : output ; }")
    for i in range(4):
        lib.append('    pin ("o_gpio[%d]") { direction : output ; }' % i)
    lib.append("    pin (VDD) { direction : inout ; }")
    lib.append("    pin (VSS) { direction : inout ; }")
    lib += ["  }", "}", ""]
    open(OUT_LIB, "w").write("\n".join(lib))

    # 10. pin DEF stub (the full netlist is the G0 DEF + the macro CDL)
    d = ["VERSION 5.8 ;", 'DIVIDERCHAR "/" ;', 'BUSBITCHARS "[]" ;',
         "DESIGN grx930_test_chip ;", "UNITS DISTANCE MICRONS 2000 ;",
         "DIEAREA ( 0 0 ) ( 6096000 8476000 ) ;", "PINS 11 ;"]
    for p in pins:
        x, y, side = p["x"], p["y"], p["side"]
        pname = p["name"]
        direction = "INPUT" if pname.startswith("i_") else "OUTPUT"
        half = round((p["wire_width_um"] or 0.28) * 1000)
        if side in ("bottom", "top"):
            shape = "( -%d -520 ) ( %d 520 )" % (half, half)
        else:
            shape = "( -520 -%d ) ( 520 %d )" % (half, half)
        d += ["  - %s + NET %s + DIRECTION %s + USE SIGNAL" % (pname, pname, direction),
              "    + PORT", "      + LAYER Metal%d %s" % (
                  {"34": 1, "36": 2, "42": 3, "46": 4, "81": 5}[p["metal"].split("/")[0]],
                  shape),
              "      + PLACED ( %d %d ) N ;" % (round(x * 2000), round(y * 2000))]
    d += ["  - VDD + NET VDD + DIRECTION INOUT + USE POWER", "    + PORT",
          "      + LAYER Metal5 ( 0 -3200 ) ( 1000 3200 )",
          "      + PLACED ( 0 %d ) N ;" % round(vdd_top * 2000)]
    d += ["  - VSS + NET VSS + DIRECTION INOUT + USE GROUND", "    + PORT",
          "      + LAYER Metal4 ( -800 -500 ) ( 800 500 )",
          "      + PLACED ( 58560 500 ) N ;",
          "    + PORT", "      + LAYER Metal5 ( 0 -3200 ) ( 1000 3200 )",
          "      + PLACED ( 0 17600 ) N ;"]
    d += ["END PINS", "END DESIGN", ""]
    open(OUT_DEF, "w").write("\n".join(d))

    # 11. macro CDL: G0 CDL with the 9 signal ports connected and VDD/VSS added
    rename = {"_092203_": "o_uart_txd", "_090974_[24]": "o_gpio[0]",
              "_090974_[25]": "o_gpio[1]", "_090974_[26]": "o_gpio[2]",
              "_090974_[27]": "o_gpio[3]"}
    new_top = (".SUBCKT grx930_test_chip i_clk i_rst_n i_uart_rxd i_ext_irq o_uart_txd "
               "o_gpio[0] o_gpio[1] o_gpio[2] o_gpio[3] VDD VSS")
    lines = open(CDL, encoding="utf-8", errors="replace").read().splitlines()
    n_ren = 0
    out_lines = lines[:3] + [new_top]
    for line in lines[4:]:
        toks = line.split()
        if any(t in rename for t in toks):
            line = " ".join(rename.get(t, t) for t in toks)
            n_ren += 1
        out_lines.append(line)
    open(OUT_CDL, "w").write("\n".join(out_lines) + "\n")
    print("wrote CDL; renamed lines:", n_ren, flush=True)
    print("MACRO BUILD DONE", flush=True)


if __name__ == "__main__":
    main()
