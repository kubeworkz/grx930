# GRX930 Linux-capability plan

**Status:** scoping plan — **UNDER REVIEW, not approved.**
`grx930_linux_vehicle_decision.md` challenges this plan as a whole: whether a
custom Linux-capable SoC is the right vehicle at the volumes on record. Read it
before funding Phase 0.

Not a gate record. Does not modify G0, G1 or G2, does not authorize an LVS run,
and does not change RTL.

**Companion:** `grx930_linux_capability_gap.md` (the evidence for each gap).

## 1. What "Linux compatible" has to mean

A definition is required before anything is sized, because "runs Linux" ranges
from a boot log to a distro. This plan targets the smallest defensible claim:

> **Boot Linux 6.x in S-mode to a BusyBox userspace in U-mode on the chip,
> with an MMU, PMP entries that admit S/U access, `fence`/`fence.i` decode,
> and a console on the existing UART.**

Explicitly **out** of this scope: networking, storage (eMMC/SD), SMP, GPU,
framebuffer, distro userland, F/D floating point, and any performance target.
Those are follow-ons, not part of "compatible".
Where each one currently stands: `grx930_linux_followon_status.md`.

## 2. Why the memory decision drives everything

The PDK's only 5 V SRAM macro, `gf180mcu_fd_ip_sram__sram512x8m8wm1`, is
**431.86 × 484.88 µm = 0.2094 mm² for 512 B**. One megabyte is therefore
~2,048 macros ≈ **429 mm²** — twenty-one times the whole current die. A 1×1
wafer.space slot holds **40 KB** of that macro (80 blocks).

So Linux on this process **must** have off-chip DRAM. That single fact:

- rules out the 1×1 slot (20.12 mm², 40 KB SRAM budget, fixed 74-opening pad
  ring with no DRAM pins), and therefore wafer.space;
- moves the part to a foundry shuttle (EUROPRACTICE publishes €913/mm²), with
  a **custom pad ring** carrying a DRAM bus;
- puts a **DRAM controller and PHY** on the critical path — GF180MCU ships no
  DDR PHY.

## 3. Target architecture

| Block | Choice | Rationale |
|---|---|---|
| CPU | Existing RV64IMAC core **plus MMU, PMP, U-mode and full S-mode** | Keeps the validated pipeline, caches, AMO/LR/SC and the whole existing verification suite |
| MMU | Sv39 page-table walker, `satp`, `sfence.vma`; TLB deferred | A walker-only MMU boots Linux; the TLB is a performance item |
| Fence | `fence`/`fence.i` decode and I-cache maintenance | Both trap today; Linux issues `fence` on every barrier |
| PMP | `pmpcfg`/`pmpaddr` CSRs, S/U checks | With no matching entry every S/U access fails, so an MMU alone is not enough |
| Privilege | U-mode, `sret` with `sstatus.SPP`, delegation, S interrupts, `sscratch`/`stval`, CSR privilege gate | `sret` is already wired; U-mode and the S/U return are not |
| Timer | CLINT, or Sstc `stimecmp` + `stimecmph` | `stimecmp` already drives `ip_stip`; the high half and machine timer are missing |
| Interrupts | PLIC (or a spec-compliant APLIC) | The kernel has drivers; the current `c930_aplic.sv` layout is custom |
| Console | 16550-compatible register map | Lets the stock 8250 driver bind; the current map will not |
| Memory | **SDR SDRAM, 16-bit, 64 MB**, custom controller | A single-data-rate PHY at 180 nm is achievable; DDR is not a first-silicon risk worth taking |
| Boot | 8–16 KB ROM + OpenSBI + device tree; kernel/initramfs loaded over UART into DRAM | 1 KB is not enough for firmware |
| Clock | 40 ns (25 MHz) initially | Data paths already close at 40 ns; higher needs a re-floorplan |

**Alternatives considered.** HyperRAM/PSRAM instead of SDR SDRAM: simpler PHY,
but no upstream RISC-V memory driver and a smaller ecosystem — keep as a
fallback if the SDR PHY stalls. Replacing the core with a Linux-capable open
core (CVA6): buys MMU/S-mode for free but replaces the microarchitecture and
invalidates the existing core verification — the schedule fallback, not the
plan.

