# Path B — Gate B2 assembly plan and evidence checklist

Status: **DRAFT PLAN — B2 not started.** Date: 2026-12-16.

The B1 LVS compare on the no-bar macro is still running. `B1_RUN.md` still
records B1 as **NOT PASSED**. Use this plan when the B1 verdict is recorded and
accepted. Do not start the B2 run before that.

Sources: `build/production/precheck/PATH_B_PLAN.md` Step 2 and Gate B2;
`build/production/path_b/macro/B1_RUN.md`; `build/production/wrap/SHELL_GATES.md`.

## 1. Purpose and gate

Gate B2 builds the assembled wrapper geometry: the frozen core macro inside
the template pad ring, at the fixed CORE_AREA, with no core RTL. It ends before
routing (B3), fill (B4), full precheck (B5), and signoff.

B2 is a geometry gate. It does **not** run or replace `check_size.py`, because
that check requires the seal ring, which is added after routing. It does not
run the full precheck, routing, fill, or final signoff.

### B2 pass conditions

1. One top cell named `chip_top`.
2. The macro `grx930_test_chip` is placed inside the template `CORE_AREA`:
   `(442,442)` to `(3490,4680)` µm. Expected ODB instance: `i_chip_core.u_core`,
   orientation `N`, location `(442,442)`, bbox `(442,442)-(3490,4680)` µm. The
   flow log (`OpenROAD.CheckMacroInstances`) verifies the instance path; the GDS
   probe identifies the macro by cell name because GDS has no instance names.
3. No overlap between the macro and the pad ring. Pad openings 37/0 inside the
   macro bbox = 0; pad ring and CoB cells stay at their template positions.
4. Forbidden layers are empty: Via5 82/0, MetalTop 53/0, ESD 24/0, and
   FuseWindow_D/POLYFUSE 96/0 each have 0 shapes.
5. The `chip_top` bounding box is inside the die `(0,0)-(3932,5122)` µm, with
   dbu 0.001.
