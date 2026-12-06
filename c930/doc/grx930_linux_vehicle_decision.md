# Should GRX930 build a custom Linux-capable SoC?

**Status:** decision memo — a challenge to `grx930_linux_capability_plan.md`, not
a gate record. Modifies no G0/G1/G2 record and authorises no spend.

## 1. The challenge in one paragraph

The plan as written commits €420k–€1.10M and 13–19 months to put Linux on a
custom die. But the company's own foundry filing says the target volume is
**"MPW Run — 1–2 designs per year", with Engineering Run and Volume Production
left unticked and wafers-per-year `n/a`**, and the end user is **"Gridworkz and
its development partners, on evaluation boards"** (`nda_pack/fill_pack.py`,
`nda_pack/README.md`). A non-recurring-cost-heavy custom SoC is the wrong shape
for an evaluation product. Worse, the plan silently assumes "Linux compatible"
means "boots Linux on the RISC-V core", when the product may only need the
accelerator to *work under* Linux — which the existing chip already nearly does
through its MMIO interface.

## 2. What "Linux compatible" can mean — pick one

| # | Meaning | What it requires |
|---|---|---|
| **1** | The chip/board is an accelerator **inside** a Linux host | A kernel driver + the existing MMIO/DMA interface. **No silicon change at all.** |
| **2** | A **board** boots Linux and exposes the NPU | MMU + S-mode + boot + a board. No custom die required. |
| **3** | The **die** boots Linux | MMU + S-mode + DRAM controller/PHY + new pad ring + backend + tapeout |

The plan jumped to (3). Nothing in the record establishes that (3) is the
requirement. Option (1) is the cheapest thing that can be true this quarter, and
the repo already has the driver-side plan: `c930_architecture.md` §10 describes
the `grxcp` backend, register access patterns, and DMA address translation
against the NPU's physical DDR window.

## 3. Four routes compared

Costs are engineering estimates at an assumed €10k–€13k/PM; NRE uses the repo's
recorded figures (€913/mm² EUROPRACTICE; $8k + $1.5k wafer.space 1×1; €100k–€250k
private run). Vendor core prices are not public and are not guessed here.

| | **A. Driver only** (v1 chip or FPGA as accelerator) | **B. FPGA product** (Linux on fabric) | **C. Licensed core + custom SoC** | **D. Custom core + custom SoC** (current plan) |
|---|---|---|---|---|
| **Engineering** | 6–8 PM ≈ **€60k–€105k** (scoped in `grx930_route_a_driver_scope.md`; the earlier 3–5 PM figure assumed a userspace shim only) | 19–29 PM ≈ **€190k–€380k** | 31–48 PM + licence | 38–58 PM ≈ **€380k–€750k** |
| **Licence** | none | Vivado (held) | CVA6 €0, or commercial core **six figures + royalty** | none |
| **NRE** | €0 (v1 already budgeted at $8k + $1.5k) | new board **€30k–€80k** | €27k–€55k die + €10k–€30k board | €27k–€55k die + €10k–€30k board (+€100k–€250k if private run) |
| **Time to first deliverable** | **2–4 months** | **6–9 months** | 10–16 months | 12–18 months |
| **Delivers** | NPU acceleration under Linux, on today's hardware | A board that boots Linux + NPU, reconfigurable | Silicon with Linux | Silicon with Linux, full control |
| **Unit cost** | v1 board/part (cheap) | **€1.5k–€4k** (Kintex-class board) | ~€10–€20 die + board | ~€10–€20 die + board |
| **Re-spin cost** | €0 | €0 (bitstream) | €27k–€250k | €27k–€250k |
| **Risk** | Low | Low–medium | Medium–high (integration + PHY) | **High (DRAM PHY, new pad ring)** |

## 4. Three constraints the plan glossed over

1. **The FPGA does not have room.** The current SoC is **120,013 LUTs of
   134,600 = 89.16 %** on the xc7a200tsbg484-1 (latest SBG484 report; the
   earlier FBG484 build, `xc7a200tfbg484-1`, was 125,735 LUTs / 93.97 %).
   Adding an MMU, full S-mode, a PLIC
   and a 16550 UART (~7–14k LUTs) lands at 94–100 %. The Linux-capable variant needs a
   **Kintex-7/Alveo-class device or a trimmed NPU** — which is why route B costs
   a board, not a bitstream.
