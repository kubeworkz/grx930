# =============================================================================
# GRX930_G1_SKELETON_NOT_EVIDENCE
# GRX930 G1 DFT INSERTION SKELETON
# STATUS: DRAFT / NOT RUN / NOT EVIDENCE
# =============================================================================
#
# This is a docs-only skeleton for build/production/dft/dft_insert.tcl.
# It intentionally contains no executable Tcl and must not be represented as a
# completed DFT run. The GRX930_G1_SKELETON_NOT_EVIDENCE marker makes
# g1_dft.sh fail closed while this file is still a skeleton. Remove the marker
# only when replacing this file with the real licensed TestMAX insertion script.
#
# Fill this file only after licensed TestMAX DFT/DFT Compiler access, the
# GF180MCU libraries, and the named DFT lead are in place. Record the tool
# version, license checkout, launcher, and command transcript with the run.
#
# Reference:
#   build/lvs_chip/PRODUCTION_SIGNOFF_PLAN.md  (G1)
#   build/production/dft/G1_TESTMAX_ACCESS_REQUEST_AND_EVIDENCE_CHECKLIST.md
#   build/production/dft/G1_DECISION_MEMO.md
#
# =============================================================================
# 0. SCOPE AND PRECONDITIONS
# =============================================================================
#
# TODO: Confirm the DFT lead is assigned and named in the G1 record.
# TODO: Confirm commercial TestMAX DFT/DFT Compiler entitlement and tool version.
# TODO: Confirm the launcher:
#         - testmax -help advertises dft_shell, or
#         - dftc, or
#         - dc_shell.
# TODO: Confirm the GF180MCU liberty, LEF, DFT rule deck, and scan-cell library.
# TODO: Pin the synthesis netlist and library inputs with SHA-256.
# TODO: Confirm no LVS is being run as part of G1.
#
# =============================================================================
# 1. DESIGN AND LIBRARY SETUP
# =============================================================================
#
# TODO: Load the frozen synthesis netlist.
# TODO: Read the GF180MCU liberty, LEF, and DFT/scan-cell libraries.
# TODO: Define the top module and resolve all references.
# TODO: Check for black boxes, undriven clocks, and unresolved scan controls.
#
# =============================================================================
# 2. SCAN INSERTION
# =============================================================================
#
# TODO: Replace sequential cells with scan-enabled equivalents.
# TODO: Insert full scan so every flop is in exactly one scan chain.
# TODO: Build 8-16 scan chains, with SI/SO/SE/SCE and scan-clock connections.
# TODO: Run DFT DRC and resolve every violation; the target is 0 DFT DRC.
# TODO: Run the shift-in/shift-out integrity check.
# TODO: Write scan_report.txt with chain count, chain lengths, and flop
#       coverage.
# TODO: Write the scan-inserted netlist and scan DEF.
#
# =============================================================================
# 3. SRAM BIST
# =============================================================================
#
# TODO: Cover every SRAM instance (41 in the current manufacturing plan, or the
#       final count from the frozen netlist).
# TODO: Insert one BIST controller muxed across the SRAMs and record test-mode
#       selection.
# TODO: Implement March C- coverage for stuck-at, transition, and coupling
#       faults.
# TODO: Simulate BIST for every SRAM and retain the pass/fail signature.
# TODO: Confirm no SRAM is omitted or left without a BIST path.
#
# =============================================================================
# 4. IEEE 1149.1 BOUNDARY SCAN
# =============================================================================
#
# TODO: Implement the standard 4-wire TAP: TCK, TMS, TDI, and TDO.
# TODO: Implement the 4-bit instruction register with EXTEST, PRELOAD, SAMPLE,
#       and BYPASS.
# TODO: Cover all I/O pads with boundary-scan cells.
# TODO: Generate the BSDL for board-level test integration.
# TODO: Verify TAP transitions, boundary-scan chain integrity, and EXTEST/
#       SAMPLE behavior in simulation.
#
# =============================================================================
# 5. REPORTS AND OUTPUTS
# =============================================================================
#
# Expected outputs:
#   build/production/dft/dft_insert.log
#   build/production/dft/scan_report.txt
#   scan-inserted netlist (record the exact path)
#   scan DEF (record the exact path)
#   BIST and boundary-scan reports/signatures (record the exact paths)
#
# TODO: Record artifact hashes against the frozen inputs.
# TODO: Attach the command transcript and tool/license evidence.
#
# =============================================================================
# 6. G1 HANDOFF
# =============================================================================
#
# TODO: Confirm 0 DFT DRC violations.
# TODO: Confirm every flop is covered and shift-in/shift-out passes.
# TODO: Confirm every SRAM has BIST and all I/O have boundary scan.
# TODO: Hand the scan-inserted netlist and DEF to the ATPG flow.
# TODO: The DFT lead signs the G1 record only after the evidence is reviewed.
# TODO: Do not start G2 until G1 is signed.
# TODO: Mark all pre-DFT LVS, DRC, and STA results as superseded after scan
#       insertion.
