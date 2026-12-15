"""Measure the new via1 and via2 against the GF180 DRC via rules.

The boxes come from fix_vdd_via.py, so the probe always measures the shapes
that the fix writes.  Rules (drc/rule_decks/via.rb):
  V1.1/V2.1  via size 0.26
  V1.3a      via1 fully under metal1
  V1.4a      metal2 overlap of via1 >= 0.01 (every side)
  V2.3b      metal2 overlap of via2 >= 0.01 (every side)
  V2.4a      metal3 overlap of via2 >= 0.01 (every side)
The test grows the via by 0.010 and by 0.011 um: empty at 0.010 means an
enclosure of at least 0.010 on every side; a spill at 0.011 means it is not
larger than 0.010.
"""
import sys
import pya

sys.path.insert(0, "build/production/path_b/macro")
from fix_vdd_via import OUT, VIA1, VIA2  # noqa: E402

ly = pya.Layout()
ly.read(OUT)
top = ly.cell("grx930_test_chip")


def region(l, d):
    r = pya.Region()
    r.insert(top.begin_shapes_rec(ly.layer(l, d)))
    return r.merged()


m1, m2, m3 = region(34, 0), region(36, 0), region(42, 0)

CASES = [("via1", VIA1, m1, "M1", m2, "M2"), ("via2", VIA2, m2, "M2", m3, "M3")]
for name, box, low, low_name, up, up_name in CASES:
    own = pya.Region(box)
    print("%s %s: %.2f x %.2f um" % (name, box, (box.right - box.left) / 1000.0,
                                     (box.top - box.bottom) / 1000.0))
    print("  outside %s: %.4f um^2   outside %s: %.4f um^2" % (
        low_name, (own - low).area() / 1e6, up_name, (own - up).area() / 1e6))
    for d, tag in ((10, "0.010"), (11, "0.011")):
        print("  grown %s um: outside %s %.4f um^2, outside %s %.4f um^2" % (
            tag, low_name, (own.sized(d) - low).area() / 1e6,
            up_name, (own.sized(d) - up).area() / 1e6))
