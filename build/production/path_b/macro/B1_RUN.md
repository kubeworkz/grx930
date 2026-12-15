# Path B — Gate B1 run record (core macro, Step 1)

Date: 2026-12-13. Step 1 only. The wrapper is not assembled.

## Inputs (frozen, unchanged)

| file | SHA-256 |
|---|---|
| `build/production/final/grx930_test_chip_final.gds` | `8fdeb581…f766b62` |
| `build/lvs_chip/eco_drop_2x2/stage6/eco_routed.def` | `d8c7211b…579a01` |
| `c930/asic_gf180mcu/build/lvs_chip/rebased_tap_grx930_test_chip.cdl` | `1a29a6ad…75b717` |

## What the build did

Script: `build/production/path_b/macro/build_macro.py`. It cuts the frozen GDS at CORE_AREA
(442,442)–(3490,4680) µm, rebases to (0,0), and writes the macro: 3048 × 4238 µm, dbu 0.001,
top cell `grx930_test_chip` (1,554,307 instances inside).

- Deleted 101 crossing via instances (`VIA_via4_5_3200_6400_4_2_1240_1240`; the bottom VSS
  M4→M5 row; its enclosure reaches 0.33 µm outside the boundary) and 17 fully outside
  signal via cells.
- Removed the bottom VSS M5 strap (die y 442.96, metal to 444.56). Keeping it would leave metal
  outside the boundary; deleting only its vias would leave it floating. The bottom VSS tap is
  the M4 stripes (die x 471.28 … 3471.28; 1.44 µm inside; cut at the boundary; 101 stripes).
- Trimmed the left/right VDD/VSS M5 straps to the boundary (2.32 / 0.40 µm cut); cut the
  9 signal routes at the boundary.
- Added 11 labels on the `*10` layers at the cut ends: the 9 signals; VDD at (0.5, 4230.64);
  VSS at (0.5, 8.8). Kept 125,213 internal labels; dropped 4 that would fall outside.
- No fill; nothing outside the boundary.

## Pins (macro coords)

| pin | layer | side | coord | width | LEF rect |
|---|---|---|---|---|---|
| i_clk | Metal2 | bottom | x 2684.2 | 0.28 | 2684.06 0 2684.34 0.52 |
| i_rst_n | Metal2 | top | x 2092.28 | 0.28 | 2092.14 4237.48 2092.42 4238 |
| i_uart_rxd | Metal1 | right | y 2115.8 | 0.23 | 3047.48 2115.685 3048 2115.915 |
| i_ext_irq | Metal3 | left | y 3558.92 | 0.28 | 0 3558.78 0.52 3559.06 |
| o_uart_txd | Metal4 | bottom | x 2188.04 | 0.28 | 2187.9 0 2188.18 0.52 |
| o_gpio[0] | Metal2 | bottom | x 1889.56 | 0.28 | 1889.42 0 1889.7 0.52 |
| o_gpio[1] | Metal2 | bottom | x 2707.72 | 0.28 | 2707.58 0 2707.86 0.52 |
| o_gpio[2] | Metal4 | top | x 2661.8 | 0.28 | 2661.66 4237.48 2661.94 4238 |
| o_gpio[3] | Metal1 | right | y 1787.64 | 0.23 | 3047.48 1787.525 3048 1787.755 |
| VDD | Metal5 | left/right | 540 strap centers | 3.2 | 0 0.5 / 3047.5 3048, y ±1.6 |
| VSS | Metal5 | left/right | 540 strap centers (bottom strap skipped) | 3.2 | 0 0.5 / 3047.5 3048, y ±1.6 |
| VSS | Metal4 | bottom | 101 stripes (x 29.28 … 3029.28) | 1.6 | x ±0.8, 0 … 0.5 |

Full list: `macro_pins.json`.

## Output files (macro)

| file | SHA-256 |
|---|---|
| `grx930_test_chip_macro.gds` (154,563,158 B) | `ecc40a13…aa8226f33` |
| `grx930_test_chip_macro.lef` | `1c1e9f55…5e74f16f0` |
| `grx930_test_chip_macro.def` | `d6d0a260…27d38936f4` |
| `grx930_test_chip_macro.cdl` | `2a68aae8…97c281622c` |
| `grx930_test_chip_macro.vh` | `bd0d8534…f1d76433be9` |
| `grx930_test_chip_macro.lib` | `87feba53…4854873078b9` |

CDL: the G0 CDL with the top `.SUBCKT` line replaced and 5 output nets renamed to the pin
names (the top line + 12 net lines changed). The G0 CDL's top ports `o_uart_txd` / `o_gpio` are
dangling (they
appear only on the top `.SUBCKT` line), so a no-port LVS on the G0 CDL would float the real
output nets. The netlist is otherwise unchanged.

## Gate B1 checks

### Geometry: PASS

`py -3 check_macro.py` → `B1_GEOMETRY_PASS` (`check.log`):

- top bbox exactly (0,0)–(3048,4238) µm;
- no top-level shape or label outside the boundary; no instance shape outside;
- all 11 pin labels present;
- XOR vs the G0 GDS clipped at CORE_AREA: M1, M2, M3, M4 = 0.000 µm²; M5 = 7,802.88 µm²
  (1 shape) = the removed bottom VSS M5 strap (the intentional boundary cut); no routing
  shape differs;
- LEF: 11 pins, 2,270 rects, all inside the boundary, no overlap between different nets;
- DEF stub: DIEAREA 0…6096000 × 0…8476000 dbu, 11 pins, port boxes inside.

### LVS (KLayout): G2 command no verdict; attempt 4 diagnostic compare: mismatch

Command (the G2 command of `PRODUCTION_SIGNOFF_PLAN.md`, macro GDS + macro CDL):

```
docker run --rm -v C:/Users/kubew/grx930:/work -w /work --entrypoint klayout grx930/klayout-lvs-pmap:local -b -r /work/c930/asic_gf180mcu/libs.tech/klayout/tech/lvs/gf180mcu.lvs -rd combine=false -rd check_ports=false -rd top_lvl_pins=true -rd run_mode=tiling -rd verbose=false -rd metal_level=5LM -rd input=/work/build/production/path_b/macro/grx930_test_chip_macro.gds -rd schematic=/work/build/production/path_b/macro/grx930_test_chip_macro.cdl -rd topcell=grx930_test_chip -rd report=/work/build/production/path_b/macro/lvs/report.lvsdb -rd target_netlist=/work/build/production/path_b/macro/lvs/extracted.cir
```

First attempt (log `lvs/lvs_try1.log`): 01:23–01:59, read the layout (16,011,134 polygons),
started the runset at 01:24:52, died at the PMOS extraction when the Docker VM restarted at
01:59:09 (the same memory event as the DRC).

Second attempt (log `lvs/lvs.log`): 02:16:55–05:29:04, read the layout and ran all device
groups, then hung 10 h at `Starting EFUSE EXTRACTION`: the process used 99% CPU, memory held at
4.79 of 5.787 GiB, and the log did not change. The container was stopped at 10:50. The EFUSE
step is the last device group, so the hang cost 10 h.