## 4. Work breakdown

Week figures convert at 4.33 weeks per person-month.

| # | Work package | Person-months | Risk |
|---|---|---|---|
| 1 | MMU: Sv39 walker, `satp`, `sfence.vma`, access faults | 5–7 | Medium |
| 2 | ISA completion: `fence`/`fence.i` decode + I-cache, PMP, `mcounteren`/`SUM`, `stimecmph` | 1.2–1.6 | Low |
| 3 | U-mode: S/U privilege state and the `sstatus.SPP` return | 0.5 | Medium |
| 4 | S-mode completion: delegation programming, S interrupts, CSR privilege gate | 1–2 | Low |
| 5 | CLINT/Sstc timer + PLIC (or APLIC compliance) | 2–3 | Low |
| 6 | 16550-compatible UART register map | 1 | Low |
| 7 | SDR SDRAM controller + custom pad ring/PHY | 6–10 | **High** |
| 8 | Phase 0: **RV32** boot-flow bring-up on the Nexys Video from its 512 MiB DDR3 at 800 MT/s | 4–6 | Medium — retires the RV32 boot-platform/DDR flow risk; not RV64 or Sv39 |
| 9 | OpenSBI port, device tree, kernel config, initramfs | 4–6 | Medium |
| 10 | Verification: MMU/S/U-mode unit + co-sim, Linux boot regression, existing suites | 6–10 | Medium |
| 11 | Backend on the new die: synthesis, PnR, STA, DFT rerun, LVS, DRC | 8–12 | Medium |
| | **Total** | **≈38.7–59.1 PM** | |

**Newly found gaps.** The five gaps added after the first cut — `fence`/
`fence.i` decode and I-cache maintenance (1 week), PMP CSRs and S/U checks
(2–3 weeks), U-mode (2.2 weeks), `mcounteren`/`SUM`/`UXL` (1–2 weeks)
and the `stimecmph` high half (1 week) — are packages 2 and 3:
**1.7–2.1 PM**. The table's rows total **38.7–59.1 PM**.

**Phase 0 (work package 8) is scoped in** `phase0_linux_bringup_scope.md` —
the board and MIG parameters, the stock core choice, the BootBox UART load path
and the exact B1–B7 exit criterion.

At 4–5 engineers that is **7.7–14.8 months** (9.7–14.8 with 4,
7.7–11.8 with 5), with the DRAM PHY and backend as the variance.

**Phase 0 is RV32, not RV64, on purpose.** Its B2 log line contains `rv32`.
It transfers the boot-flow evidence only: the one-command cold-boot harness,
UART load into DRAM, OpenSBI → kernel → initramfs → BusyBox handoff, DDR3/MIG
setup/leveling, 64 MiB integrity test, repeatability and log retention. It does
**not** prove RV64/Sv39, the 64-bit kernel or C930 PMP/U-mode. The RV64
software baseline is a QEMU virt boot with the pinned OpenSBI/kernel/initramfs
in Phase 1; the exact versions, command and pass condition are in
`rv64_qemu_virt_baseline.md`. C930 RV64 co-sim is compared with that baseline,
not with the RV32 Phase 0 log.

## 5. Area and die

Measured density on this design is ~28.6k cells/mm². Rough additions:

| Item | Estimate |
|---|---|
| MMU + S/U-mode + PMP + fence decode, TLB-less | 2–4 mm² |
| CLINT/PLIC/UART | < 1 mm² |
| SDR controller (logic) | 1–1.5 mm² |
| Pad ring with DRAM bus (~40–50 signals) | new ring; the template's 74 openings are not enough |
| Current core + NPU + caches | 12.93 mm² |

A **30–40 mm² die** is the planning assumption. At EUROPRACTICE's published
€913/mm² that is **≈€27k–€37k** for the die area alone, before package, board
and assembly.

## 6. Schedule

