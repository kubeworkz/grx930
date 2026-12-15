#!/usr/bin/env python3
"""Delete the fix12 _076858_ M4 bar from the fix16 stitched die (no replacement shape).

The fix12 bar is one raw top-level M4 (46/0) shape (1814800,1474500;1870500,1475200)
in die coordinates.  The two bridge stubs are separate raw shapes and stay:
left stub  (1814800,1474500;1815500,1481800)
right stub (1869800,1474500;1870500,1475600)
Only the bar raw shape is erased.  No new shape is added (no bottom bar).  The
input GDS is never overwritten.
"""

import argparse
import hashlib
import json
import os
import sys

import pya

TOPCELL = "grx930_test_chip"
M4 = (46, 0)
FULL_BRIDGE = (1814800, 1474500, 1870500, 1475200)
LEFT_STUB = (1814800, 1474500, 1815500, 1481800)
RIGHT_STUB = (1869800, 1474500, 1870500, 1475600)


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as fh:
        for chunk in iter(lambda: fh.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def raw_box_count(shapes, box):
    n = 0
    for s in shapes.each():
        if s.is_text():
            continue
        b = s.bbox()
        if (b.left, b.bottom, b.right, b.top) == box:
            n += 1
    return n


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--gds", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--report", required=True)
    ap.add_argument("--topcell", default=TOPCELL)
    args = ap.parse_args()

    if os.path.exists(args.out) or os.path.exists(args.report):
        raise SystemExit("refusing to overwrite existing output")

    ly = pya.Layout()
    ly.read(args.gds)
    top = ly.cell(args.topcell)
    if top is None:
        raise SystemExit("no cell " + args.topcell)
    li = ly.layer(*M4)
    sh = top.shapes(li)
    raw_before = sh.size()

    if raw_box_count(sh, FULL_BRIDGE) != 1:
        raise SystemExit("expected exactly one raw M4 bar shape " + str(FULL_BRIDGE))
    if raw_box_count(sh, LEFT_STUB) != 1 or raw_box_count(sh, RIGHT_STUB) != 1:
        raise SystemExit("left/right bridge stub raw shape missing")

    bar = None
    for s in sh.each():
        if s.is_text():
            continue
        b = s.bbox()
        if (b.left, b.bottom, b.right, b.top) == FULL_BRIDGE:
            bar = s
            break
    sh.erase(bar)
    if raw_box_count(sh, FULL_BRIDGE) != 0:
        raise SystemExit("bar shape is still present after erase")
    if raw_box_count(sh, LEFT_STUB) != 1 or raw_box_count(sh, RIGHT_STUB) != 1:
        raise SystemExit("stub shape lost after erase")

    ly.write(args.out)
    record = {
        "input": args.gds,
        "input_sha256": sha256(args.gds),
        "output": args.out,
        "output_sha256": sha256(args.out),
        "output_bytes": os.path.getsize(args.out),
        "topcell": args.topcell,
        "m4_raw_before": raw_before,
        "m4_raw_after": sh.size(),
        "bar_removed": list(FULL_BRIDGE),
        "left_stub_kept": list(LEFT_STUB),
        "right_stub_kept": list(RIGHT_STUB),
        "added": [],
        "note": "delete only the fix12 M4 bar raw shape; no bottom bar; stripes and stubs stay",
    }
    with open(args.report, "w") as fh:
        json.dump(record, fh, indent=1)
    print(json.dumps(record, indent=1))
    print("WRITE_OK", flush=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