Third attempt (log `lvs/lvs_noefuse.log`, script `lvs/run_lvs_noefuse.sh`): copies the deck to
`gf180mcu_noefuse.lvs` and comments out the EFUSE derivations, extraction and connections
includes. Started 15:22:34; 16,011,134 polygons read; derivations done 15:28; MOSFETs 15:51;
resistors, capacitors, SAB, BJTs, diodes and substrate devices done 18:54; connectivity started
18:53:56. The script skips only `rule_decks/efuse_extraction.lvs` and leaves the shared
`rule_decks/` tree untouched; the skip was safe because the macro has 0 efuse devices (next
section).

Attempt 3 did not reach the compare. The log was frozen at 18:53:56, but the process was not:
99 % of one core, 1 thread, state R, VmData 15.8 GB, VmRSS 4.4-5.0 GB and VmSwap 10.5 GB on the
6.2 GB VM, with 0.3 MB/s of page-in. The phase is inferred, not sampled: the banner never reached the file because Ruby
block-buffers stdout (the deck writes to `$stdout`). The project's own
measurement (`c930/doc/lvs_plan.md`) has the stack at that point in
`NetlistCompareCore::derive_node_identities`, the unbounded ambiguity search: the unbounded
tiling control on the die was stopped after 4 h 44 min with no verdict, and the deep control
returned after 2 h 36 min 37 s. At 00:50:13 UTC the Docker VM lost the container
(`error waiting for container: unexpected EOF`) and `--rm` removed it with no report and no
`extracted.cir`. `docker info` afterwards reports 6,213,984,256 B of VM memory.

Attempt 4 is a **diagnostic** compare (log `lvs/deep_pruned/klayout.log`, tool
`c930/asic_gf180mcu/tools/klayout_lvs.sh`). It uses the project's pruned deck copy (`c930/asic_gf180mcu/build/lvs_chip/deck_pruned/`, generated
by `lvs_chip_prune_deck.sh`) in `deep` mode, with `threads=2`, `combine=true`,
`write_netlist=false` (no 176 GB dump) and no port check:

```
LVS_IMAGE=grx930/klayout-lvs-pmap:local bash c930/asic_gf180mcu/tools/klayout_lvs.sh \
  --layout build/production/path_b/macro/grx930_test_chip_macro.gds \
  --netlist build/production/path_b/macro/grx930_test_chip_macro.cdl \
  --topcell grx930_test_chip --out build/production/path_b/macro/lvs/deep_pruned \
  --deck c930/asic_gf180mcu/build/lvs_chip/deck_pruned/gf180mcu.lvs \
  --switch threads=2 --switch write_netlist=false --no-extracted-netlist --no-port-check
```

Why this configuration: (a) `deep` is the mode with a recorded returning compare on this die
(2 h 36 min); the tiling controls do not return; (b) the pruned deck skips a device class only
when its body region is empty, and it logs the skip; (c) `combine=true` is the tool's default and
the PDK's config for multi-finger cells; the census on the anchored die showed it removes
nothing there (691,010 devices before and after); (d) the tool has a self-test that proves its
verdict discriminates, and the pruned deck matched the `nfet_05v0` fixture in this image
(`lvs/selftest_pruned/verdict.json`: MATCH).

The skipped classes have no geometry in the macro. `py -3 check_device_classes.py`:

```
res_mk 110/5: absent
cap_mk 117/5: absent
mos_cap_mk 166/5: absent
diode_mk 115/5: absent
drc_bjt 127/5: absent
efuse_mk 80/5: absent
```

So the guard can skip only classes with 0 bodies. The compare's efuse mismatch count must be 0
(next section).

Attempt 4 (diagnostic) result: **Netlists don't match**. Run 00:55:08–01:17:13 UTC, total 1,382 s; the
comparison section ran 01:03:50–01:17:13 (13 min 23 s). Memory peaked at 3.5 GB of the 5.787 GiB
container limit, no swap. Evidence: `lvs/deep_pruned/report.lvsdb` (386 MB), `klayout.log`,
`xref.txt` (`lvsdb_xref.rb`), `netclasses.txt` (`lvsdb_netclasses.rb`).

Cross-reference, 39 circuits:

| item | result |
|---|---|
| 38 library-cell circuits | all `Match`; 410 cell-definition devices paired, 0 both-sided device mismatches |
| top circuit `grx930_test_chip` | `NoMatch`: 125,216 named nets pair 1:1; 20,036 layout-only nets |
| layout top nets | 153,456, of which 28,240 unnamed; schematic top 125,216, all named |
| subcircuits | 209,076 layout vs 209,075 schematic; 322,991 unpaired; the placed instances do not pair because the top is `NoMatch` |
| top pins | 125,215 layout (every labelled net, `top_lvl_pins=true`) vs 11 schematic; the 11 port names are a subset; the netlist port check was not run |
| both-sided net mismatches in the top | 2 |
| efuse devices | 0; the class was skipped with an empty body, no efuse entry in the report |

The 28,240 unnamed layout nets are consistent with the core's supply/well fragmentation: the
die measured 14,175 `VDD` + 14,160 `VSS` fragments (28,335) on the anchored layout before the tap
pass (`c930/doc/lvs_plan.md`). The cut itself adds no net: it trims the 101 bottom ends of the M4
VSS grid stripes and the 11 labelled pin ends. The 102 M4 shapes at y=0 are the 101 VSS grid
stripes (1.6 x 4,236.96 um) and the `o_uart_txd` signal wire (0.28 x 594.98 um). Each stripe is
the bottom end of a full-height VSS grid stripe. The stripes keep their M5 contacts: 436,320 of
the 876,960 via4 cuts (layer 41/0) touch the bottom shapes, about 4,320 per stripe; the cut
removed one row of 101 via4 instances. So the cut did not isolate the stripes. The M4 layer
merges into 29,933 polygons. The probe (attempt 5) finds no M4 shape on any unnamed net, so none
is one of the stripes. The 28,335 die count is on the pre-tap layout. Check: `classify_vss3.py`. The 38 cell netlists (cell definitions) and the
125,216 named routing nets match; the 9 signal pin nets and VDD/VSS pair by name. The unpaired
part is the top-level unnamed network and the 209,076 placed instances that sit on it. This is
not the known G2 residual of 772: no waiver covers the 28,240 nets.

Attempt 5 (diagnostic): a probe deck (`deck_pruned/gf180mcu_probe.lvs`, the pruned deck plus a
probe after `align`) reads the live layout-to-netlist database (`l2n_data.shapes_of_net`) and
writes one line per unnamed top-level net and layer: index, layer, bbox (dbu). The full run with
the first probe version (`lvs/deep_probe`, same compare) returned `Netlists don't match`; that
probe found no unnamed nets in the netlist it read. The probe was moved before the
compare and given the deck's connected layers. A second full run (`lvs/deep_probe2`) was stopped
mid-compare. The net-only pass (`lvs/probe_run`, `net_only=true`, the later deck) wrote
`lvs/probe_shapes.txt` (36,823 rows) and the table below; `parse_probe.py` builds it. The table
state is after `align`, before the compare; the compare verdict is from the full run above.

