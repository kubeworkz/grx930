# GRX930 180 nm tapeout checklist — EARLY CONDITIONAL APPROVAL (OPEN CONDITIONS)

**Status:** EARLY CONDITIONAL APPROVAL — NOT A TAPEOUT RELEASE.
**Approval:** The Gridworkz signoff block records an early conditional approval
dated 2026-12-15. All open conditions below must close before tapeout release
or E3 entry.
**Checklist updated (UTC):** 2026-12-16
**Signoff authority:** Gridworkz
**Scope:** the 180 nm test chip submission to wafer.space GF180MCU, 1×1 slot
(3932 × 5122 µm), Path B wrapper `chip_top.gds`.

This checklist replaces the superseded `c930/asic_gf180mcu/wafer_space_checklist.md`
and the VOID `c930/asic_gf180mcu/wafer_space_submission/` package for the
current 180 nm part. A completed, signed checklist, together with the GDS
upload record, is the entry condition for E3 in `c930/asic_n7/e3_plan.md`
(branch `n7-emu`, commit `effe46f`).

## How to use this checklist

- Fill the artifact fields and tick each box only when its evidence exists and
  has been checked.
- Record the evidence path and SHA-256 for every item in the evidence index
  (section 5). A ticked box must point to an index row.
- Waivers need a number, rule ID, justification, owner signature, and foundry
  acceptance; list them in section 6.
- The Gridworkz signoff block in section 7 is an early conditional approval.
  It does not release tapeout. Close every open condition below before tapeout
  release and E3 entry.
- Do not sign for the frozen core-only GDS, the Path A shell, the template
  placeholder run, or the VOID September package.

## Status at 2026-12-16 (basis for the open conditions — not part of the signoff)

| Item | State |
|---|---|
| Final Path B wrapper GDS | Not built |
| Path B gates | B1 not passed (no-bar macro LVS compare in progress); B2–B6 not run |
| Full precheck | Not run on wrapper; core GDS stopped at stage 3; Path A passed stages 1–4 only |
| Package and upload | No package; GDS not uploaded |
| G0 | Frozen core input freeze signed; wrapper freeze not done |
| G1 | BLOCKED (missing DFT/ATPG tools) |
| G2 | FAILED (core run exit 125; no signed verdict) |
| G3 | BLOCKED (full-deck DRC not run) |
| G4 | RAN_REVIEW_REQUIRED (setup fails; power not run) |
| G5 | BLOCKED (no foundry approval claimed) |

## Open conditions (must close before tapeout release)

The Gridworkz signoff block is an early conditional approval only. These
conditions are open:

1. **Unticked requirement boxes.** All 28 boxes in sections 2–4 are unticked:
   - Section 2 (17 boxes): final GDS is from Path B; top cell, origin, dbu and
     bounding box; pad ring, seal ring and CoB cells; metal-stack shape check;
     Path B gate evidence record and B1–B6 sub-items (7 boxes); full 17-stage precheck; density;
     zero-area and antenna; KLayout DRC; Magic DRC count; precheck verdict.
   - Section 3 (5 boxes): package contents; package SHA-256 manifest; no VOID
     artifacts; upload done; upload record filled.
   - Section 4 (6 boxes): G0 wrapper freeze; G1; G2; G3; G4; G5.
2. **Missing hashes and fields.** The fill-in fields in section 1 are blank:
   final GDS path and SHA-256, die ID, build tag/commit, frozen core GDS hash,
   template and slot hash, wrapper input manifest hash, package manifest hash,
   and precheck verdict path and hash. Section 5 has no evidence paths or
   hashes. The upload table fields and waiver_ids are blank.
3. **Missing final GDS.** No Path B final wrapper `chip_top.gds` exists.
   `build/production/final/grx930_test_chip_final.gds` is the November frozen
   core artifact, not the submission GDS.
4. **Missing full precheck.** The final wrapper has not passed the full
   17-stage precheck with `--slot 1x1 --cob`. The frozen core stopped at stage
   3; the Path A wrapper passed only stages 1–4.
5. **Missing upload.** No submission package or package manifest exists, and
   the GDS is not uploaded. No uploader, UTC time, portal receipt, or uploaded
   hash is recorded.

## 1. Artifact identity (single source for hashes)

| Field | Value |
|---|---|
| Final GDS path | |
| Final GDS SHA-256 | |
| Top cell | `chip_top` |
| Die ID (8 characters) | |
| Die size | 3932 × 5122 µm (1×1 slot) |
| Database unit | 0.001 µm |
| Metal stack | 5LM (Metal1–Metal5; no Via5/MetalTop) |
| Build run tag / commit | |
| Frozen core GDS path and SHA-256 | |
| Template and slot file SHA-256 | |
| Wrapper input manifest SHA-256 | |
| Package manifest SHA-256 | |
| Precheck verdict JSON path and SHA-256 | |

## 2. Final GDS and precheck

- [ ] Final GDS is produced by the Path B wrapper flow, not the core-only GDS
      and not the VOID September package.
