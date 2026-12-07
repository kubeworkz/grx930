# GRX930 Manufacturing Cost Estimate

*Based on the detailed **GRX930 Manufacturing Plan** (see `GRX930_manufacturing_plan.md`).* This document provides a high‑level cost breakdown for each major manufacturing step, covering both the **first‑silicon SKY130 shuttle (the September 2026 option)** and the **production‑grade TSMC N28 flow**.

---

**Status of this path (2026-12-06):** this estimate costs the September options
— a SKY130 ChipIgnite shuttle and a TSMC N28 production path — and those
figures stand as written. The path now in implementation is **GF180MCU on the
wafer.space 1×1 slot**, a single-core test chip whose G0 identity was signed on
2026-11-21; `asic_gf180mcu/wafer_space_status_onepager.md` carries its status
and remaining work. SKY130 exists as a flow (`c930/asic`, LibreLane 3) with no
submission, and N28 has no work in the tree. Nothing in sections 1–6 is a quote
for the GF180 path; section 7 costs it.

## 1. Overview of Cost Phases

| Phase | Description | Typical Lead‑time | Approx. Cost (USD) |
|------|-------------|------------------|-------------------|
| **RTL Freeze & Verification** | Final FPGA validation, regression test suite, power‑up bring‑up. | 1‑2 weeks | $0 (in‑house engineering effort) |
| **ASIC Synthesis (SKY130)** | Yosys + sky130_std_cell mapping, gate‑level simulation. | 1 week | $0 (open‑source tools) |
| **Physical Design (SKY130)** | OpenROAD floorplanning, placement, CTS, routing. | 1 week | $0 (open‑source) |
| **Sign‑off (SKY130)** | STA (OpenSTA), DRC/LVS (Magic/Netgen), IR‑drop, antenna checks. | 1 week | $0 (open‑source) |
| **Shuttle Tape‑out (SKY130)** | GDS generation, submission to Efabless ChipIgnite MPW. | 1 day | **$10 k** (≤16 mm² tier) |
| **Packaging & Test Board** | Custom QFN/BGA package, PCB with JTAG, UART, power rails. | 2‑3 weeks (parallel) | $500 – $2 k (package) + $1 k – $3 k (test board) |
| **Silicon Validation** | Wafer sort, probe, bring‑up, functional NPU GEMM sweep. | 2‑3 weeks (after fab) | $2 k – $5 k (characterization) |
| **Total First‑Silicon (SKY130, September 2026 option)** |  | ~20 weeks | **$13.5 k – $20 k** |
|---|---|---|---|
| **Production Path (TSMC N28) – MPW** | Same flow as SKY130 but using commercial EDA and a larger MPW shuttle. | 20‑30 weeks | **$50 k – $150 k** (shuttle) |
| **EDA License (TSMC)** | Synopsys Design Compiler / ICC2 (annual). | Ongoing | $100 k +/yr (cloud or on‑prem) |
| **SRAM Macro Generation** | ARM Artisan or OpenRAM (licensed). | – | $10 k – $50 k (if commercial) |
| **Packaging & Test (Production)** | BGA package, high‑speed board, automated test fixtures. | – | $2 k – $5 k per batch |
| **Full‑Mask Set (Volume Production)** | Mask cost for ~5 mm² die. | – | **~$1 M** (once) |
| **Per‑Die Cost (10 k units)** | Wafer cost + yield + packaging + test. | – | **$15 – $20** per part |

---

## 2. Detailed Cost Breakdown (SKY130 First Silicon, September 2026 option)

| Item | Cost Range | Comments |
|------|------------|----------|
| **ChipIgnite Shuttle (≤16 mm²)** | $10 000 | Fixed tier price, includes GDS, 20 working dies. |
| **Package (QFN 64‑pin)** | $500 – $2 000 | Depends on supplier, volume, and lead‑time. |
| **Test Board (prototype)** | $1 000 – $3 000 | Simple board with UART, JTAG, power regulator. |
| **Silicon Characterization** | $2 000 – $5 000 | Probe‑test, functional validation, NPU GEMM sweep. |
| **Engineering effort** | $0 (internal) | All tooling is open‑source; only staff time. |
| **Grand Total (first silicon, September 2026 option)** | **$13.5 k – $20 k** | Rough estimate; contingency ~20 %. |

---

## 3. Detailed Cost Breakdown (TSMC N28 Production Path, September option study)

| Item | Cost | Remarks |
|------|------|----------|
| **MPW Shuttle (28 nm)** | $50 k – $150 k | Depends on die size, metal layers, and foundry price‑break. |
| **Commercial EDA Licenses** | $100 k +/yr | Synopsys Design Compiler, ICC2; can be sourced via cloud credits. |
| **SRAM Macro Licenses** | $10 k – $50 k | ARM Artisan or similar; OpenRAM is free but may need support. |
| **Package (BGA‑168)** | $2 k – $5 k | High‑density package for production volumes. |
| **Test Fixtures & Automated Test** | $5 k – $10 k | JTAG, UART, high‑speed I/O, power measurement. |
| **Full Mask Set** | **≈ $1 M** | One‑time NRE for a 3‑5 mm² die. |
| **Per‑Die Cost (10 k units)** | $15 – $20 | Wafer cost (~$3 k per wafer, 500 dies, 80 % yield) + packaging & test. |
| **Grand Total (first N28 silicon — September option study)** | **$167 k – $215 k** | Includes shuttle, tooling, and initial packaging. |

