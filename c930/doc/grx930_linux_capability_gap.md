# GRX930 Linux-capability gap

**Status:** requirements impact note. Not a gate record. Does not modify G0, G1
or G2, and does not authorize any LVS run.

**Trigger:** the product requirement now includes running Linux on the chip.
The current GRX930 test chip cannot do that, and cannot be made to do it by
software. This note records what is missing, what adding it costs, and what it
does to the gates already signed.

**Sizing and options:** `grx930_linux_capability_plan.md` (work breakdown,
area, schedule, cost envelope, decisions requested).

## 1. Bottom line

The frozen part is a machine-mode bare-metal SoC. Linux/RISC-V requires an MMU
with paging, `fence`/`fence.i` decode, PMP entries that permit S-mode
access, and a U-mode to run userland; there is neither, and no amount of
firmware substitutes for them. The requirement therefore forces a **new
netlist** — which voids the design identity that `G0_signoff.txt` signed on
2026-11-21, re-opens G1 on a new netlist, and requires G2 LVS to be repeated.

## 2. Evidence

| Capability | State in the repo | Consequence |
|---|---|---|
| MMU / Sv39 paging | `riscv_core_csr_unit.sv` declares `satp` with `//to be done`; no walker, TLB, PTE or `sfence.vma` anywhere in the core | **Hard blocker.** RISC-V Linux has no MMU-less variant. |
| Supervisor mode | `sstatus`/`sie`/`sip`/`stvec`/`sscratch`/`sepc`/`scause`/`stval` decode (`riscv_core_top.sv:1324-1332`); `sret` is decoded (`riscv_core_csr_control_signals.sv:14`) and wired into the core (`.i_csr_unit_sret`, `riscv_core_top.sv:1928`) | S-mode traps and returns work. The `//not connected yet` port comment (`riscv_core_csr_unit.sv:117`) is stale. |
| U-mode | `current_mode` has only `m_mode`/`s_mode` (`riscv_core_csr_unit.sv:62-63`, `:170`); `sret` sets `current_mode = s_mode` regardless of `sstatus.SPP` (`:1009`) | **Hard blocker** for the plan's BusyBox userspace: userland needs U-mode and an S→U return. |
| Trap delegation | `medeleg`/`mideleg` are consumed by the trap paths (`mideleg[9]`/`[5]`, `medeleg[2]`/`[0]`/`[3]`/`[7]`/`[5]`, `riscv_core_csr_unit.sv:488-767`), but both reset to zero (`:839`) and no firmware sets them | OpenSBI must program them; until then S-mode faults trap to M-mode. |
| Timer | `stimecmp` at `0x14d` exists and drives `ip_stip` (`riscv_core_csr_unit.sv:944`, `:991`), and `mtimecmp` is a custom CSR at `0xbbf`; no `stimecmph` (`0x15d`) and no CLINT | Sstc is partly present; the RV64 kernel writes the 64-bit CSR, and there is no standard machine timer. |
| `fence` / `fence.i` | The decoder has no `7'b0001111` case (`riscv_core_main_decoder.sv:61-130`), and the illegal logic defaults to illegal (`:288-310`) | **Hard blocker.** Both `fence` and `fence.i` trap; Linux issues `fence` on every barrier and `fence.i` on code changes. |
| PMP | No `pmpcfg`/`pmpaddr` CSRs and no PMP check anywhere in `rv64imac/RTL` | **Hard blocker.** With no matching entry, every S/U access fails, so an MMU alone will not let S-mode run. |
| Counter enables | No `mcounteren`/`scounteren` | S-mode `rdtime`/`rdcycle`/`rdinstret` trap; the kernel's clocksource path depends on SBI emulation. |
| `sstatus` fields | No `SUM`/`MXR`/`UXL`/`SXL` (no match in `riscv_core_csr_unit.sv`) | Once U-mode exists, the kernel cannot touch user pages without `SUM`, which breaks `copy_from_user`. |
| CSR privilege | The CSR address decode has no privilege gate (`riscv_core_top.sv:1309-1333`) | S-mode can read/write M-mode CSRs; not a boot blocker, but feature probing sees the wrong state. |
| Interrupt controller | `c930_aplic.sv`, custom register layout | Kernel needs a PLIC or a spec-compliant APLIC driver; this IP is neither. |
| Console UART | `c930_uart.sv` is "16550-compatible" in intent only: registers are `0x00 TX_DATA`, `0x04 RX_DATA`, `0x08 STATUS`, `0x0C CTRL`, `0x10 IRQ_EN` | The Linux 8250 driver will not bind; needs a compatible register map or a new driver. |
| Memory | Simulation maps 60 KB (`link_sim.ld`, `LENGTH = 60K`); the TB decodes 64 KB of DDR (`0x0000_0000-0x0000_FFFF`); the synth stub is 512 bytes; `linker.ld`'s 16 MB `KERNEL` segment has no memory behind it | Linux wants tens of MB minimum. |
| DRAM | No DDR pins on `c930_soc_top`: the ports are clock/reset, UART, two NPU status bundles and the TB write/read port (`rtl/c930_soc_top.sv:73-99`). DDR3 is an FPGA-side MIG wrapper; the GF180 netlist has only `gf180mcu_fd_sc_mcu7t5v0__*` cells | Needs a controller **and a PHY**, plus new pads. GF180MCU ships no DDR PHY. |
| Boot | 1 KB boot ROM; `sw/start.S` is a bare-metal entry (`sp = 0x8000; j main`) | No room for firmware; needs an SBI + a load path (SD/UART/SPI) for kernel + initramfs. |
| Atomics | A extension present (AMO/LR/SC) | ✅ Already sufficient. |
| ISA | RV64IMAC, no F/D | ✅ Workable with a soft-float userland; full distros want F/D. |

