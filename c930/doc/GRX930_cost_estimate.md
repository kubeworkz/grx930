# GRX930 Manufacturing Cost Estimate

*Based on the detailed **GRX930 Manufacturing Plan** (see `GRX930_manufacturing_plan.md`).* This document provides a high‑level cost breakdown for each major manufacturing step, covering both the **first‑silicon SKY130 shuttle** and the **production‑grade TSMC N28 flow**.

---

**Status of this path (2026-12-06):** this estimate costs the September options
— a SKY130 ChipIgnite shuttle and a TSMC N28 production path — and those
figures stand as written. The path now in implementation is **GF180MCU on the
wafer.space 1×1 slot**, a single-core test chip whose G0 identity was signed on
2026-11-21; `asic_gf180mcu/wafer_space_status_onepager.md` carries its status
and remaining work. SKY130 exists as a flow (`c930/asic`, LibreLane 3) with no
submission, and N28 has no work in the tree. Nothing below is a quote for the
GF180 path.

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
| **Total First‑Silicon (SKY130)** |  | ~20 weeks | **$13.5 k – $20 k** |
|---|---|---|---|
| **Production Path (TSMC N28) – MPW** | Same flow as SKY130 but using commercial EDA and a larger MPW shuttle. | 20‑30 weeks | **$50 k – $150 k** (shuttle) |
| **EDA License (TSMC)** | Synopsys Design Compiler / ICC2 (annual). | Ongoing | $100 k +/yr (cloud or on‑prem) |
| **SRAM Macro Generation** | ARM Artisan or OpenRAM (licensed). | – | $10 k – $50 k (if commercial) |
| **Packaging & Test (Production)** | BGA package, high‑speed board, automated test fixtures. | – | $2 k – $5 k per batch |
| **Full‑Mask Set (Volume Production)** | Mask cost for ~5 mm² die. | – | **~$1 M** (once) |
| **Per‑Die Cost (10 k units)** | Wafer cost + yield + packaging + test. | – | **$15 – $20** per part |

---

## 2. Detailed Cost Breakdown (SKY130 First Silicon)

| Item | Cost Range | Comments |
|------|------------|----------|
| **ChipIgnite Shuttle (≤16 mm²)** | $10 000 | Fixed tier price, includes GDS, 20 working dies. |
| **Package (QFN 64‑pin)** | $500 – $2 000 | Depends on supplier, volume, and lead‑time. |
| **Test Board (prototype)** | $1 000 – $3 000 | Simple board with UART, JTAG, power regulator. |
| **Silicon Characterization** | $2 000 – $5 000 | Probe‑test, functional validation, NPU GEMM sweep. |
| **Engineering effort** | $0 (internal) | All tooling is open‑source; only staff time. |
| **Grand Total (first silicon)** | **$13.5 k – $20 k** | Rough estimate; contingency ~20 %. |

---

## 3. Detailed Cost Breakdown (TSMC N28 Production Path)

| Item | Cost | Remarks |
|------|------|----------|
| **MPW Shuttle (28 nm)** | $50 k – $150 k | Depends on die size, metal layers, and foundry price‑break. |
| **Commercial EDA Licenses** | $100 k +/yr | Synopsys Design Compiler, ICC2; can be sourced via cloud credits. |
| **SRAM Macro Licenses** | $10 k – $50 k | ARM Artisan or similar; OpenRAM is free but may need support. |
| **Package (BGA‑168)** | $2 k – $5 k | High‑density package for production volumes. |
| **Test Fixtures & Automated Test** | $5 k – $10 k | JTAG, UART, high‑speed I/O, power measurement. |
| **Full Mask Set** | **≈ $1 M** | One‑time NRE for a 3‑5 mm² die. |
| **Per‑Die Cost (10 k units)** | $15 – $20 | Wafer cost (~$3 k per wafer, 500 dies, 80 % yield) + packaging & test. |
| **Grand Total (first N28 silicon)** | **$167 k – $215 k** | Includes shuttle, tooling, and initial packaging. |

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
| **SKY130 First Silicon** | ~20 weeks | $13.5 k – $20 k | N/A (prototype) |
| **TSMC N28 MPW** | ~30 weeks | $50 k – $150 k + EDA license | $15 – $20 per part |
| **TSMC N28 Production** | ~50 weeks total | $1 M mask set | $15 – $20 per part (volume) |

---

## 6. Next Steps

1. **Finalize the SKY130 RTL‑to‑ASIC wrapper** (replace BRAM/DSP primitives, add pad ring). Estimated 2 weeks of engineering effort.
2. **Run the open‑source synthesis & P&R flow** to generate the GDS for ChipIgnite submission.
3. **Design the prototype test board** (package, UART, JTAG, power). Parallel with step 2.
4. **Submit to ChipIgnite** and order the package & board.
5. Once silicon is validated, **evaluate the TSMC N28 MPW** cost versus projected volume and decide on the production path.

---

*All numbers are rough estimates derived from the manufacturing plan and public pricing data. Actual costs may vary based on foundry quotes, volume discounts, and engineering effort.*