| layer | unnamed nets | shapes | x range (um) | y range (um) | at y=0 | stripe-shaped | at a cut end |
|---|---|---|---|---|---|---|---|
| M1 | 18,958 | 18,958 | 18.320..3046.800 | 2.890..4232.630 | 0 | 0 | 0 |
| nwell | 16,697 | 16,697 | 17.890..3047.230 | 2.720..4232.800 | 0 | 0 | 0 |
| lvpwell | 1,168 | 1,168 | 143.330..3031.550 | 329.810..3664.000 | 0 | 0 | 0 |
| M2-M5, dnwell, poly2, via4 | 0 | 0 | - | - | 0 | 0 | 0 |
| distinct (all probed layers) | 21,299 | 36,823 | 17.890..3047.230 | 2.720..4232.800 | 0 | 0 | 0 |

The per-layer counts overlap: a net can carry shapes on more than one layer, so 18,958 + 16,697 +
1,168 = 36,823 rows are 21,299 distinct nets. 28,240 unnamed nets exist; 6,941 carry none of the
probed layers. Those sit on the other connected layers (taps, implants, contact, vias) outside the
probe list; they have no metal shape, so none can be one of the 101 M4 VSS stripes (M4) or a
signal cut end (the pin metal). No unnamed net has an M2, M3, M4 or M5 shape.

An independent GDS check (all layers, recursive, exact edges) finds boundary shapes only on M1
(2), M2 (4), M3 (1), M4 (103) and M5 (1,080); no comp, poly, tap, well or via shape touches the
boundary. The unnamed M1/well shapes stay inside; the nets without metal shapes cannot be a
boundary shape. So no unnamed net is at the boundary, the stripes or the cut ends. The 11 cut
ends are labelled nets that pair 1:1. The cut adds no unnamed net, so the cause is not corrected.

Attempt 6 (diagnostic): tied core (tap + fill + PDN stitch). The frozen G0 core is the unfilled
die. The project's tap/fill/PDN-stitch pass (`pdn_stitch.py`, `fill_def.py`) produced
`build/lvs_chip/rebased_tap_stream_out_filled_stitched_fix16.gds`. `build_tied_macro.py` rebuilds
the macro from that die with the same CORE_AREA crop, the same 11 pins and the same cut (clip,
bottom M5 strap removed): `grx930_test_chip_macro_tied.gds`, bbox 0 0 3048 4238, 0 shapes
outside, LEF 11 pins. The deep+pruned compare ran on it:

| item | G0 macro (attempt 4) | tied macro (attempt 6) |
|---|---|---|
| layout top nets | 153,456 | **132,157** |
| unnamed top nets | 28,240 | **6,950** |
| named top nets | 125,216 | **125,207** |
| paired nets (xref) | 125,216 | **125,209** (a-only 7, b-only 7) |
| both-sided net mismatches | 2 | **4** (18 total: 7 layout-only, 7 schematic-only) |
| placed subcircuits (layout/schematic) | 209,076 / 209,075 | **297,890 / 209,075** |
| compare sub_Mismatch | 322,991 | **395,704** |
| compare verdict | mismatch | **mismatch** |

Run 42 min (2,541 s), 3.5 GiB peak, no swap; evidence `lvs/deep_tied/` (404 MB lvsdb,
`netclasses.txt`, `xref.txt`, `klayout.log`), `macro_pins_tied.json`.

The tie cut the unnamed nets from 28,240 to 6,950 (4.1x). The compare still fails: the tied
layout has 297,890 placed subcircuits against the CDL's 209,075; attempt 7 closes that gap. The
6,950 unnamed nets were not classified in this run; the attempt-5 probe was the G0 macro. The
tied die is the Nov 9 stitched die, not the frozen G0 (Nov 21); the 9 fewer named nets are
unmeasured. The macro's geometry, pins and cut are unchanged.

Attempt 7 (fill CDL): the deck keeps `filltie` as a circuit (2 nets, 0 devices) and treats the
plain `fill_*` and `VIA_*` cells as geometry (the xref circuit list has 38 cells, `filltie`
only), so the matching CDL is the standard cells plus every placed `filltie`. `build_tied_cdl.py` rewrites the CDL
with 172,680 `filltie` instances (the G0 CDL had 83,865; the tie pass added 88,815).
`grx930_test_chip_macro_tied_fill.cdl` has 297,890 X lines. Deep+pruned rerun (36 min,
3.6 GiB peak):

| item | tied macro, G0 CDL (attempt 6) | tied macro, fill CDL (attempt 7) |
|---|---|---|
| layout top nets | 132,157 | 132,157 |
| unnamed top nets | 6,950 | 6,950 |
| named top nets | 125,207 | 125,207 |
| schematic top nets | 125,216 | 125,216 |
| paired nets (xref) | 125,209 | 125,209 (a-only 7, b-only 7) |
| both-sided net mismatches | 4 | 4 (18 total) |
| placed subcircuits (layout/schematic) | 297,890 / 209,075 | **297,890 / 297,890** |
| compare sub_Mismatch | 395,704 | 484,519 |
| verdict | mismatch | mismatch |

The subcircuit counts now match (297,890 each); the pairing does not: the top is NoMatch, so
the compare's sub_Mismatch grows 395,704 -> 484,519 (all subcircuits under the failing top are
unpaired). The nets do not change: the `filltie` cells connect VDD/VSS and add no net. The top
is still NoMatch: 4 both-sided net mismatches (18 total) and 6,941 surplus nets (6,950 unnamed,
9 named fewer). The `fill_*` and `VIA_*` cells are not subcircuits in the layout netlist (the
deck treats them as geometry), so a CDL with them would add schematic-only subcircuits; the
matching CDL is the one built here. Evidence `lvs/deep_tied2/` (412 MB lvsdb,
`netclasses.txt`, `xref.txt`, `klayout.log`), `build_tied_cdl.py`.

Attempt 8 (tied probe): the attempt-5 probe deck (`gf180mcu_probe.lvs`, `net_only=true`, now
with a `probe_out` switch so the G0 file stays) ran on the tied macro with the fill CDL
(`probe_tied/`, 23 min, 3.3 GiB). It writes one row per unnamed top-level net and probed layer
(`probe_shapes_tied.txt`); `parse_probe.py` builds the table:

| layer | unnamed nets | shapes | x range (um) | y range (um) | at y=0 | stripe-shaped | at a cut end |
|---|---|---|---|---|---|---|---|
| M1 | 9 | 9 | 253.520..2432.430 | 1028.555..2136.370 | 0 | 0 | 0 |
| M2 | 8 | 8 | 1259.980..2433.460 | 1029.210..2136.150 | 0 | 0 | 0 |
| M3 | 5 | 5 | 1259.930..1555.990 | 1032.620..1069.860 | 0 | 0 | 0 |
| M4 | 1 | 1 | 1285.180..1285.460 | 1035.930..1065.990 | 0 | 0 | 0 |
| nwell | 1 | 1 | 253.090..256.190 | 1900.000..1902.590 | 0 | 0 | 0 |
| poly2 | 6 | 6 | 1260.265..1556.180 | 1028.120..1086.680 | 0 | 0 | 0 |