Where the eight follow-ons (networking, storage, SMP, GPU, framebuffer, F/D,
distro userland, performance targets) currently stand:
`grx930_linux_followon_status.md`.

## 3. Work packages

Week figures convert at 4.33 weeks per person-month.

| # | Package | Rough effort | Risk |
|---|---|---|---|
| 1 | MMU: Sv39 walker, `satp`, `sfence.vma`, TLB (or walker with cache) | 21.7–30.3 weeks + verification | Medium — well-understood, but invasive to the pipeline |
| 2 | S-mode completion: U-mode with an `sstatus.SPP` return, delegation programming, S interrupts, CSR privilege gate | 6.5–11 weeks | Low–medium; `sret` is already wired |
| 3 | Timer + interrupt controller compliance (CLINT or Sstc; PLIC/APLIC per spec) | 8.7–13 weeks | Low |
| 4 | UART register map or kernel driver | 4.3 weeks | Low |
| 5 | DRAM controller + PHY + pads on GF180MCU | 26–43 weeks | **High** — no PDK PHY; custom PHY at 180 nm is the schedule risk |
| 6 | Boot path, OpenSBI port, device tree, kernel config, rootfs | 17.3–26 weeks | Medium |
| 7 | Integration and silicon bring-up planning | 6–10 weeks | Medium |
| 8 | `fence`/`fence.i` decode and I-cache maintenance | 1 week | Low |
| 9 | PMP: `pmpcfg`/`pmpaddr`, S/U checks | 2–3 weeks | Low |
| 10 | `mcounteren`/`scounteren`, `sstatus` `SUM`/`MXR`/`UXL` | 1–2 weeks | Low |
| 11 | `stimecmph` and the Sstc timer contract (or CLINT) | 1 week | Low |

Row 7 is integration and planning only: the MMU/S/U-mode unit benches and
regression runs are plan package 10, priced there at 6–10 PM (26–43 weeks).

Adding packages 8–11 costs 1.2–1.6 person-months (5–7 weeks), so the total
is now **4.4–8.4 months** with a small team, before re-freeze, DFT rerun
and a new shuttle slot. That is the redesign only: Phase 0, verification
and the backend sit outside it. With those and the shuttle wait, the plan's
total is **13–19 months** at 4 engineers. It is not a patch to the current
submission.

## 4. Impact on the gates and the schedule

- **G0:** the signed identity (`manifest_sha256=15f623f5…`, GDS `8fdeb581…`,
  CDL, DEF, SPEF) describes the non-Linux part. A Linux part is a different
  design; G0 must be re-run and **re-signed by the authorized Gridworkz
  signatory**. This note does not and cannot do that.
- **G1:** the DFT method and TestMAX scope survive, but every artifact must be
  regenerated on the new netlist. The entitlement request can still go out
  now; the scan campaign cannot start against the old netlist.
- **G2:** LVS must be repeated on the new layout; the recorded prior 772/770
  residual remains open regardless.
- **Schedule:** the manufacturing documents target final GDS Q4 2026 – Q1 2027
  on the next GF180MCU shuttle. A 4.4–8.4-month redesign misses that
  window and needs a later shuttle slot. The wafer.space package is already
  VOID, so no submission is lost by waiting — but the foundry enquiry answer
  may expire.

## 5. Options

**A. Ship the current part as a non-Linux test vehicle, build Linux in v2.**
Keeps G0 signed and the shuttle date, yields silicon for the NPU/UART/DFT path,
and separates the Linux work into its own program. Cost: v1 is not the product.

**B. Stop and add Linux to this part.** Honours the requirement literally, but
re-opens G0, moves the shuttle, and puts the DRAM PHY — the highest-risk item —
on the critical path of the *first* silicon.

**C. Scope first, decide second.** Produce the full Linux-capability plan
(architecture, area, pinout, effort, cost, schedule, gate impact) for approval,
then choose A or B with numbers. No gate record changes, no RTL changes.

Recommendation: **C, leaning A.** The current die has no DDR pins and a 1 KB
boot ROM; retrofitting those plus an MMU before first silicon converts a
low-risk test chip into a high-risk platform bring-up. A v2 with the memory
subsystem designed in from the start is the cheaper route to a Linux-capable
part — but that is a business call, not an engineering one.

## 6. What must not happen

- Do not record "Linux compatible" in any gate record, datasheet, questionnaire
  or foundry document for the current part. It is not true today.
- Do not re-sign or edit `G0_signoff.txt` on the strength of this note.
- Do not start the MMU work on the frozen netlist without a decision on A vs B;
  it would invalidate G0 mid-flight with no approved replacement.