- [ ] One top cell named `chip_top`; origin at (0, 0); dbu 0.001; bounding box
      exactly (0, 0)–(3932, 5122) µm.
- [ ] Pad ring, seal ring (`GUARD_RING_MK`), and CoB cells are present at the
      template positions; pad openings match `mask_1x1.gds`.
- [ ] No Via5 (82/0), MetalTop (53/0), ESD (24/0) or fuse-window (96/0) shapes.
- [ ] Path B gate evidence is recorded for B1–B6:
  - [ ] B1 macro integrity: LVS match (or signed residual waiver), pins and
        boundary, macro DRC baseline.
  - [ ] B2 assembly geometry.
  - [ ] B3 routing of the 9 signal nets and power connection: LVS match, 0
        shorts/opens, 0 antenna, interface DRC clean, clock route within the
        40 ns period.
  - [ ] B4 fill: density and zero-area clean; LVS unchanged.
  - [ ] B5 full precheck.
  - [ ] B6 production gates.
- [ ] Full precheck was run on the final GDS with `--slot 1x1 --cob` and passed
      all 17 stages.
- [ ] Precheck density gates pass: DCF.1b COMP ≥ 25 %, PL.8 Poly2 ≥ 14 %, and
      all metal density bands pass.
- [ ] Precheck zero-area polygons = 0 and antenna = 0.
- [ ] Precheck KLayout DRC has 0 blocking violations. Record the total,
      including the advisory `*_OFFGRID` family if present:
      total ________ ; off-grid ________ ; blocking ________ .
- [ ] Magic DRC count is recorded as a warning metric: ________ .
- [ ] Precheck verdict was read with `tools/precheck_verdict.py` and returns
      pass (exit 0).

## 3. Submission package and upload

- [ ] Package contains the final GDS, gate-level netlist/CDL, SPEF, DRC and LVS
      reports, precheck log and verdict JSON, README, and pin/pad map.
- [ ] Package contains a SHA-256 manifest covering every file.
- [ ] Package contains no VOID September artifacts and no placeholder template
      core.
- [ ] GDS and package were uploaded to the wafer.space portal.
- [ ] Upload date/time (UTC), portal receipt or confirmation ID, and uploader
      are recorded.

| Upload field | Value |
|---|---|
| Uploaded by | |
| Uploaded UTC | |
| Portal receipt / confirmation ID | |
| Uploaded file / package SHA-256 | |

## 4. Production gates

- [ ] G0: wrapper input freeze signed with the matching manifest hash, or the
      G0 record updated for the wrapper; status and signoff hashes recorded.
- [ ] G1: DFT/ATPG status recorded. Either close it or record a numbered,
      justified, owner-signed waiver with foundry acceptance.
- [ ] G2: full-chip LVS passed on the wrapper; report and owner signoff
      recorded.
- [ ] G3: full-deck DRC passed on the assembled die; report and owner signoff
      recorded, or every residual is covered by a numbered, justified,
      owner-signed waiver with foundry acceptance.
- [ ] G4: STA, power, IR and EM evidence recorded. Any setup or hold failure is
      either closed or covered by a numbered, justified, owner-signed waiver
      with foundry acceptance.
- [ ] G5: foundry submission/review evidence recorded and signed.

## 5. Evidence index

Fill one row per evidence file (add rows as needed). Use a hash of the file at
the submitted revision.

| Item | Evidence path | SHA-256 |
|---|---|---|
| Final wrapper GDS | | |
| Full precheck log | | |
| Precheck verdict JSON | | |
| Path B B1 macro record and reports | | |
| Path B B2 assembly evidence | | |
| Path B B3 route, LVS, antenna and STA evidence | | |
| Path B B4 fill and density evidence | | |
| Path B B5 full precheck | | |
| Path B B6 production gates | | |
| G0 wrapper freeze and signoff | | |
| G1 DFT record or waiver | | |
| G2 LVS report and signoff | | |
| G3 DRC report and signoff | | |
| G4 STA, power and IR report | | |
| G5 foundry review record | | |
| Submission package manifest | | |
| Upload receipt / confirmation | | |

## 6. Waivers and open exceptions

List every waiver; write "None" if there are none. A waiver without a number,
owner signature and foundry acceptance does not count.

| Waiver ID | Rule ID / scope | Justification | Owner | Signed UTC | Foundry acceptance |
|---|---|---|---|---|---|
| | | | | | |

## 7. Gridworkz signoff (early conditional approval)

The block below records the Gridworkz early conditional approval dated
2026-12-15. It is not a tapeout release. Close every open condition above and
complete the hashes in section 1 before tapeout submission.

- Decision: [x] APPROVED FOR TAPEOUT   [ ] NOT APPROVED
- signed_by: _Gridworkz____________________________
- title: _Founder__________________________________
- signed_utc: ___December 15, 2026_________________
- waiver_ids: _____________________________________

This approval stays conditional until the hashes in section 1 and the evidence
index are complete; do not edit those hashes after they are recorded for final
signoff.
