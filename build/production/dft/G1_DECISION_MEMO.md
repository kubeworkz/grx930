# G1 decision memo — DFT/ATPG path

**Status:** DECISION MEMO — not a gate result, signature, or waiver

**Date:** 2026-11-22

**Scope:** G1 DFT/ATPG for the GRX930 production flow. This memo does not
change G0 or G2, does not sign `G0_signoff.txt`, and does not authorize an LVS
run.

## Bottom line

**Use licensed Synopsys TestMAX DFT/ATPG access, together with an SRAM BIST
solution.** Of the three options reviewed here, it is the only one that can fit
the G1 exit criteria already recorded in the production plan:

- 8–16 scan chains covering every flop
- 0 DFT DRC violations
- SRAM BIST for every SRAM instance
- IEEE 1149.1 boundary scan for all I/O
- Stuck-at coverage ≥95%
- Transition coverage ≥90%
- Retained ATPG patterns and fault simulation
- A named DFT lead's G1 signoff

Fault/Difetto is suitable only as a limited research experiment unless the
production test requirements are formally reduced. A signed waiver is not
recommended for the production gate because the existing plan says a no-scan
waiver does not waive ATPG or test evidence.

## Current state

- `G1_status.txt` is `BLOCKED`.
- `DFT lead` is unassigned.
- No DFT/ATPG launcher is installed or on `PATH`.
- `build/production/dft/dft_insert.tcl` and `atpg.tcl` do not exist.
- No scan-inserted netlist/DEF, scan report, ATPG log, pattern file, fault
  coverage report, or G1 signoff exists.
- The G1 stub test verifies launcher-selection logic only; it is not DFT
  evidence.
- `PRODUCTION_SIGNOFF_PLAN.md` requires G1 before G2 and states that any LVS
  run before G1 is a pre-DFT result that must be repeated after scan insertion.

## Options

| Option | What it provides | G1 fit | Main risks |
|---|---|---|---|
| **A. Licensed TestMAX access** | TestMAX DFT/DFT Compiler and TestMAX ATPG/TetraMAX; scan insertion, boundary scan, stuck-at and transition ATPG; SRAM BIST from a separate BIST solution (for example TestMAX SMS) | **Can meet the production gate as written** | Commercial license cost and lead time; BIST solution and exact launcher must be confirmed for the installed release |
| **B. Limited Fault/Difetto experiment** | Fault: scan stitching, stuck-at ATPG, limited JTAG. Difetto: alpha LibreLane DFT flow using OpenROAD scan insertion and Quaigh ATPG | **Does not meet G1** — no production transition ATPG, SRAM BIST, or complete boundary-scan evidence | Integration work; Fault's bundled Atalanta/PODEM commercial-use restrictions; Difetto is alpha and unproven on this design |
| **C. Signed DFT waiver** | A design-lead/DFT-owner waiver of scan or test requirements | **Only if the production requirements are formally changed**; the current plan does not waive ATPG or test evidence | Removes production test coverage without replacing it; leaves G2 and foundry review without G1 evidence; no waiver is currently recorded |

### Option A — licensed TestMAX (recommended)

Use Synopsys Cloud or a short-term commercial entitlement for TestMAX DFT and
TestMAX ATPG, plus a memory-BIST solution such as TestMAX SMS. The University
Program is academic-only and is not a direct route for a private company.

Execution:

1. Assign the DFT lead.
2. Obtain TestMAX DFT/DFT Compiler and TestMAX ATPG access, plus the SRAM BIST
   solution required by G1.
3. Confirm the release-specific launchers (`testmax dft_shell`, `dftc`, or
   `dc_shell`; `tmax2`, `tetramax`, `tmax64`, or `tmax`).
4. Author `dft_insert.tcl` and `atpg.tcl` against the GF180MCU library.
5. Run scan insertion and boundary scan, implement SRAM BIST, and run
   stuck-at/transition ATPG.
6. Retain logs, scan report, patterns, fault coverage, and the DFT-lead signoff.
7. Only then start G2.

If Gridworkz does not obtain a direct license, a qualified DFT service provider
using licensed TestMAX tools is preferable to changing the gate to an
open-source flow.

### Option B — limited Fault/Difetto experiment

This can be useful to prototype scan insertion or evaluate tooling, but it does
not satisfy the current production gate. Fault's ATPG is stuck-at-focused;
OpenROAD `dft` performs basic scan insertion without ATPG; Difetto is alpha and
would require LibreLane integration and validation on this GF180 design.

Use this only as a separate research task with no G1 or G2 claim. If it is
intended to replace the production flow, the DFT lead and design lead must first
amend the G1 requirements and record the reduced test coverage explicitly.

### Option C — signed DFT waiver

A waiver is only appropriate if the product requirements are deliberately
changed — for example, a prototype vehicle explicitly accepted without scan or
BIST. It is not a substitute for G1 evidence under the current production plan.
The plan states that a no-scan waiver does not waive ATPG or test-evidence
requirements.

No waiver is currently recorded. Any waiver must be signed by the authorized
design lead/DFT owner; it cannot be created or signed by the agent.

## Recommendation

**Choose Option A.** Of the three options, it is the only one that can fit the
production gate already agreed for this flow. Keep Option B as a separate,
clearly labeled research experiment only. Do not use Option C unless the
production test requirements are formally revised and the reduced coverage is
accepted by the design lead.

## Decision requested

- Approve pursuit of TestMAX DFT/ATPG access.
- Assign the DFT lead.
- Confirm whether any production test requirement is being intentionally waived;
  absent that confirmation, G1 remains `BLOCKED` and G2 cannot start.

This memo changed no G0/G2 record. No LVS was run.
