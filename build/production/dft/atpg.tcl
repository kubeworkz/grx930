# =============================================================================
# GRX930_G1_SKELETON_NOT_EVIDENCE
# GRX930 G1 ATPG SKELETON
# STATUS: DRAFT / NOT RUN / NOT EVIDENCE
# =============================================================================
#
# This is a docs-only skeleton for build/production/dft/atpg.tcl.
# It intentionally contains no executable Tcl and must not be represented as a
# completed ATPG run. The GRX930_G1_SKELETON_NOT_EVIDENCE marker makes
# g1_dft.sh fail closed while this file is still a skeleton. Remove the marker
# only when replacing this file with the real licensed TestMAX ATPG script.
#
# Fill this file only after licensed TestMAX ATPG/TetraMAX access, the
# scan-inserted netlist and DEF from G1 insertion, and the named DFT lead are in
# place. Record the tool version, license checkout, launcher, and command
# transcript with the run.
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
# TODO: Confirm commercial TestMAX ATPG/TetraMAX entitlement and tool version.
# TODO: Confirm the ATPG launcher in order:
#         tmax2 -> tetramax -> tmax64 -> tmax.
# TODO: Confirm scan insertion completed with 0 DFT DRC and shift-in/out passes.
# TODO: Use only the scan-inserted netlist and DEF from the G1 insertion run.
# TODO: Pin the scan netlist, scan DEF, liberty, and DFT library inputs with
#       SHA-256.
# TODO: Confirm no LVS is being run as part of G1.
#
# =============================================================================
# 1. ATPG SETUP
# =============================================================================
#
# TODO: Load the scan-inserted netlist and scan DEF.
# TODO: Read the GF180MCU liberty and ATPG/DFT libraries.
# TODO: Define the top module, scan chains, scan-enable, and scan clocks.
# TODO: Confirm the ATPG library is consistent with the insertion run.
# TODO: Resolve all ATPG rule violations before launching either fault model.
#
# =============================================================================
# 2. STUCK-AT ATPG
# =============================================================================
#
# TODO: Build the stuck-at fault list from the scan-inserted netlist.
# TODO: Run stuck-at ATPG to a target of at least 95% coverage.
# TODO: Review the uncovered-fault list and record the DFT lead's disposition.
# TODO: Retain the fault-simulation report.
# TODO: Export stuck-at patterns in STIL.
#
# =============================================================================
# 3. TRANSITION ATPG
# =============================================================================
#
# TODO: Build the transition fault list from the scan-inserted netlist.
# TODO: Run transition ATPG to a target of at least 90% coverage.
# TODO: Document launch/capture clocking and scan-enable timing.
# TODO: Review the uncovered-fault list and record the DFT lead's disposition.
# TODO: Retain the fault-simulation report.
# TODO: Export transition patterns in STIL.
#
# =============================================================================
# 4. REPORTS AND OUTPUTS
# =============================================================================
#
# Expected outputs:
#   build/production/dft/atpg.log
#   build/production/dft/patterns.stil
#   build/production/dft/fault_coverage.txt
#   stuck-at and transition coverage reports (record the exact paths)
#   uncovered-fault lists and dispositions (record the exact paths)
#
# TODO: Record artifact hashes against the scan inputs.
# TODO: Attach the command transcript and tool/license evidence.
# TODO: Confirm the pattern count and fault-simulation results are retained.
#
# =============================================================================
# 5. G1 HANDOFF
# =============================================================================
#
# TODO: Confirm stuck-at coverage is at least 95%.
# TODO: Confirm transition coverage is at least 90%.
# TODO: Confirm both uncovered-fault lists were reviewed.
# TODO: The DFT lead signs the G1 record only after the evidence is reviewed.
# TODO: Do not start G2 until G1 is signed.
# TODO: Mark all pre-DFT LVS, DRC, and STA results as superseded after scan
#       insertion.