2. **On-chip memory is impossible.** `sram512x8m8wm1` is **0.2094 mm² for 512 B**;
   1 MB would be ~429 mm². Routes C and D *must* carry a DRAM PHY, and GF180MCU
   has none. This is the single largest technical risk and it is not retired by
   licensing a CPU.
3. **No F/D.** RV64IMAC with soft float means musl/soft-float userland, not a
   stock distro. Any "Linux compatible" claim has to be scoped accordingly, or
   F/D becomes another work package.

## 5. Break-even

With the stated volume (evaluation boards, 1–2 MPW designs a year), the
comparison is dominated by NRE, not unit cost:

- Route D at 100 units: ≈ €420k–€750k engineering + ~€1.5k silicon ≈ **€700k**.
- Route B at 100 units: ≈ €250k engineering + 100 × €2.5k ≈ **€500k**.
- Crossover sits somewhere in the **few hundred to a few thousand units**,
  depending on which FPGA board is the alternative. The repo's own TSMC analysis
  puts MPW-vs-full-mask break-even at 50,000 units and $1,010/die at 1k units —
  the same shape: silicon only pays at volume.

**Nothing in the record shows that volume.** Until it does, route D is spending
a million euros to avoid a €2,500 board.

## 6. Verdict on the plan

| Element | Verdict |
|---|---|
| Gap analysis (MMU, S-mode, DRAM, boot) | **Keep.** Accurate and useful in every route. |
| Phase 0 (FPGA Linux bring-up) | **Keep, but re-purpose.** It is the software-risk retirement step for routes B, C and D alike. |
| Definition (§1: BusyBox, UART, no storage) | **Keep.** It is the right scope discipline. |
| Step to a **custom die** | **Drop as the default.** Make it contingent on a named volume commitment. |
| Licensing a commercial core | **Drop for now.** Six figures buys ~2 months against a €380k+ program; CVA6 is the only licence worth considering, and only if schedule binds. |
| Cost envelope | **Adjust.** It understates the board, package and DRAM bring-up and omits the FPGA alternative entirely. |

## 7. Recommendation: ADJUST

Do not keep the plan as written, and do not drop the work. Re-sequence it behind
two questions that cost nothing to answer:

1. **Does any customer need Linux *on* the device, or a Linux *driver* for it?**
   If the answer is "driver", cancel routes C/D and fund route A now (€60k–€105k,
   8–12 weeks). That is the highest-value move available and it does not touch
   the frozen netlist.
2. **If on-chip Linux is real, is there a volume commitment above ~1,000 units?**
   If no, route B (FPGA board) *is* the product. If yes, route D returns — with
   the DRAM PHY and pad ring as explicit, separately funded risks.

**Sequencing that survives either answer:**

| Step | Cost | Why |
|---|---|---|
| 0. Answer the two questions above | €0, 2–4 weeks | Decides everything downstream |
| 1. Route A driver + Linux host integration | €60k–€105k | Ships value now; also the fallback if silicon slips |
| 2. Phase 0 Linux bring-up on the Nexys Video | €40k–€80k | Retires the boot-platform, UART-load and DDR3 risk; not RV64 or Sv39 |
| 3. v1 tapeout (already budgeted) | $8k + $1.5k | Proves the flow and the DFT path regardless |
| 4. Route B productisation **or** route D silicon | decision-gated | Only after 1–3 produce evidence |

## 8. What would change this answer

- A design win or LOI with a volume above ~1,000 units → route D becomes rational.
- A customer requirement for a standalone Linux node (no host) → route B.
- A hard schedule ("Linux demo in 6 months") → route B; CVA6 only if the CPU
  work is the critical path.
- A DRAM-PHY IP available and proven on GF180MCU → route D's largest risk drops;
  re-cost it.
- Evidence that the NPU's value is only realised with a Linux software stack on
  the same die → route D, but budget the software, not just the silicon.

## 9. What I would not do before Phase 0

- Do not license a commercial core, order a shuttle, or start MMU RTL.
- Do not re-sign G0 or edit any gate record on the strength of the plan.
- Do not tell a customer, foundry or questionnaire that the current part is
  Linux-capable.
