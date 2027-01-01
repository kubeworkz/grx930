# G1 gmax team hand-out — missing DFT/ATPG work

Date: 2027-01-01 (UTC). Owner: **Gridworkz (DFT lead)**.

Status: **HAND-OUT ONLY — not a tool result, not a licence, and not G1 closure.
G1 is PAUSED as of 2026-12-30T18:27:42Z (not closed).**

Source records: `G1_INHOUSE_GMAX_REVIEW.md`,
`G1_TESTMAX_ACCESS_REQUEST_AND_EVIDENCE_CHECKLIST.md`, and
`G1_DECISION_MEMO.md`.

This hand-out lists what in-house `gmax` must add for GRX930 and the G1 exit
criteria the work must meet. It does not change the signed Option A decision
(licensed TestMAX DFT/ATPG plus SRAM BIST). Using `gmax` as the G1 tool route
needs a formal change to that decision. No Synopsys contact is to be made while
G1 is paused.

## 1. Branch and build facts

- Project path on the owner computer: `C:\Users\kubew\gmax` (the owner calls it
  `/gmax`).
- Current checkout: branch `feat/wp-511-sram-intake`, commit `ee1f450`; the
  worktree is clean.
- No branch and no `origin/main` state has all three features (DRC, STIL
  export, and SRAM BIST).

