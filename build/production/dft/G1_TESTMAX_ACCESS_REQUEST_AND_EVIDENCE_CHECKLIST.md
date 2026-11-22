# G1 TestMAX access request and evidence checklist

**Status:** DRAFT — not sent, not licensed, not a G1 result, and not a waiver.

**Scope:** GRX930 G1 DFT/ATPG on GF180MCU. This document does not change G0 or
G2 and does not authorize an LVS run.

## Part 1 — TestMAX access request

**Subject:** Commercial TestMAX DFT/ATPG and SRAM BIST access for GRX930
(GF180MCU)

Hello Synopsys team,

Gridworkz is preparing the GRX930 test chip for a production DFT/ATPG gate on
GF180MCU. We request a commercial project entitlement, not University Program
access, for:

- TestMAX DFT / DFT Compiler
- TestMAX ATPG / TetraMAX
- A memory-BIST solution for the SRAMs (TestMAX SMS or equivalent)

The work covers 8–16 full-scan chains, SRAM BIST for every SRAM instance, IEEE
1149.1 boundary scan on all I/O, and stuck-at and transition ATPG. Key G1
targets include 0 DFT DRC violations, stuck-at coverage ≥95%, and transition
coverage ≥90%.

Please provide:

1. A quote for Synopsys Cloud or on-premises commercial access, for a term
   covering G1 through scan-netlist freeze.
2. The current supported release and confirmation that it can use the GF180MCU
   liberty, LEF, and DFT libraries.
3. The release-specific launcher names for DFT and ATPG, including whether
   `testmax -help` advertises `dft_shell`.
4. Installation/configuration support and the license checkout procedure.
5. Any evaluation or NDA steps required before design data is shared.

No design data is attached to this request. We can provide the frozen synthesis
netlist and library versions under NDA.

Regards,

[Name]
[Title]
Gridworkz
[Email]
[Date]

## Part 2 — G1 evidence checklist

G1 signoff requires the production-plan exit criteria; the items below are the
evidence to collect against them. A checked box without a retained artifact is
not evidence.

### 0. Ownership and setup

- [ ] DFT lead assigned and named in the G1 record.
- [ ] Commercial TestMAX DFT and ATPG entitlement checked out, plus the SRAM
      BIST solution; tool version and checkout transcript retained.
- [ ] DFT launcher confirmed: `testmax -help` advertises `dft_shell`, otherwise
      `dftc` or `dc_shell`, with the command transcript retained.
- [ ] ATPG launcher confirmed in order: `tmax2` → `tetramax` → `tmax64` → `tmax`,
      with the command transcript retained.
- [ ] Inputs pinned by SHA-256: synthesis netlist, liberty, LEF, and PDK/DFT
      libraries.
- [ ] `dft_insert.tcl` and `atpg.tcl` are version-controlled and match the run
      logs.

### 1. Scan insertion

- [ ] Full scan: every flop is in exactly one scan chain.
- [ ] 8–16 scan chains, with SI/SO/SE/SCE and scan-clock connections recorded.
- [ ] **0 DFT DRC violations** in the insertion report.
- [ ] `scan_report.txt` retained with chain count, chain lengths, and flop
      coverage.
- [ ] Shift-in/shift-out simulation passes.
- [ ] Scan-inserted netlist and scan DEF retained.

### 2. SRAM BIST

- [ ] Every SRAM instance is covered — all 41 instances in the current
      manufacturing plan, or the final count from the frozen netlist.
- [ ] One BIST controller is muxed across the SRAMs, with test-mode selection
      documented.
- [ ] BIST coverage includes stuck-at, transition, and coupling faults,
      consistent with the plan's March C- coverage.
- [ ] BIST simulation passes for every SRAM, with a retained pass/fail signature.
- [ ] No SRAM is silently excluded or left without a BIST path.

### 3. Boundary scan

- [ ] IEEE 1149.1 TAP implemented with TCK, TMS, TDI, and TDO.
- [ ] Boundary scan covers all I/O pads.
- [ ] BSDL generated from the final boundary-scan description.
- [ ] Required JTAG instructions and TAP transitions verified in simulation.
- [ ] Boundary-scan chain integrity and EXTEST/SAMPLE behavior retained.

### 4. Stuck-at ATPG

- [ ] Stuck-at coverage **≥95%**.
- [ ] `fault_coverage.txt` retained, including the uncovered-fault list.
- [ ] Uncovered faults reviewed and disposition recorded by the DFT lead.
- [ ] ATPG patterns exported in STIL and retained.
- [ ] Fault-simulation report retained.

### 5. Transition ATPG

- [ ] Transition coverage **≥90%**.
- [ ] Launch/capture clocking and scan-enable timing documented.
- [ ] Transition patterns exported in STIL and retained.
- [ ] Coverage report and uncovered-fault list retained.
- [ ] Uncovered faults reviewed and disposition recorded by the DFT lead.

### 6. Traceability and G1 signoff

- [ ] `dft_insert.log`, `scan_report.txt`, `atpg.log`, `patterns.stil`, and
      `fault_coverage.txt` exist in `build/production/dft/`.
- [ ] Artifact hashes are recorded against the frozen inputs.
- [ ] DFT lead reviews the evidence and signs the G1 record.
- [ ] `G1_status.txt` is regenerated from the actual evidence and does not
      claim READY/PASS without the artifacts.
- [ ] G2 starts only from the scan-inserted netlist and DEF; pre-DFT LVS, DRC,
      and STA results are marked superseded.
- [ ] No LVS was used as G1 evidence.

**Current status:** G1 is `BLOCKED`; no launcher, Tcl scripts, scan netlist,
BIST evidence, boundary-scan evidence, ATPG patterns, or DFT-lead signoff is
present. This checklist is a planning document and does not claim otherwise.
