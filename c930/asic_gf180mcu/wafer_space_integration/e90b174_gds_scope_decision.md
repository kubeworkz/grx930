# The 9 December RTL change and the frozen 180 nm GDS — decision record

**Date:** 2026-12-12

**Decision:** `e90b174` is **not** in the 180 nm part. The frozen GDS stands.
This note records a scope decision. It does not replace the G0 signoff or any
tapeout gate.

## What changed

`e90b174` (9 December 2026) removes the dead branch-target alignment check and
uses 65-bit prefix adders where the E0b screen needed them. It changes ten files
in `c930/asic_gf180mcu/openlane2_rtl/src` and the same ten in `rv64imac/RTL`.
The commit also carries the divider and result-select RTL.

The `n7-emu` branch carries four mirror RTL commits against `origin/main`:
`90699b0` (result hold), `adbf023` (sign-fold and radix-4), `6829871` (booth
shift) and `e90b174`. A merge is a new RTL baseline, not one commit.

## Why the frozen GDS stands

1. **Source proof.** The 180 nm source is the GF180 mirror in the main worktree.
   Its `riscv_core_branch_unit.sv` still has `i_branch_unit_targetPC` and
   `o_branch_unit_addr_mismatch` (lines 24, 27 and 49). The file last changed in
   `5e6f89a` (11 October), before the 21 November freeze. `origin/main` has the
   same old code. The G0 manifest does not pin the RTL hash, so the exact hash
   is not recorded; that is a gap a future GDS must close.
2. **Freeze.** G0 froze the GDS, CDL, DEF and SPEF on 21 November. The frozen
   GDS is `build/production/final/grx930_test_chip_final.gds`, 154,570,546
   bytes. The RTL change after the freeze does not alter those files. The frozen
   GDS is the tapeout artifact.
3. **Target and proof.** The 180 nm part runs at 40 ns (25 MHz); the setting is
   `"CLOCK_PERIOD": 40.0` in `openlane2_design/config.json:5` and
   `openlane2_rtl/config.json:5`. The change targets the ASAP7 1 ns screen. The
   focused branch/CSR test and the unit tests pass, but the full 106-case
   `tb_c930_soc` sweep was not completed after the removal and not rerun after
   the result-select change. The change is not end-to-end proven, and it is not
   needed for the 180 nm function.
4. **Cost and state.** A new GDS would need a full flow and a new G0 freeze. It
   would not fix the real blockers: the reset tree, hold, the unrun precheck,
   and the missing upload. The part is not taped out; the GDS is not uploaded;
   the checklist is not signed. The frozen GDS is the current tapeout candidate.

## Consequence: the mirror is ahead

The `n7-emu` mirror differs from the 180 nm mainline source. Two rules follow:

- Do not run the 180 nm flow from the `n7-emu` mirror and call the result the
  same part. That is a new GDS with a new freeze.
- If `n7-emu` merges to main, the 180 nm source changes as a branch, not one
  commit. The next 180 nm GDS must include the merged mirror or revert it, and
  pin the RTL hash, so the source and the GDS match.

## If a new GDS is built

If the branch merges into the 180 nm source, or the part is re-spun, a new GDS
needs:

- The merged mirror as the source, with a pinned RTL hash in the G0 manifest.
- A full flow: synthesis, floorplan, place and route, CTS, routing, antenna
  repair, fill, GDS stream-out.
- Timing closure at 40 ns, including the reset tree (the 2,132-load buffer) and
  hold. The reset-fix report's repaired database reads −35.29 ns setup WNS; the
  RTL change is not a reset fix.
- DRC, LVS, antenna and density signoff. G2 has never run.
- New SPEF, CDL and DEF; new geometry checks; a new G0 input freeze and
  signoff. The old G0 CDL exception is not carried forward.
- A new wafer.space precheck on the final GDS (pad mask, 5 nm grid, density,
  antenna), a new package, a new checklist and a new upload.

## Open items (not changed by this decision)

- The G0 record is inconsistent: `G0_signoff.txt` says SIGNED, `G0_status.txt`
  says READY_FOR_REVIEW, and `G2_status.txt` says G0 is unsigned. Reconcile it
  before upload.
- Timing: the reset tree and hold are open; do not quote a frequency.
- Submission: no precheck on the final GDS, no package, no upload, no slot.

## Evidence

| Fact | Where |
|---|---|
| `e90b174` is on `n7-emu` only | `git branch -a --contains e90b174`: `n7-emu`, `origin/n7-emu` |
| Four mirror commits on `n7-emu` | `git log origin/main..n7-emu -- c930/asic_gf180mcu/openlane2_rtl/src` |
| 180 nm branch unit is old | `c930/asic_gf180mcu/openlane2_rtl/src/riscv_core_branch_unit.sv:24,27,49`; last change `5e6f89a` (11 October) |
| 40 ns target | `openlane2_design/config.json:5`, `openlane2_rtl/config.json:5` |
| G0 manifest has no RTL | `build/production/manifests/input_sha256.txt` (13 entries) |
| Frozen GDS | `build/production/final/grx930_test_chip_final.gds`, 21 November, 154,570,546 bytes |
| E0b functional caveat | `c930/asic_n7/reports/e0b_core_report.md:872,1007` |