| Phase | Duration | Exit criterion |
|---|---|---|
| 0. Software-first | 2–3 months | Linux boots to BusyBox on the Nexys Video from its 512 MiB DDR3 at 800 MT/s |
| 1. MMU + S/U-mode RTL | 4–5 months | Sv39 walker passes unit tests; S-mode traps delegate correctly |
| 2. Peripherals + DRAM controller | 3–5 months | SDR controller passes a memory test at 25 MHz in simulation |
| 3. Backend | 3–4 months | Clean PnR, STA at 40 ns, DFT and LVS evidence |
| 4. Silicon + bring-up | 4–6 months after shuttle | Linux prompt on the chip |

Run back to back, the five phases sum to **16–23 months**; the 3–4 months
of overlap in phases 0–3 leave the **13–19 month** window. At 4 engineers
the 38.7–59.1 PM is **9.7–14.8 months** of engineering, so with a
**3.4–4.1 month** shuttle wait (inside §9's +3–6) the total is
**13–19 months**. At 5 engineers the engineering is **7.7–11.8 months**,
giving **11.1–16 months** in total.

## 7. Cost envelope

| Item | Range | Basis |
|---|---|---|
| Engineering | 38.7–59.1 PM × €10k–€13k/PM = **€387k–€768k** | Loaded-cost assumption — **finance must replace this rate** |
| Die / shuttle | **€27k–€55k** | €913/mm² at 30–40 mm² (EUROPRACTICE), or a GF quote |
| Package, board, DRAM, assembly | **€10k–€30k** | New board: the current vehicle has no DRAM |
| NRE (masks if private run) | **€100k–€250k** | Recorded private-run range; shuttle avoids it |
| **Planning envelope** | **≈€420k–€1.10M** | Excludes EDA licences already held |

The engineering dominates. If that envelope is not available, the honest
alternative is a Linux-capable *FPGA* product (Phase 0 alone, ~€40k–€80k) —
which is a real option and needs a business decision, not an engineering one.

## 8. Impact on the gates and documents

- **G0:** void for this part. New netlist, CDL, GDS and SPEF ⇒ new manifest and
  a **re-sign by the authorized Gridworkz signatory**. This plan does not and
  cannot re-sign it.
- **G1:** TestMAX scope unchanged; every artifact regenerated on the new
  netlist. The entitlement request can proceed now — it is not wasted — but the
  scan campaign must not start against the frozen v1 netlist.
- **G2:** LVS repeats on the new layout; the prior 772/770 residual stays open.
- **Documents to re-run when the new part exists:** manufacturing plan, area
  and cost estimates, wafer.space/GF submissions, customer questionnaire, and
  the `wafer_space_submission/` package (already VOID).

## 9. Risks

| Risk | Impact | Mitigation |
|---|---|---|
| SDR PHY at 180 nm does not close | Blocks first silicon | Prototype on the FPGA first; HyperRAM fallback; buy a known-good controller IP |
| Scope creep to "full distro" | Doubles the program | The §1 definition is the contract |
| Shuttle cadence | +3–6 months | Phase 0–3 run regardless of the slot |
| Backend at 30–40 mm² on 5LM | Routing/STA pain | Floorplan early; the current 1×1 flow already proves the toolchain |
| Linux bring-up on new silicon | Schedule slip after tapeout | RV32 boot flow in Phase 0 plus an RV64 QEMU baseline in Phase 1; neither is a C930 RV64 boot. JTAG/UART debug path designed in |
| DFT rerun on a bigger part | G1 delay | Same TestMAX method; size the entitlement for the larger chain count |

## 10. Decisions requested

1. **Approve the §1 definition** (an S-mode kernel booting BusyBox in U-mode,
   UART console, no networking or storage) as the meaning of "Linux compatible".
2. **Choose the vehicle:** a Linux-capable v2 alongside the current v1 test
   chip (recommended), or fold Linux into v1 and move the shuttle date.
3. **Approve Phase 0 only** (RV32 boot-flow proxy, 2–3 months, ~€40k–€80k) so
   the boot-platform and DDR-flow risk is retired before committing to silicon
   spend; it does not retire RV64/Sv39.
4. **Name the owners:** CPU/MMU lead, DRAM/PHY lead, software/boot lead. All
   three are currently unassigned, as is the DFT lead G1 already needs.
