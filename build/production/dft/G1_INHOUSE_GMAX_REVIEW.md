# G1 in-house `/gmax` review

Date: 2026-12-31 (UTC). Updated: 2027-01-01 (UTC). Owner: **Gridworkz (DFT lead)**.

Status: **REVIEW ONLY — not a tool result, not a licence, and not G1 closure.
G1 is PAUSED as of 2026-12-30T18:27:42Z (not closed).**

Team hand-out: [G1_GMAX_TEAM_HANDOUT.md](G1_GMAX_TEAM_HANDOUT.md) — missing
DFT/ATPG work, branch and build facts, and G1 exit criteria.

## 1. Location and revisions

- Path on this computer: `C:\Users\kubew\gmax` (the project the owner named as
  `/gmax`; `/gmax` is not a root directory in Git Bash).
- Current checkout: branch `feat/wp-511-sram-intake`, commit `ee1f450`; the
  worktree is clean.
- Branches inspected:

| Branch | Commit | Content |
|---|---|---|
| `feat/wp-103-drc` | `3169397` | WP-103 DRC engine and rules DFT001–DFT020; merged to `origin/main` at `e579aad` (PR #57). |
| `feat/wp-106-pattern-ir` | `97d81dd` | WP-106 pattern IR, STIL 1.1 writer and STIL/SPF reader; includes DRC; no BIST files; not merged to `origin/main`. |
| `feat/wp-511-sram-intake` | `ee1f450` | WP-511 SRAM intake/fault models, WP-512 collar/wrapper, WP-513 March engine/controller; includes DRC; no pattern-export files. |
| `feat/wp-512-collar`, `feat/wp-513-march-engine` | `9db0e46`, `146b78f` | Earlier BIST commit history included in `feat/wp-511-sram-intake`. |

- **No branch and no `origin/main` state has all three features.** The current
  checkout has DRC and BIST code, but not the STIL export branch.
- Source, tests, feature specs, and git state were reviewed. The existing WSL
  binary (`gmax 0.1.0`) does not recognize `run_drc`, `run_bist`, `write_collar`,
  `read_macro`, or `read_stil`; that build is stale. No rebuild, `gmax` test run,
  or grx930 run was performed for this review.
- The README and readiness note lag the feature branches: the README still
  labels the DRC engine and pattern export as planned, and
  `docs/specs/grx930-dft-atpg-readiness.md` (checked against `main` at
  `cb84e09`) still says grx930 DFT insertion and ATPG cannot start.

## 2. Capabilities now in the feature branches

### DFT DRC — WP-103 (current checkout and `origin/main`)

- Command: `gmax run_drc <design.dfdb> <report.json> [--waivers <file>]
  [--scan-map <file>]`.
- Implements rules **DFT001–DFT020**, with union-find clock domains, Tarjan SCC
  for combinational loops, X-reachability, severity, auto-fix labels, a JSON
  report, and waivers. A waiver needs an owner, reason, and expiry; a malformed
  or expired waiver fails the run. The engine reports only and does not rewrite
  the design.
- Without `--scan-map`, the map is derived from `ScanCell` gates. Chain-shape
  rules DFT002, DFT013, DFT015, DFT016, and DFT020 stay quiet on a derived map.

### Pattern export — WP-106 (`feat/wp-106-pattern-ir` only)

- Adds a canonical pattern IR, a STIL 1.1 writer, a STIL/SPF reader, and the
  `read_stil` command.
- In a **masked capture run**, `run_atpg` writes `patterns.json` and
  `patterns.stil` beside the coverage and manifest reports. The manifest records
  the STIL path, hash, and count. PODEM PPI seed values are recorded in scan
  frames for replay.
- There is no WGL writer and no tester cycle/timing writer; those remain planned
  (WP-211/WP-215).
- These files are on `feat/wp-106-pattern-ir` only. The current checkout still
  has the older four files in `src/core/pattern` (no `ir.cpp`, `ir_build.cpp`,
  or `stil.cpp`).

### SRAM BIST — WP-511 to WP-513 (current checkout)

- **WP-511 SRAM intake and fault models:** `gmax read_macro` reads per-macro
  JSON metadata and can attach it to a `.dfdb`, turning the macro's `BLACKBOX`
  gates into `MEMORY` gates. `SramMemory` models stuck-at, transition, coupling,
  and word-line faults. `sim::MemorySimulator` performs scalar simulation with
  attached SRAM models; ATPG still treats `MEMORY` as an opaque X boundary.
- **WP-512 collar and wrapper:** `gmax write_collar` writes a Verilog-2001
  wrapper for one macro with functional bypass, BIST-port muxing, optional 0–4
  functional pipeline stages, controller instantiation, and a gate-count report.
- **WP-513 March engine and BIST controller:** `gmax run_bist` runs MATS+,
  March C-, or a programmable sequence on the built-in array model and writes
  Verilog-2001 controller RTL. It reports operation count, mismatches, pass/fail,
  and a CRC-32 signature.
- Limits: these are component-level commands for **one macro at a time**. The
  CLI bounds are 1–16 address bits and 1–64 data bits for `run_bist` and
  `write_collar`; macro intake allows 1–24 address bits and 1–256 data bits.
  The controller read path is combinational, and scalar simulation does not
  sample the clock.
- **Not implemented:** WP-514 repair analysis (BIRA/eFuse), WP-515 BIST
  integration and mode DRC, and WP-516 BIST verification and ATE vectors. No
  collar/BIST insertion into a full design database, no repair signatures, and
  no SRAM BIST result for grx930 exist. Boundary scan (WP-501–WP-506) is also
  still absent.

## 3. Still missing for grx930 and G1

- **Scan replacement and stitching (WP-101/WP-102) are not in any reviewed
  branch.** `src/core/dft` has capture, scan-frame, scan-map, and DRC code, but
  no scan insertion or chain stitching. The Verilog importer still emits
  `Dff`/`Dlat`, not `ScanCell`; `--scan-map` refuses a netlist without scan
  cells.
- The grx930 netlist, Liberty set, scan-cell mapping, and scan specification
  (TBD-01/TBD-03) are not in the repository. G0 is GO-WITH-WAIVERS; WP-101 is
  not authorized; G0-D04 and G0-D05 remain open.
- Transition-delay ATPG, test compression, boundary scan/BSDL, and BIST repair
  and ATE vectors are absent. No grx930 run, G1 coverage report, or G1 evidence
  exists.

## 4. Effect on G1

`gmax` has improved: DRC and BIST now exist as component code on the current
feature branch, and STIL pattern export exists on a separate feature branch.
It still cannot close G1 or serve as a complete G1 tool route today:

- no single branch combines DRC, STIL export, and BIST;
- scan insertion/stitching and the grx930 inputs/authorizations are still
  missing;
- boundary scan, transition ATPG, BIST repair, and ATE vectors are still
  missing;
- the existing build is stale and no grx930 test or pattern exists.

- G1 remains **PAUSED** and is not closed. No route change is recorded.
- Using `gmax` as the G1 tool route would need a formal change to the signed
  Option A decision and completion of the missing work and inputs.
- No Synopsys request is confirmed delivered: the email to `info@synopsys.com`
  bounced, and the Contact Sales web form had one Submit click with no
  confirmation observed. See `G1_CORRESPONDENCE_LOG.md`.

## 5. Pause status

On 2026-12-30T18:27:42Z Gridworkz directed G1 to pause. On 2026-12-31 the
feature branches above were reviewed. The signed `G1_DECISION_MEMO.md`
(2026-12-30, Option A) keeps its historical `BLOCKED` wording; the current gate
state in `G1_status.txt` is `PAUSED`, and the pause supersedes that wording.
No Synopsys contact is to be made while G1 is paused. G1 stays open until
Gridworkz resumes it and signs real evidence.