| Branch | Commit | Content |
|---|---|---|
| `feat/wp-103-drc` | `3169397` | WP-103 DRC engine and rules DFT001–DFT020; merged to `origin/main` at `e579aad` (PR #57). |
| `feat/wp-106-pattern-ir` | `97d81dd` | WP-106 pattern IR, STIL 1.1 writer and STIL/SPF reader; includes DRC; no BIST files; not merged to `origin/main`. |
| `feat/wp-511-sram-intake` | `ee1f450` | WP-511 SRAM intake/fault models, WP-512 collar/wrapper, WP-513 March engine/controller; includes DRC; no pattern-export files. |
| `feat/wp-512-collar`, `feat/wp-513-march-engine` | `9db0e46`, `146b78f` | Earlier BIST commit history included in `feat/wp-511-sram-intake`. |

- The existing WSL binary (`gmax 0.1.0`) is stale. It does not recognize
  `run_drc`, `run_bist`, `write_collar`, `read_macro`, or `read_stil`.
- No rebuild, `gmax` test run, or grx930 run was done for the review. No grx930
  run, G1 coverage report, or G1 evidence exists.
- The README and `docs/specs/grx930-dft-atpg-readiness.md` (checked against
  `main` at `cb84e09`) lag the feature branches.

### What exists now (limits)

- **DFT DRC (WP-103):** `gmax run_drc <design.dfdb> <report.json> [--waivers
  <file>] [--scan-map <file>]` reports rules DFT001–DFT020. It reports only and
  does not rewrite the design. Without `--scan-map`, it derives the map from
  `ScanCell` gates; chain-shape rules DFT002, DFT013, DFT015, DFT016, and
  DFT020 stay quiet on that derived map.
- **STIL export (WP-106, separate branch only):** a masked capture `run_atpg`
  writes `patterns.json` and `patterns.stil` with coverage and manifest
  reports. There is no WGL writer and no tester cycle/timing writer (planned
  WP-211/WP-215).
- **SRAM BIST (WP-511 to WP-513):** component commands handle one macro at a
  time. `write_collar` and `run_bist` allow 1–16 address bits and 1–64 data
  bits; macro intake allows 1–24 address bits and 1–256 data bits. The
  controller read path is combinational, and scalar simulation does not sample
  the clock. ATPG still treats `MEMORY` gates as an opaque X boundary.

## 2. Missing items

**Branch and build**
- [ ] Combine DRC, STIL pattern export, and SRAM BIST on one branch.
- [ ] Rebuild the binary and confirm the new commands work.
- [ ] Update the README and readiness note to match the branch.

**Scan insertion (DFT)**
- [ ] Add scan replacement and chain stitching (WP-101/WP-102). Neither is in
      any reviewed branch; `src/core/dft` has capture, scan-frame, scan-map, and
      DRC code only.
- [ ] Add scan-cell generation and mapping. The Verilog importer emits
      `Dff`/`Dlat`, not `ScanCell`; `--scan-map` rejects a netlist with no scan
      cells.
- [ ] Support the grx930 inputs, pinned by SHA-256: netlist, Liberty set, LEF,
      PDK/DFT libraries, scan-cell mapping, and scan specification
      (TBD-01/TBD-03). WP-101 is not authorized; G0-D04 and G0-D05 are open.
- [ ] Write a scan-inserted netlist and DEF, a scan report with chain count
      (8–16 chains), chain lengths, flop coverage (every flop in exactly one
      chain), and proof of 0 DFT DRC violations.
- [ ] Pass shift-in/shift-out simulation.

**Boundary scan**
- [ ] Add IEEE 1149.1 boundary scan (WP-501–WP-506): test access port (TAP)
      with TCK, TMS, TDI, and TDO.
- [ ] Cover all I/O pads and generate the boundary-scan description file
      (BSDL).
- [ ] Verify the required JTAG instructions, TAP transitions, chain integrity,
      and EXTEST/SAMPLE behavior in simulation.

**ATPG**
- [ ] Add transition-delay ATPG, with launch/capture clocking and scan-enable
      timing documented.
- [ ] Add test compression.
- [ ] Add full-design ATPG with SRAM models.
- [ ] Add the WGL writer and tester cycle/timing writer (WP-211/WP-215); bring
      STIL export onto the combined branch.
- [ ] Produce stuck-at and transition coverage reports, fault-simulation
      reports, and the uncovered-fault list.

**SRAM BIST**
- [ ] Implement WP-514 repair analysis (BIRA/eFuse).
- [ ] Implement WP-515 BIST integration and mode DRC: full-design collar and
      BIST insertion, one BIST controller muxed across the SRAMs, and
      documented test-mode selection.
- [ ] Implement WP-516 BIST verification and ATE vectors.
- [ ] Add multi-macro and full-design support with a clocked controller read
      path and clocked simulation. Cover every SRAM instance (41 in the current
      manufacturing plan, or the frozen-netlist count) with a pass/fail
      signature; exclude no SRAM.

## 3. G1 exit criteria the work must meet

| Criterion | Required result |
|---|---|
| Scan chains | 8–16 scan chains; every flop is in exactly one chain; SI/SO/SE/SCE and scan-clock connections are recorded. |
| DFT DRC | 0 DFT DRC violations in the insertion report. |
| SRAM BIST | Every SRAM instance is covered by BIST (stuck-at, transition, and coupling faults consistent with March C-), with retained pass/fail signatures. |
| Boundary scan | IEEE 1149.1 boundary scan covers all I/O pads, with BSDL and simulation evidence. |
| Stuck-at ATPG | Stuck-at coverage **≥95%**; uncovered faults reviewed and disposition recorded by the DFT lead. |
| Transition ATPG | Transition coverage **≥90%**; uncovered faults reviewed and disposition recorded by the DFT lead. |
| Retained artifacts | ATPG patterns in STIL and a fault-simulation report are retained. |

Required evidence in `build/production/dft/`:

- `dft_insert.log`, `scan_report.txt`, `atpg.log`, `patterns.stil`, and
  `fault_coverage.txt`.
- Shift-in/shift-out simulation results, BIST simulation results for every
  SRAM, and boundary-scan simulation results.
- SHA-256 hashes of all artifacts against the frozen inputs.
- Version-controlled insertion and ATPG scripts that match the run logs.
- DFT lead review and G1 signature on real evidence. `G1_status.txt` is updated
  from the actual evidence and does not claim READY/PASS without the artifacts.

After scan insertion, G2 starts only from the scan-inserted netlist and DEF.
Pre-DFT G2, G3, and G4 results and affected B1–B5 and wrapper G0 evidence are
superseded. No LVS is used as G1 evidence.