9 distinct unnamed nets with shapes (30 rows), all inside; 6,941 unnamed nets carry no shape on
any probed layer (M1-M5, nwell, lvpwell, dnwell, poly2, via4). The G0 macro had 21,299 shaped
unnamed nets; the shaped count falls to 9, but the tied die is also a different vintage, so this
is the tie plus the die difference. The 9: 7 islands in one block (x 1,260..1,556, y
1,028..1,086 um; M1-M4, poly2) and 2 isolated (x 253, y 1,900: M1+nwell; x 2,428, y 2,134:
M1+M2). No unnamed net touches the boundary, y=0 or a signal cut end (0/0/0), so the cut causes
none of these.

The 6,941: `probe_net_pins.rb` reads both lvsdb netlists. In the tied macro they have 0 device
pins and 0 subcircuit pins (histogram {0:6,941}); in the G0 macro the 6,941 no-shape nets also
have 0 and 0. Both are empty net objects: no shape, no pin, no device. They are not physical
supply/well nets and cannot be cut shapes. The compare's +6,941 is a count: 132,157 layout nets
- 125,216 schematic nets; the 9 shaped nets are unmatched too, and 9 named layout nets are
absent, so the 6,941 empty nets are not that set. The 9 shaped nets carry 1-4 subcircuit pins
each (6 with 1, 2 with 2, 1 with 4; 0 device pins). Evidence: `lvs/deep_tied2/net_pins.txt`,
`lvs/deep_pruned/net_pins.txt`.

Conclusion: the cut causes none. The tie is incomplete in 9 islands inside the macro (7 in one
block, 2 isolated). The 6,941 empty nets are not a tie gap or a cut artifact; they are
content-free netlist objects. Whether a `purge_nets` run removes them from the compare is
untested. The macro geometry, pins and cut are unchanged.

Attempt 9 (island cells and the strap attempt): the 9 island nets' subcircuit pins, from
`probe_island_cells.rb`:

| net | pins | instances |
|---|---|---|
| 238 | I0 | $71315 |
| 242 | A2 | $72874 |
| 245 | A1 x2 | $75213, $77145 |
| 246 | I1 x2, I0 x2 | $62269, $65739, $68395, $69850 |
| 249 | I0 | $66014 |
| 254 | S x2 | $76814, $77312 |
| 255 | Z | $60367 |
| 1052 | VDD | $97647 |
| 1407 | ZN | $97973 |

Eight are signal pins (I0, A1, A2, I1, S, Z, ZN); one is a VDD pin (net 1052). A strap
attempt added one M1 box (x 253.520..255.760, y 1902.400..1902.950 um) from the pad to the M1
wire above it (y 1902.885..1903.115) in a copy of the GDS; the copy is discarded. Deep+pruned
rerun (`lvs/deep_tied3`, 38 min, 3.8 GiB): mismatch.

| item | tied (attempt 7) | strap attempt (attempt 9) |
|---|---|---|
| layout top nets | 132,157 | 132,156 |
| unnamed top nets | 6,950 | 6,949 |
| named top nets | 125,207 | 125,207 |
| paired nets | 125,209 | 125,209 (a-only 6, b-only 7) |
| net mismatches | 18 | 18 |
| subcircuits (layout/schematic) | 297,890 / 297,890 | 297,890 / 297,890 |
| compare sub_Mismatch | 484,519 | 484,518 |
| surplus | +6,941 | +6,940 |
| verdict | mismatch | mismatch |

`probe_merged_vdd.rb` reads the strap run's merged net: `_091912_[3]`, a named signal net with
977 subcircuit pins (A1 241, B 534, C 193, ...) and the pad's VDD pin. The M1 wire at y
1902.885 is that signal, not the VDD rail: the strap is a VDD-to-signal short. The pad has no
via to the supply stripe; the correct connection needs the VDD stripe (the M2/M4 stack) and a
via1. The other eight island nets are signal pins (I0, A1, A2, I1, S, Z, ZN), not supplies.
The schematic's unpaired nets include VDD, VSS and five signals (`_056278_`, `_056711_`,
`_056754_`, `_069801_`, `_070786_`). The compare still fails.