---

## 4. Risk & Contingency

| Risk | Potential Cost Impact | Mitigation |
|------|----------------------|------------|
| **Shuttle rejection (DRC/LVS)** | Additional $5 k‑$10 k for re‑submission | Run full DRC/LVS locally before submission. |
| **EDA license overrun** | Extra $20 k‑$40 k per year | Use cloud‑based hourly licensing; cap usage. |
| **Mask set redesign** | $200 k‑$500 k (new mask) | Leverage SKY130 validation to avoid major redesign. |
| **Yield loss (TSMC)** | $0.5 M‑$1 M (extra masks) | Conservative floorplan, thorough DFT, adequate decap/tap cells. |

---

## 5. Quick Reference Table

| Phase | Lead‑time | Up‑front Cost | Ongoing Cost (per‑die) |
|------|-----------|----------------|------------------------|
| **SKY130 First Silicon (September 2026 option)** | ~20 weeks | $13.5 k – $20 k | N/A (prototype) |
| **TSMC N28 MPW** | ~30 weeks | $50 k – $150 k + EDA license | $15 – $20 per part |
| **TSMC N28 Production** | ~50 weeks total | $1 M mask set | $15 – $20 per part (volume) |

---

## 6. Next Steps

1. **Finish the GF180MCU test chip** — detailed routing to zero, then the precheck
   items the onepager lists (pad-mask offset, grid snap); the part already
   streams out from DEF + PDK. Status and remaining work:
   `asic_gf180mcu/wafer_space_status_onepager.md`.
2. **Resolve the slot** — the design is uploadable, but Run 3's full-size slots
   are sold out and Run 4 is undated, so upload when a run opens, keeping the
   chip-on-board option the layout already supports.
3. **Bring up and validate first silicon** — probe, UART console, GEMM sweep,
   with the results recorded; this is also what informs the vehicle decision.
4. **Keep the quad-core vehicle as its own supplier decision** — wafer.space
   cannot build it, so the foundry enquiry (GlobalFoundries or EUROPRACTICE)
   stays open; its line is in §7.
5. **Leave the SKY130 and N28 work as recorded option analysis** — the wrapper
   work and its 2-week estimate, the ChipIgnite submission and the post-silicon
   N28 MPW evaluation describe paths not currently taken. Their figures in §1–5
   stand unchanged.

---

## 7. Current path — GF180MCU on the wafer.space 1×1 slot

This is the cost line for the part in implementation (see the status block
above). It is not taken from the tables in §1–3; every figure is quoted from
`asic_gf180mcu/wafer_space_status_onepager.md`:

| Item | Figure | As recorded there |
|---|---|---|
| 1×1 slot (1,000 dies) | **$8,000** | "Budget unchanged: $8,000 for the 1×1 slot" |
| Chip-on-board | **$1,500** | Same line; the CoB markers are already instantiated in the layout |
| Foundry-shuttle die area, when the quad-core needs one | **€913/mm²**, EUROPRACTICE's published GF180MCU rate — **≈€151k** at the ~165 mm² an off-chip-memory quad-core implies | "EUROPRACTICE's GF180MCU shuttle at a published €913/mm²" and "≈€151k at EUROPRACTICE's published €913/mm²" |

**Why $8,000 and not $7,000.** Both are wafer.space 1×1 slot prices recorded in
the tree: `AREA_ANALYSIS.md:53-54` and `asic_gf180mcu/README.md:208-209` list
**$8,000 standard** and **$7,000 early bird** for the same slot, and
`gf180mcu_area_budget_review.md:35` quotes the early-bird tier — "$7,000 (Run 3)"
— because that is the window it was written in. The early-bird price belonged to
the Run 3 purchase window, which has closed, so the current budget line and this
table use the standard $8,000. The $7,000 stays correct as the dated record it
is; it is not a competing quote for the same slot.

Two limits belong with that line rather than in a footnote. The slot is **not
currently purchasable** — Run 3's full-size slots are sold out and Run 4 has no
published date — so $8,000 is the price of a slot, not of a date. And the
€913/mm² figure is a foundry-shuttle rate for a much larger die: wafer.space's
largest is this 1×1 slot (3.93 × 5.12 mm), which is why the quad-core vehicle is
its own supplier decision.

---

*All numbers are rough estimates derived from the manufacturing plan and public pricing data. Actual costs may vary based on foundry quotes, volume discounts, and engineering effort.*