6. The PDN boundary decision is recorded and the geometry is clean: no
   unintended wrapper PDN core ring or strap shapes inside the macro area
   (the macro's own internal grid is not wrapper PDN). If the template core
   ring collides with the macro boundary, record one choice: ring in the
   margin, or ring disabled with the direct pad-ring connection planned for
   B3. Connectivity itself is a B3 check.

## 2. Entry gate and input freeze

### B2.0 — Entry gate

- [ ] Read `B1_RUN.md`. B1 is accepted for the exact macro GDS and CDL. The
      G2 residual rule applies: each residual is closed or covered by a
      numbered, owner-signed waiver; no new mismatch is open.
- [ ] If B1 is a mismatch with no signed disposition, stop. Do not start B2.

### Candidate inputs

These are the current B1 candidate and pristine template files. The input
freeze file is `build/production/precheck/path_b/INPUTS.sha256` (Path B Step 0
and Gate B0). If it does not exist yet, create it at B2 start from the Step 0
files plus the B2 files below; do not put a second input file in `assembly/`.
If B1 accepts another macro build, replace the macro row and say so in
`B2_RUN.md`.

| Input | Path | SHA-256 |
|---|---|---|
| Macro GDS candidate | `build/production/path_b/macro/no_bar/grx930_test_chip_macro_tied_via3.gds` | `1b60b088de5bd11e8b3058eb8be774b6f64053638341596436acf99f37bd1ae6` |
| Macro LEF | `build/production/path_b/macro/no_bar/grx930_test_chip_macro_tied.lef` | `1c1e9f557eb1f7b95fbe1d85f852c50a6500930a76199c1a8c46c2f5e74f16f0` |
| Macro `.vh` | `build/production/path_b/macro/no_bar/grx930_test_chip_macro_tied.vh` | `0517cf6df8944e818ba121211ba82484ebbd7391da27a7a13495cc116d439c62` |
| Macro `.lib` | `build/production/path_b/macro/no_bar/grx930_test_chip_macro_tied.lib` | `87feba53674813ae4c5e8c9c3be531ccc2801e0de756295ae8c85854873078b9` |
| Macro CDL (B1 compare) | `build/production/path_b/macro/grx930_test_chip_macro_tied_fill.cdl` | `dba83730c6218eb6534a50ac6b1dc3e334ac4d71596ab89c5e07d30fa2dfa463` |
| Pristine `chip_top.sv` | `c930/asic_gf180mcu/tools/gf180mcu-project-template/src/chip_top.sv` | `fe6019f5e105d83fbe2979796fa55e2620c11ef159c12982f5fdb01a863f43e5` |
| Pristine `slot_1x1.yaml` | `c930/asic_gf180mcu/tools/gf180mcu-project-template/librelane/slots/slot_1x1.yaml` | `cb47d6bb0e23d802c7b1fd54307880be466a3e6a09622222d47d73601a26b5a9` |
| Pristine `config.yaml` | `c930/asic_gf180mcu/tools/gf180mcu-project-template/librelane/config.yaml` | `53873a3e040dc30e939a4be9e8b6d06abbcedafa82cd5fcdcbcebbe5ddfc85ba` |
| Pristine `src/chip_core.sv` (reference; replaced) | `c930/asic_gf180mcu/tools/gf180mcu-project-template/src/chip_core.sv` | `6f66ed68f59171b848d5047d2ebfb78d3b60449f345e3b23ea986f7f50d61469` |
| Adapter source | `c930/asic_gf180mcu/wafer_space_integration/chip_core_grx930.sv` | `585661ccc48cf1852ac0d9829abced93bac1beb3f151dbe640ad0f55d8b91c0b` |
| Path B overrides source | `c930/asic_gf180mcu/wafer_space_integration/grx930_overrides.yaml` | `2e35833d4adc80560f81dce9a13f0f5b1f437e134e8a0c095b2f16c46a3910c9` |

Macro facts to check in the assembly:

- Top cell `grx930_test_chip`; boundary 3048 × 4238 µm; 11 pins: 9 signals plus
  VDD and VSS; no fill.
- Die CORE_AREA `[442,442,3490,4680]`; die area `[0,0,3932,5122]`.
- Signal pins: bottom `i_clk` (M2), `o_uart_txd` (M4), `o_gpio[0]` (M2),
  `o_gpio[1]` (M2); top `i_rst_n` (M2), `o_gpio[2]` (M4); right
  `i_uart_rxd` (M1), `o_gpio[3]` (M1); left `i_ext_irq` (M3). Full pin
  coordinates: `build/production/path_b/macro/no_bar/macro_pins_tied.json`
  (9 signal pins) and `build/production/path_b/macro/no_bar/grx930_test_chip_macro_tied.lef`
  (all 11 pins, including the VDD/VSS rects).
- Power pins: VDD and VSS on the left/right M5 edges; VSS also on the bottom
  M4 stripes. No top tap; no bottom VDD tap.

## 3. Assembly steps

### B2.1 — Stage a clean Path B workspace

- Copy the **pristine** template `c930/asic_gf180mcu/tools/gf180mcu-project-template`
  to a new Path B workspace under `build/production/path_b/assembly/`; do not
  copy `c930/asic_gf180mcu/ws/template` (it already contains the grx930 adapter
  and overrides). Do not edit the template, the frozen core, or the G0 files.
- Use a fresh flow run tag. Record the workspace path and tag in `B2_RUN.md`.
- Put the adapter from
  `c930/asic_gf180mcu/wafer_space_integration/chip_core_grx930.sv` in
  `src/chip_core.sv`. Keep the pristine `src/chip_top.sv` unchanged (hash
  `fe6019f5...`).
- Replace the `grx930_test_chip` RTL instance with the macro black box.
  Keep every pad-control tie-off (`oe`, `pd`, `ie`, `cs`, `sl`, `pu`) as it
  is. Connect macro `VDD`/`VSS` to the adapter power nets if the macro port
  list requires it (under `USE_POWER_PINS`).
- Write a Path B macro file (for example
  `librelane/macros/macros_grx930_path_b.yaml`):
  - copy the five `gf180mcu_ws_ip__*` CoB macro blocks and positions from the
    pristine `librelane/macros/macros_5v.yaml` (hash `c30be715...`);
  - drop the two demo SRAM entries;
  - add `grx930_test_chip` with the macro GDS, LEF, `.vh`, and `.lib`;
  - declare `i_chip_core.u_core` at `location: [442, 442]`, `orientation: N`;
  - set `PDN_MACRO_CONNECTIONS: ["i_chip_core.u_core VDD VSS VDD VSS"]`.
- Write a Path B copy of `grx930_overrides.yaml` in the staged tree:
  - `VERILOG_FILES` = `src/chip_top.sv` + `src/chip_core.sv` + macro `.vh`;
  - drop `../asic_core/*.sv`; do not compile the RTL core alongside the macro;
  - keep the 40 ns clock and the template pad ring, CoB cells, and filler
    settings for later gates;
  - copy `c930/asic_gf180mcu/wafer_space_integration/fill/` to the staged
    `fill/` directory and copy any PDN config named by the overrides to the
    path its `dir::` reference expects;
  - record the PDN configuration and the chosen ring option.

### B2.2 — Run to the assembly state

Run the template flow from lint and synthesis through pad ring and
`Odb.ManualMacroPlacement` to the first state that has the assembled macro,
pad ring, and PDN geometry. Stop before routing, fill, seal ring streamout, and
full precheck. Record the exact flow command, image digest, and stop step.

- Save the flow log, step logs, ODB/DEF, and pre-seal assembly GDS (or the
  state files each check reads).
- Confirm the flow log has no error and shows the macro instance placed. An
  `Odb.ManualMacroPlacement` message "no location configured, ignoring" is a
  fail.
- Check the netlist and elaboration:
  - lint/elaboration passes with the macro `.vh` as a black box;
  - `OpenROAD.CheckMacroInstances` resolves `i_chip_core.u_core`;
  - 9 signal nets connect the 9 pads to the 9 macro signal pins in the
    netlist; all 11 macro pins are declared;
  - no `gf180mcu_fd_ip_sram__sram512x8m8wm1` macro appears;
  - no RTL core module or `asic_core/*.sv` file is in the compiled file list.

If the flow rejects the black-box macro or a step stops before the assembly
state, record the error and the proposed step substitution or config change.
Do not change the frozen core or template to make the flow pass.

Known assembly risks to record on the first run:

- **Floorplan snap.** The 2026-12-12 template run logged `[IFP-0028] Core area
  lower left (442.000, 442.000) snapped to (442.400, 442.960)`. Compare the
  snapped core area with the fixed macro placement `(442,442)-(3490,4680)`.
  Do not move the macro without a recorded decision; check for PDN ring or
  placement overlap.
- **PDN core ring at CORE_AREA.** The template ring sits at the core boundary;
  choose and record one of the options in B2 pass condition 6 before B2 pass.
- **First macro flow run.** Treat it as a flow-validation run. If a flow step
  does not accept the macro black box, record the failing step and the
  proposed substitution before changing config.

### B2.3 — Run the geometry checks

Use the pinned precheck image's `check_top.py` (stage 2 of the precheck) and a
KLayout probe. Example command; replace `<assembly.gds>` with the saved
pre-seal assembly GDS:

```sh
docker run --rm --user 0:0 -v C:/Users/kubew/grx930:/work \
  ghcr.io/wafer-space/gf180mcu-precheck@sha256:104d9ccbc0d3e4bbffba6201b7f68cd8f64d064b5b9072b64a3a4c926d46339f \
  dev-shell bash -lc 'cd /workspace && python3 scripts/klayout/check_top.py \
    /work/build/production/path_b/assembly/<assembly.gds> --top chip_top'
```

This command is the stage-2 invocation style from the pinned image; verify it
on the first assembly output and record the exact command and exit code.

The B2 KLayout probe script is `build/production/path_b/assembly/b2_probe.rb`.
It is read-only and exits 0 on PASS, 1 on FAIL. Run it on the same saved layout
from the workspace mount:

```sh
MSYS2_ARG_CONV_EXCL='*' docker run --rm --user 0:0 \
  -v C:/Users/kubew/grx930:/work \
  --entrypoint klayout ghcr.io/efabless/openlane2:2.3.10 \
  -b -r /work/build/production/path_b/assembly/b2_probe.rb \
  -rd file=/work/build/production/path_b/assembly/<assembly.gds> \
  -rd lef=/work/build/production/path_b/macro/no_bar/grx930_test_chip_macro_tied.lef \
  > build/production/path_b/assembly/b2_probe.txt
```

In Git Bash on Windows, keep the `MSYS2_ARG_CONV_EXCL='*'` prefix. It stops
Git Bash from rewriting the container path `/work/...` to a local Windows path.

KLayout 0.29.4 in `ghcr.io/efabless/openlane2:2.3.10` was used to test the
probe; record the image digest, exact command, and exit code. If the pinned
precheck or flow image has a `klayout` binary, use that image with the same
`-b -r` arguments. The probe requires the LEF and checks all 11 macro pins;
with no `lef` argument it fails. It prints `B2_PROBE_PASS` or `B2_PROBE_FAIL`
and lists every permitted PDN touching shape. Optional overrides:
`-rd top=chip_top -rd macro=grx930_test_chip -rd die=3932,5122
-rd core=442,442,3490,4680 -rd pad_count=74`. The KLayout probe reads the same
saved layout and reports all of these numbers in `b2_probe.txt`:

| Check | Pass target |
|---|---|
| `check_top.py` result | pass, exit 0; design name `chip_top` matches the top-level cell |
| Top cells | exactly one top cell: `chip_top` |
| Database unit | 0.001 µm |
| Top bbox | inside `(0,0)-(3932,5122)` µm; record actual bbox |
| Macro instance | cell `grx930_test_chip`, orientation `N`, origin (442,442); probe reports the cell hierarchy path and ODB/flow log confirms `i_chip_core.u_core` |
| Macro placement bbox | `(442,442)-(3490,4680)` µm; inside CORE_AREA with 0 shapes outside |
| Macro boundary | 3048 × 4238 µm; no macro geometry outside its boundary |
| Pad ring overlap | compare the macro bbox with all wrapper geometry outside the `grx930_test_chip` subtree (pads, pad-ring/IO cells, CoB cells, and 37/0 openings); require intersection area = 0, 0 pad-opening shapes inside the macro bbox, and record the minimum gap |
| Pad ring and CoB cells | template positions kept: 74 pads; `qrcode_id` (26,26), `shuttle_id` (26,175.6), `project_id` (175.6,26), `marker` (3651,4841), `wafer_space_logo` / `gf180mcu_ws_ip__logo` (26,4952.75) |
| Demo SRAM | 0 instances of `gf180mcu_fd_ip_sram__sram512x8m8wm1` |
| Forbidden layers | 82/0 = 0, 53/0 = 0, 24/0 = 0, 96/0 = 0 shapes |
| PDN boundary | take wrapper PDN only (special-net shapes outside the `grx930_test_chip` subtree); count/area inside the macro bbox must be 0 except shapes that touch one of the 11 macro pin rects at the boundary; list every permitted touching shape and record the ring option |

Do not run `check_size.py` at B2: the seal ring is added later. Do not run
routing, filler, antenna, full precheck, or production gates at B2.

### B2.4 — Record and stop

- Write `build/production/path_b/assembly/B2_RUN.md` with one PASS/FAIL line
  for every B2 pass condition, the input and output hashes, and the flow
  command.
- On a fail, record the cause and the fix; rerun only the affected checks. On
  a pass, stop and review before Gate B3 routing.
- Do not commit unless asked.

## 4. Evidence checklist

Directory for B2 evidence: `build/production/path_b/assembly/`. Every item is
blank until B2 runs.

### Entry and inputs

- [ ] `B1_RUN.md` records an accepted B1 verdict for the exact macro GDS and
      CDL used here; residual waivers (if any) are numbered and signed.
- [ ] `build/production/precheck/path_b/INPUTS.sha256` lists the macro
      GDS/LEF/`.vh`/`.lib`/CDL, pristine template `chip_top.sv`,
      `slot_1x1.yaml`, `config.yaml`, and adapter source; `sha256sum -c` passes.
- [ ] The pristine template, frozen core, and G0 files are unchanged; the
      Path B workspace path and fresh run tag are recorded.

### Configuration and flow

- [ ] `chip_top.sv` has the template hash; `chip_core.sv` differs only in the
      macro instance (and its power connection if needed); record the diff.
- [ ] Path B macro file and Path B overrides are saved with hashes; they name
      only the macro black box and template files, with no `asic_core/*.sv`.
- [ ] Flow log and step logs are saved; lint/elaboration passed;
      `CheckMacroInstances` passed; `ManualMacroPlacement` placed
      `i_chip_core.u_core` at `(442,442)` `N`.
- [ ] Netlist check records 9 signal nets, 11 macro pins, and 0 demo SRAM
      instances.
- [ ] PDN ring choice (margin ring, or ring disabled with direct connection
      plan for B3) and its geometry result are recorded.

### Geometry and gate result

- [ ] `check_top.py` log shows pass and exit 0.
- [ ] KLayout probe script and `b2_probe.txt` are saved with the top-cell,
      dbu, bbox, macro placement, pad-ring overlap, CoB, forbidden-layer, and
      PDN numbers above.
- [ ] Macro inside CORE_AREA; no overlap with the pad ring; forbidden layers
      0; top bbox inside the die; CoB cells and pad ring at template positions.
- [ ] `B2_RUN.md` gives a PASS/FAIL result for every B2 pass condition, the
      reviewer name, and UTC time. B3 has not started.

### Run record fields

| Field | Value |
|---|---|
| Run tag / commit | |
| Flow command and image digest | |
| Macro GDS path and SHA-256 | |
| Assembly output path(s) and SHA-256 | |
| Top cell count and name | |
| dbu / top bbox | |
| Macro instance cell, origin, orientation, bbox | |
| Pad-ring overlap area and minimum gap | |
| Pad count and CoB positions | |
| Forbidden layer counts 82/0 / 53/0 / 24/0 / 96/0 | |
| PDN ring choice and boundary result | |
| Lint / macro instance / placement result | |
| B2 result (PASS/FAIL), reviewer, UTC | |