Attempt 10 (via1 onto the VDD M2 neck): the M1 strap of attempt 9 is discarded. The shop
probe `probe_via_window.py` shows the M2 under the pad is only a 0.28 um neck at x
253.100..253.380, y up to 1904.820 (the VSS stripe's top), so a via there would short VDD to
VSS. The VDD collector is the M2 neck at x 256.460..256.740 (the wide part of that stripe is
above and below the pad row). `fix_vdd_via.py` extends the pad's M1 strip from x 255.760 to
256.460 (y 1900.170..1902.460 um) and adds one via1 cut (0.26 x 0.26 um) at 256.300..256.560,
1901.000..1901.260 um, overlapping the M1 extension (to 256.460) and the neck (from 256.460).
A first via1 at 254.300..254.560, 1901.000..1901.260 (GDS `grx930_test_chip_macro_tied_via.gds`,
now discarded) did not merge: the pad net stayed alone in `lvs/via_crop` and the compare had
132,157 nets. The moved via1 gives `grx930_test_chip_macro_tied_via2.gds` (138,069,688 bytes,
sha256 b6001f5c...). Crop `lvs/via_crop` (window x 252.5..257.5, y 1898.5..1905.5): net 1 = M1
253.520..256.460 + M2 256.460..256.740 + nwell, so the pad joins the named VDD net.

Deep+pruned compare on the via2 GDS (`lvs/deep_tied5`, 36 min):

| item | tied (attempt 7) | via2 attempt |
|---|---|---|
| layout top nets | 132,157 | 132,156 |
| unnamed top nets | 6,950 | 6,949 |
| paired nets | 125,209 | 125,209 (a-only 6, b-only 7) |
| net mismatches | 18 | 18 |
| compare sub_Mismatch | 484,519 | 484,520 |
| surplus | +6,941 | +6,940 |
| verdict | mismatch | mismatch |

Attempt 11 (the real VDD stack; pre-fix shapes: M1 still ends at 256.460 here, attempt 12 extends
it to 256.740 and moves the via1 into the neck): a larger crop (window x 252.5..260.5, y 1893..1910)
on the via2 GDS shows the pad's net as M1 253.520..256.460 + M2 256.460..257.860 + nwell only; the
M4/M5 stack in that window is a different net (M4 253.480..255.080 + M5 + via4). The M2 neck at
the pad row is x 256.460..256.740 only, and `probe_vdd_segment.py` shows that segment
(x 256.460..257.860, y 1867.860..1936.740) has **no via2** to M3: it is an isolated VDD island,
so the via1 alone cannot reach M4. `probe_m3_strap.py` maps the M3 straps: the strap at
y 1900.160..1901.760 is VSS (its via3 cuts land on the wide M4 stripes centred at 1529.28 and
2849.28 um, which are on the VSS grid x = 29.28 + 30k), and the strap at y 1910.160..1911.760 is
VDD (its via3 cuts land on the VDD grid x = 14.28 + 30k, e.g. the 1.6 um M4 stripe at
253.480..255.080 that holds the pad's M4 VDD and its via4 cuts to the M5 VDD rails).
`fix_vdd_via.py` therefore adds one via2 cut (0.26 x 0.26 um) at 256.470..256.730,
1910.870..1911.130 um, inside the M2 neck and inside the M3 VDD strap; the via1 stays at
256.300..256.560. GDS `grx930_test_chip_macro_tied_via3.gds` (138,069,752 bytes, sha256
3da0c425...).

The stacked crop `lvs/via_crop/via_crop_stack.gds` (x 252.5..260.5, y 1893..1912, labels
dropped so the net is unnamed) gives one net:

```
1  M1    253.520..256.460  1900.170..1902.460
1  M2    256.460..257.860  1893.000..1912.000
1  M3    252.500..260.500  1910.160..1911.760
1  M4    253.480..255.080  1893.000..1912.000
1  M5    252.500..260.500  1893.000..1911.600
1  nwell 253.090..256.190  1900.000..1902.590
1  via4  253.840..254.720  1893.260..1911.060
```

With the VDD/VSS labels kept, the M4/M5 net leaves the unnamed list (46 nets, 6 named, one
net fewer than without the via2): the net that now holds the pad's M1, the M2 neck, the M3 strap,
the M4 stripe and the M5 rails is named VDD by the pad's own labels. The pad's net reaches the
real VDD stack; the stack is at the M3 VDD strap y 1910.160, just above the window y
1893..1910, which is why the smaller crop cannot show it.

Attempt 12 (DRC check of the two vias): the GF180 via rules (`drc/rule_decks/via.rb`) are V1.1/
V2.1 size 0.26 um, V1.3a via1 under metal1, V1.4a metal2 overlap of via1 >= 0.01, V2.3b metal2
overlap of via2 >= 0.01, V2.4a metal3 overlap of via2 >= 0.01, plus the end-of-line rules
V1.3c/3d, V1.4b/4c and V2.3c/3d. `probe_via_drc.py` measured the first shapes:

- via1 0.26 x 0.26 at 256.300..256.560, 1901.000..1901.260: **0.026 um^2 outside M1** and
  **0.042 um^2 outside M2** (the via straddled the M1 end at 256.460 and the M2 neck start at
  256.460). V1.3a and V1.4a fail.
- via2 0.26 x 0.26 at 256.470..256.730, 1910.870..1911.130: fully inside M2 and M3. Growing it by
  0.010 um keeps it inside both layers; growing by 0.011 um spills 0.0006 um^2 outside M2, so the
  M2 overlap is exactly 0.010 um on the 0.28 um neck. V2.3b passes at the minimum; M3 overlap is
  0.63/0.71 um.

Fix: the M1 strip now reaches x 256.740 and the via1 moved to 256.470..256.730, 1901.000..1901.260
(the same 0.28 um neck column as the via2). Re-measured (`probe_via_drc.py`):

| via | outside lower metal | outside upper metal | grow 0.010 um | grow 0.011 um |
|---|---|---|---|---|
| via1 (M1/M2) | 0.000 um^2 | 0.000 um^2 | inside both | 0.0003 / 0.0006 um^2 outside |
| via2 (M2/M3) | 0.000 um^2 | 0.000 um^2 | inside both | 0.0006 um^2 outside M2 |

Both vias are enclosed by 0.010 um on the tight side, the GF180 minimum, and the M1 spacing to the
nearest rail (y 1902.885..1903.115) is 0.425 um (> 0.23). The end-of-line rules do not fire: M1 and
M3 are wider than 0.34 um, and the 0.28 um M2 neck's short end edges are more than 25 um from both
vias. The correction keeps the merge: the stack crop net 1 is M1 253.520..256.740 + M2 +
M3 1910.160..1911.760 + M4 253.480..255.080 + M5 + via4 + nwell. The labeled crop rebuilt on the
fixed GDS shows 46 nets, 6 named, and the M4 253.480 line is gone from the unnamed list (fresh
evidence on the final shapes). GDS `grx930_test_chip_macro_tied_via3.gds`, sha256 7a1137b9...

Real deck run on the final GDS (tiling, metal+via decks; report `drc/beol_via3.lyrdb`, log
`drc/beol_via3.log`): **4,281 findings in 1,861 s**, rules M1.2a 4,183, M2.2a 52, M2.3 15, M4.2a
23, V3.1 6, V3.3b 2. **No V1.*, V2.* or V4.* item.** A parse of the report finds **0 items in the
pad window x 256.0..257.0, y 1899.5..1912.0** — the new via1 and via2 and the M1 extension add no
finding. (The deck cannot run on the small crop: it stops at V1.1 with the KLayout deep-store error
in both deep and flat mode; tiling was not tried on the crop. The full-macro tiling run above is
the authoritative result. The pre-fix GDS was not run through the deck, so the before/after change
rests on the rule-level measurement: the old via1 has 0.026 um^2 outside M1 and 0.042 um^2 outside
M2, exactly the V1.3a and V1.4a conditions.)
The deep+pruned compare on the fixed GDS was started again (`lvs/deep_tied9`) and stopped 17 min
after the EFUSE line; attempt 13 shows it was not hung, only buffered (see below).

Attempt 13 (why the compare looked hung; deep+pruned compare on the final GDS): the deck's Ruby
`Logger.new($stdout)` writes to stdout without `sync`; with stdout on a file the lines are
block-buffered (measured in the image: a line written before `sleep 5` appears only at exit). The
last line on file was the EFUSE skip, but the deck had already gone on. A copy of the pruned deck
with `$stdout.sync = true`, `$stderr.sync = true` and timing lines (10 added lines, only logging;
`python build/production/path_b/macro/make_deck_sync.py` writes the deck to
`lvs/deck_sync/gf180mcu.lvs` beside a copy of `rule_decks`) shows the real steps on the final GDS:

| step | time |
|---|---|
| substrate connections | 5 s (01:50:07-01:50:12) |
| `align` (layout netlist build) | 1,811 s (01:50:13-02:20:24) |
| `compare` | 607 s (02:20:42-02:30:49) |
| report.lvsdb write | 02:31-02:43 (412,179,895 bytes) |
| LVS total run time | 4,884 s (81 min), verdict 02:31:03 |

So the wait was in `align`, the single-threaded netlist builder (99 % of one core), not at EFUSE;
the earlier attempts were stopped 12-17 min in, inside `align`. The extraction step was about 3x
slower than on deep_tied5: 38 min (01:12:12-01:50:04) against 13 min (19:45:55-19:58:35). The whole
run took 81 min against 36 min; align+compare took 40 min against 22.5 min.

The run was let finish with the synced deck: verdict **MISMATCH** (exit 1,
`lvs/deep_tied10/verdict.json`), report `report.lvsdb`, `xref.txt` (`lvsdb_xref.rb`), `netclasses.txt`
(`lvsdb_netclasses.rb`).

Deep+pruned compare on `grx930_test_chip_macro_tied_via3.gds` (`lvs/deep_tied10`):

| item | tied (attempt 7) | via2 (deep_tied5) | via3 (deep_tied10) |
|---|---|---|---|
| layout top nets | 132,157 | 132,156 | 132,155 |
| unnamed top nets | 6,950 | 6,949 | 6,949 |
| named top nets (pins) | 125,207 (125,207) | 125,207 (125,207) | 125,206 (125,206) |
| paired nets (xref) | 125,209 (a-only 7, b-only 7) | 125,209 (a-only 6, b-only 7) | 125,208 (a-only 6, b-only 8) |
| net_Match / net mismatches | 125,719 / 18 | 125,718 / 18 | 125,718 / 18 |
| compare sub_Mismatch | 484,519 | 484,520 | 484,521 |
| pin_Match | 125,559 | 125,559 | 125,558 |
| surplus | +6,941 | +6,940 | +6,939 |
| verdict | mismatch | mismatch | mismatch |

The tie changed the layout netlist by one net: 132,155 nets, 125,206 named nets and 125,206
top-level pins against 132,156, 125,207 and 125,207 on deep_tied5; the surplus is +6,939. Which two
nets merged is answered in attempt 14. The verdict is still MISMATCH: 18 net mismatches, and the
example list still names `VDD` and `VSS` as schematic nets with no layout match (`layout=(nil)`);
4 both-sided non-Match nets against 5 on deep_tied5.

Attempt 14 (why VDD and VSS stay unpaired; what the tie changed for the top-level VDD pin): read
from the existing `lvs/deep_tied10/report.lvsdb` with `probe_vdd_pair.rb` (`vdd_pair_probe.txt` in
`deep_tied10/` and `deep_tied5/`); line numbers below are in `report.lvsdb`.

- The layout top circuit has no net named `VDD` or `VSS` (`probe_vdd_pair.txt`: layout 0, schematic
  2; the report text gives schematic nets 10 `VDD` and 11 `VSS`, each a top-level pin P(10)/P(11)).
  In the layout netlist the two supplies are one net, 132155 (line 4423025): it has 974,495
  instance pin connections and touches all 297,890 instances; all 172,680 `filltie` instances put
  both pins on it (`P(0 132155)` / `P(1 132155)`, e.g. line 9919213), and a `clkinv_1` instance
  puts its two supply pins on it too (line 8905675). The cell definitions keep `VDD` and `VSS`
  separate (e.g. `filltie` at line 5635: `N(1 I(VDD))`, `N(2 I(VSS))`).
- Net 132155 is named `VDD,VSS,_048013_,_056278_,_056711_,_056754_,_069801_,_070786_,_075473_,_076858_,_083692_`:
  KLayout joins all labels on one net with commas (two other layout nets are `_092203_,o_uart_txd`
  and `_090974_[27],o_gpio[3]`). The net holds 273,961 `VDD` and 273,961 `VSS` labels on metal1
  (34/10), one `VDD` and one `VSS` on metal3 (42/10), the two boundary labels `VDD` and `VSS` on
  metal5 (81/10), six metal2 names (36/10, incl. `_075473_`) and three metal3 names (`_056278_`,
  `_056711_`, `_056754_`). It has one top-level pin, P(132155) (line 8562891), with the comma name.
- The xref has `N(() 10 0)` (schematic VDD), `N(() 11 0)` (schematic VSS), `N(() 14450 0)`
  (schematic `_075473_`) and `N(132155 () 0)` (the layout net) at lines 12664648, 12664649,
  12664655 and 12664664. Because the layout has one supply net with both names, no layout net
  carries either name alone, so neither schematic net has a layout partner. `deep_tied2/xref.txt`
  lines 96-97 show the same unpaired VDD and VSS before the via.
- What the tie changed: `deep_tied5` (via1 only) had, next to the comma net 132156 (10 names, no
  `_075473_`; 547,932 labels; 3,001,331 shapes; pin P(132156)), a separate layout net 19029 named
  `_075473_` (line 1427081; 2,553 shapes; 3 labels: two `VDD` on metal1 and `_075473_` on metal2;
  pin P(19029), line 8456407), paired with schematic 14450 `_075473_` (`N(19029 14450 0)`). In
  `deep_tied10` the via2 merged net 19029 into the comma net: 547,935 labels (+3: the two `VDD` and
  `_075473_`), 3,003,885 shapes (+2,554: 2,553 + the new via2 cut), the top-level pin is P(132155)
  and its name gained `_075473_`, the layout net `_075473_` and its pin are gone, and schematic
  `_075473_` is now `N(() 14450 0)` (no layout partner). Net and pin ids above the old 19029 move
  down by one (id 19029 now belongs to `_031429_`, old id 19030). That is the one net, one named
  net and one pin less in the table above. The VDD and VSS pairs stay unpaired; only `_075473_`
  changed from a both-sided Mismatch to schematic-only.

Attempt 15 (where the layout connects VDD to VSS): read from the final macro GDS
(`grx930_test_chip_macro_tied_via3.gds`, sha256 7a1137b9..., the input of `lvs/deep_tied10`) with
`probe_short/where_short.rb` and `probe_short/check_bridge.rb` (layer table: `probe_short/gds_layers.rb`);
outputs are beside the scripts.

- Metal stack only (M1-M5, via1-via4; the `general_connections.lvs` layer pairs; contacts, active,
  poly and wells are not in this probe): the set that starts at the VDD boundary label on M5
  (0.5, 4230.64 um) and the set that starts at the VSS boundary label on M5 (0.5, 8.8 um) meet
  on M4 (46/0) at probe step 1 (step 0: the M5 rail plus the via4 cuts it touches; step 1 adds
  M4), in one merged M4 polygon: bbox (1372800, 0; 1428500, 4236960) nm = (1372.8, 0)-(1428.5,
  4236.96) um.
- The joining shape is one horizontal M4 bar, `(1372800,1032500;1428500,1033200)` nm = (1372.8,
  1032.5)-(1428.5, 1033.2) um, 55.7 x 0.7 um, area 38.99 um^2. It is the only top-cell M4 shape
  wider than 20 um and lower than 2 um. It spans four top-cell 1.6 um M4 grid stripes that run
  nearly the full macro height (4238 um): VSS `(1378480,0;1380080,4236960)` and
  `(1408480,0;1410080,4236960)` (x centers 1379.28 and 1409.28 um = 29.28 + 30k), VDD
  `(1393480,2480;1395080,4233040)` and `(1423480,2480;1425080,4233040)` (x centers 1394.28 and
  1424.28 um = 14.28 + 30k). The merged polygon also holds the bar's end stubs
  `(1372800,1032500;1373500,1039800)` and `(1427800,1032500;1428500,1033600)` and other M4
  shapes they touch.
- M4-only virtual cut of the bar on the full macro (`check_bridge.rb`): subtract the bar shape
  from the merged flattened M4 (29,924 polygons before, 29,945 after; the cut also splits other
  M4 shapes that cross the bar box). Before the cut, probe points at y=2000 um on all four
  stripes lie in one polygon, `(1372800,0;1428500,4236960)`. After the cut they lie in four
  polygons, one per stripe: VSS `(1378480,1033200;1380080,4236960)`, VDD
  `(1393480,1033200;1395080,4233040)`, VSS `(1408480,1033200;1410080,4236960)`, VDD
  `(1423480,1033200;1425080,4233040)`. So the bar alone joins the four stripes on M4.
- The two top-own via3 (40/0) shapes `(1373000,1038400;1373240,1038640)` and
  `(1427980,1032700;1428240,1032950)` sit on the bar's stubs. Each overlaps M4 over its full
  area and overlaps any M3 (42/0) shape by 0 nm^2: they do not touch M3 in this GDS. They are not
  part of the bar's M4 path.
- In die coordinates the bar is `(1814800,1474500;1870500,1475200)` nm (macro + 442 um): the fix12
  rebuild `_076858_` A-to-G M4 segment (`build/lvs_chip/probe/fix12_rebuild.py`, EXTRA row). The
  earlier tile audit (`build/lvs_chip/fix16_label_island_census.md` sections 11.3-11.5) names the
  same shape as the only wide horizontal M4 connector in the tile and shows that removing it
  from the tile's M1-M4 graph (no M5, wells, taps or substrate) leaves no VDD/VSS meet.
- So, in the metal stack, the VDD grid and the VSS grid are joined on M4 by this bar. That is the
  measured VDD-to-VSS link behind layout net 132155 in `deep_tied10`. `_076858_` is a label on
  net 132155 (attempt 14); this probe does not measure how that label reaches the net. A virtual
  cut of the bar in the full-macro M1-M5 graph was tried and stopped without a result; the cut
  results above are the M4-only cut and the tile M1-M4 cut.

Attempt 17 (macro rebuild with the fix12 M4 bar deleted, no bottom bar): the fix12 bar shape was
deleted from the fix16 stitched die, nothing was added, the macro was rebuilt, and the metal-stack
probe was run again.

- Edit: `delete_m4_bar.py` deletes only the raw top-level M4 shape (die coordinates)
  `(1814800,1474500;1870500,1475200)` = macro `(1372800,1032500;1428500,1033200)` from a copy of
  `build/lvs_chip/rebased_tap_stream_out_filled_stitched_fix16.gds` (sha256 b253e515...); the two
  stubs and all four stripes stay, no shape is added. Output
  `no_bar/rebased_tap_stream_out_filled_stitched_no_bar.gds` (138,076,928 B, sha256 460eb17f...),
  report `no_bar/bar_delete_report.json`: raw top-level M4 shapes 42,536 -> 42,535, bar_removed
  `(1814800,1474500;1870500,1475200)`, stubs kept, `added=[]`.
- Rebuild: `build_tied_macro.py --gds <no_bar die> --out-dir no_bar` writes
  `no_bar/grx930_test_chip_macro_tied.gds` (138,069,496 B, sha256 e39fc7ab...);
  `fix_vdd_via.py --gds <no_bar tied> --out <no_bar via3>` writes
  `no_bar/grx930_test_chip_macro_tied_via3.gds` (138,069,688 B, sha256 1b60b088...). The script
  defaults and the original macro outputs are unchanged. Log `no_bar/build_tied.log`.
- `probe_short/check_no_bar.rb` (`lvs/probe_short/check_no_bar.txt`): new GDS top-own 46/0 shapes
  42,532; raw top-own shapes with the old full bar bbox `(1372800,1032500;1428500,1033200)` count
  0; the four stripes are full height: VSS `(1378480,0;1380080,4236960)` and
  `(1408480,0;1410080,4236960)`, VDD `(1393480,2480;1395080,4233040)` and
  `(1423480,2480;1425080,4233040)`; both stubs are full (`(1372800,1032500;1373500,1039800)`,
  `(1427800,1032500;1428500,1033600)`). Merged M4 29,935 polygons (original 29,924). The bottom
  bar box `(1372800,956500;1428500,957200)` holds only 4,872,000 nm^2 of M4: the four stripes
  4,480,000 plus two 0.28 um routes 392,000; no bar added. The old bar middle box still holds
  5,656,000 nm^2 (four stripes 4,480,000 plus six 0.28 um routes 1,176,000); the left/right leg
  boxes hold 70,000 nm^2 each. M4 XOR against the original macro is 32,354,000 nm^2 in bbox
  `(1373500,1032500;1427800,1033200)`, outside_middle_area = 0: only the bar area changed.
- Probe `where_short.rb` on the rebuilt GDS was started and stopped after 48 min with no result
  (container `ws_nobar_112764`, killed, `lvs/probe_short/where_short_no_bar.txt` has only
  `rc=137`; memory 4.3 GiB of 5.8 GiB, CPU ~100%, no output because stdout is block-buffered).
  The separated VDD/VSS networks make the full-set expansion far heavier than on the original
  macro (48.5 s).
- `probe_short/where_short_fast.rb` (`lvs/probe_short/where_short_fast_orig.txt`,
  `where_short_no_bar_fast.txt` and `where_short_no_bar_fast400.txt`): same SRC layers, EDGES,
  81/10 labels, m5 seeds and `interacting` rule as `where_short.rb`, but expands only the newly
  reached frontier polygons. Sanity on the original macro (`where_short_fast_orig.txt`) gives
  the same answer as `where_short.rb`: `MEET step=1 layer=m4 polygons=1`, `MEETPOLY m4
  bbox=(1372800,0;1428500,4236960)`, `RESULT MEET_LAYER m4 step=1 (100.1 s)`, rc=0. On the
  no-bar macro the default run (cap 80) finds no meet at any step 0..79 and
  ends `RESULT NO_METAL_MEET (706.0 s)` while A is still growing (step 79: A m1=1899 v1=1922
  m2=1860 v2=1931 m3=317 v3=194635 m4=110 v4=440640 m5=540; B m1=12 v1=16 m2=17 v2=18 m3=219
  v3=191805 m4=104 v4=436320 m5=540). A rerun with `-rd maxsteps=400` reaches `STOP step=128 no
  growth`: neither colour adds a polygon at step 128, so both walks are closed (step 128:
  A m1=1984 v1=2023 m2=1937 v2=2020 m3=347 v3=194638 m4=111 v4=440640 m5=540; B m1=12 v1=16
  m2=17 v2=18 m3=219 v3=191805 m4=104 v4=436320 m5=540), and ends `RESULT NO_METAL_MEET
  (711.0 s)`, rc=0. The two sets are disjoint on every layer (A+B via4 = 876,960 = all via4;
  m5 = 1080 = all m5), and the closed walk shows that no path joins VDD and VSS in the probed
  metal stack.
- `probe_short/where_short_l2n.rb` (`lvs/probe_short/where_short_l2n_no_bar.txt` and
  `where_short_l2n_orig.txt`): independent KLayout `LayoutToNetlist` connectivity extraction with
  the same SRC layer list (drawn layers 34/0, 36/0, 42/0, 46/0, 81/0 and vias 35/0, 38/0, 40/0,
  41/0; the datatype-4 entries in SRC are absent from the GDS) and connect pairs as
  `where_short.rb`; it extracts the metal-only netlist and compares the net cluster ids at the
  VDD and VSS label points. The l2n log shape counts for m1/m2/m3 are higher than the
  `where_short.rb` region counts (m1 3,401,448 vs 2,600,487); m4/m5/via counts match.
  Sanity on the original macro: VDD and VSS both net `grx930_test_chip:$1` (cluster_id 1),
  `RESULT SAME_NET (584.1 s)`, matching `where_short.rb`. On the no-bar macro: VDD net
  `grx930_test_chip:$1` (cluster_id 1), VSS net `grx930_test_chip:$19` (cluster_id 19),
  `RESULT DIFFERENT_NETS (456.1 s)`.
- Result: with the fix12 M4 bar shape deleted and no bottom bar added, VDD and VSS are separate
  nets in the probed metal stack (M1-M5, via1-via4). The closed frontier walk (no growth at step
  128) and the independent LayoutToNetlist extraction agree. The bar was the only VDD-VSS link
  in the probed metal stack, in agreement with the M4-only virtual cut and the tile M1-M4 graph.
  Scope: contacts, active, poly, wells and res/fusetop are not part of this probe; no LVS compare
  was run on this rebuild.

### EFUSE check (skip scope): 0 devices

`py -3 check_efuse.py`:

- CDL `grx930_test_chip_macro.cdl`: 0 efuse instances, 0 efuse subckts. Cell names: none.
- GDS `grx930_test_chip_macro.gds`: layer EFUSE_MK (80/5) **absent** (KLayout `find_layer`
  returns none, so the layer is not present at all, not present-but-empty).
- Frozen G0 `grx930_test_chip_final.gds`: layer 80/5 **absent** too.

The deck's derivations build `cathode/anode/efuse_link/efuse_con_layer` only by
`inside(efuse_mk)` / `.and(efuse_mk)` (`efuse_derivations.lvs`), and the extraction's inputs are
only those layers, so both are empty. The skipped extraction is therefore limited to 0 cells:
the compare's efuse mismatch count must be 0, and any mismatch in the compare is real.

### DRC (KLayout, metal+via tiling): done

The G3 command (`run_mode=deep`, `decks=all`) **failed in the deck** at 01:47:44 on its first
rule (V1.1): `ERROR: 'edges': Heap lost: the DeepShapeStore container no longer exists in
Region::edges` — a KLayout deep-store/GC error in the openlane2 2.3.10 image. No report was
written (`drc/all_decks.lyrdb` is the 453-byte stub; log `drc/all_decks.log`).

Rerun in the fix70 baseline's mode (metal+via decks, tiling):

```
docker run --rm -v C:/Users/kubew/grx930:/work -w /work --entrypoint klayout ghcr.io/efabless/openlane2:2.3.10 -b -r /work/c930/asic_gf180mcu/libs.tech/klayout/tech/drc/gf180mcu.drc -rd input=/work/build/production/path_b/macro/grx930_test_chip_macro.gds -rd report=/work/build/production/path_b/macro/drc/beol_tiling.lyrdb -rd topcell=grx930_test_chip -rd variant=gf180mcuD -rd metal_level=5LM -rd run_mode=tiling -rd threads=8 -rd decks=metal1,metal2,metal3,metal4,metal5,metaltop,V1.1,V1.2a,V1.2b,V1.3a,V1.3c,V1.3d,V1.4a,V1.4b,V1.4c,V2.1,V2.2a,V2.2b,V2.3b,V2.3c,V2.3d,V2.4a,V2.4b,V2.4c,V3.1,V3.2a,V3.2b,V3.3b,V3.3c,V3.3d,V3.4a,V3.4b,V3.4c,V4.1,V4.2a,V4.2b,V4.3b,V4.3c,V4.3d,V4.4a,V4.4b,V4.4c
```

The G0's only DRC evidence is the fix70 metal+via tiling run (4,318 findings,
`build/lvs_chip/DRC_DISPOSITION.md`); the all-decks density/pad-ring/seal-ring decks are not
applicable to the macro alone. Log `drc/beol_tiling.log`; result: **506 findings** (710.8 s), 2 rules:

| rule | count | meaning | location |
|---|---:|---|---|
| `M2.2a` | 44 | M2 min spacing 0.28 µm | 0 at the boundary; 2 near a tile line; 42 inside the core |
| `V2.3b` | 462 | M2 overlap of via2 ≥ 0.01 | 0 at the boundary; 24 near a tile line; 438 inside the core |

None of the 506 touches the boundary (x=0/3048, y=0/4238): **no new DRC at the cut pins**. 26
sit within 11 µm of a 500 µm tile line (the tiling mode's edge effect). Against the fix70
baseline (4,318: `M1.2a` 4,211, `M2.2a` 53, `V2.3b` 0, others): the macro has no fill, so the
fill's `M1.2a` findings are absent; the `V2.3b` 462 are the no-fill consequence (the fix70's M2
fill overlaps the via2 landings; the wrapper's fill, gate B4, removes them); the `M2.2a` 44 are
the core's pre-existing spacing items (53 − 9 fill items). Against the B1 criterion: no finding
touches the boundary, so there is no new DRC at the cut pins; the 462 `V2.3b` are a class the
fix70 baseline does not have (0) and are the no-fill consequence, closed by the wrapper's fill
(gate B4). DRC is **not clean** on the macro alone. Analysis: `analyze_drc.py`.

First tiling attempt (01:53–01:59, log `drc/beol_tiling_try1.log`): killed when the Docker VM
restarted at 01:59:09 — it ran together with the LVS (4.9 GB + 2.3 GB over the 5.787 GiB VM
cap). The retry runs the DRC alone with `threads=4`; the LVS follows it.

## Gate B1 verdict: NOT PASSED

| item | result | evidence |
|---|---|---|
| inputs unchanged | PASS | hashes match |
| macro geometry | PASS | `B1_GEOMETRY_PASS` |
| pins and boundary | PASS (geometry) | 11 labels and LEF pins; no shape outside; no DRC at the boundary; the netlist port check was not run |
| LVS | NOT MET | G2 command (tiling, `combine=false`): no verdict (attempt 3 died in the comparer). Diagnostic deep+pruned compare: `Netlists don't match`, 28,240 unnamed top-level nets |
| EFUSE | PASS (skip scope) | 0 devices; no efuse entry in the compare |
| DRC | no new cut-edge finding; not clean | 506 findings, 2 rules, none at the boundary; the 462 `V2.3b` are the no-fill class, closed by gate B4's fill |

The G2 command has no verdict: attempts 1 and 2 stopped (VM restart; EFUSE hang), attempt 3 ran
6 h in the comparer and died when the VM lost the container. The deep+pruned compare is
diagnostic (the plan treats the pruned deck as diagnostic, not signoff), but it returns a real,
unbounded verdict in 23 min.

The diagnostic verdict says the layout netlist does not match the CDL at the top level: 28,240
unnamed layout nets against the CDL's single `VDD`/`VSS`. The cell definitions and the named
routing all match (38 circuits, 410 devices, 125,216 nets). The count is consistent with the
core's known supply/well fragmentation (28,335 on the die before the tap pass). The cut adds no
net: the 101 bottom M4 VSS stripes are full-height grid stripes (1.6 x 4,236.96 um) that keep
436,320 via4 contacts to M5, and the 11 pin ends are labelled and pair. The probe dump (attempt 5) gives the layer table: the unnamed nets are M1, nwell and lvpwell
fragments inside the core; none is at the stripes or the cut ends.

The G2 residual rule is not met: the G0 has no compare baseline (its full-chip LVS never reached
a verdict) and no numbered, owner-signed waiver covers the unnamed nets. The 772 residual is not
this mismatch.

Next step: the cut is not the cause (confirmed by the attempt-5 table). Tie the core's supply grid and wells (tap/fill cells, PDN
stitching), then re-run the compare; the macro's geometry, pins and cut can stay unchanged. If a
net-by-net map is needed, dump the unnamed nets' shapes in a live run; the saved lvsdb keeps
none.

The 386 MB `report.lvsdb` is evidence for this gate; keep it with the run until B1 closes.
