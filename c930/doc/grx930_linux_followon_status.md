# GRX930 Linux follow-on status

**Status:** status note. Not a gate record: it does not modify G0, G1 or G2,
does not authorize any LVS run and does not change RTL.

**Scope:** the eight items `grx930_linux_capability_plan.md:22-23` puts
**outside** the "Linux compatible" definition — networking, storage (eMMC/SD),
SMP, GPU, framebuffer, F/D floating point, distro userland and performance
targets. None is part of the current claim; this note records where each one
actually stands so the answer is not re-derived from the plan each time.

**Evidence last checked:** 2026-12-06, against the working tree on
`npu/shim-tile-model`.

## Status

| Item | State | Evidence | Blocking prerequisite |
|---|---|---|---|
| **Networking** | Not started — no MAC, PHY or driver | No `ethernet\|rgmii\|mdio` match under `c930/rtl` or `c930/sw`; the only mention is a wish-list line, `c930/doc/multicore_architecture_plan.md:244` | An Ethernet MAC + PHY (FPGA-side in Phase 0) and an in-kernel driver; the boot path is UART-only today |
| **Storage (eMMC/SD)** | Not started | No `sdhci\|emmc\|sdcard` match under `c930/rtl` or `c930/sw`; named only as out of scope, `c930/doc/grx930_linux_capability_plan.md:22` | An SD/eMMC controller, and a load path for kernel + initramfs — currently UART into DRAM (plan §4, work package 9) |
| **SMP** | Hardware groundwork only: four cores, L2 coherence directory | Four `riscv_core_top` instances, `c930/rtl/c930_soc_top.sv:1629,1677,1728,1778`; `c930/rtl/c930_l2.sv:4` is an MSI-lite write-through point of coherence, instantiated at `c930_soc_top.sv:1417`, benched at `c930/tb/tb_l2_coherent.sv:37`; CPU1–3 park on `CORE1_RELEASE` (`multicore_architecture_plan.md:70`) | MMU and U-mode first — a multi-hart kernel cannot start without them; then CLINT/IPI, and a device that fits the MESI blocks (89.2% of the XC7A200T is already used, `multicore_architecture_plan.md:334-352`) |
| **GPU** | Requirements sketch only | `c930/doc/GRX_GCPU.md:1` is a shared-address-space requirements list, not a design; the two 8×8 systolic NPUs expose custom MMIO and are not a graphics stack | Everything above the memory-model decision: command processor, driver, and the DRAM subsystem to back framebuffers |
| **Framebuffer** | Not started | No `framebuffer\|hdmi\|vga_` match under `c930/rtl`; listed out of scope at `grx930_linux_capability_plan.md:23` | A display controller, and DRAM bandwidth to scan out of — lands with the memory subsystem, not before it |
| **F/D floating point** | Absent from the core | No `fadd\|fmul\|fdiv\|flw` match under `rv64imac/RTL`; `grx930_linux_capability_gap.md:43` records "RV64IMAC, no F/D" | An F/D unit, **or** a soft-float userland — enough for BusyBox, not for a distro |
| **Distro userland** | Not started, blocked below itself | U-mode does not exist: `current_mode` is only `m_mode`/`s_mode` (`rv64imac/RTL/riscv_core_csr_unit.sv:170`), and `sret` sets `s_mode` regardless of `sstatus.SPP` (`:1009`), as recorded at `grx930_linux_capability_gap.md:29` | U-mode with an S→U return and `sstatus.SUM` (`grx930_linux_capability_gap.md:35`), on top of the MMU; a real distro also needs F/D |
| **Performance targets** | None defined | The plan sets no metric; Phase 0's exit criterion is a boot log (B1–B7 in `phase0_linux_bringup_scope.md`), and Phase 0 is RV32 boot-flow evidence only (plan §4) | A defined metric with a reference platform and workload, then hardware that can run it — nothing here is measurable before a kernel boots |

## What is already banked

Two prerequisites are done and are the only ✅ marks in the gap note
(`grx930_linux_capability_gap.md:42-43`):

- **Atomics** — A extension present (AMO/LR/SC), which SMP and any threaded
  distro userland both require.
- **ISA baseline** — RV64IMAC is workable with a soft-float userland.

**SMP** is the only item on the list with hardware beyond paper (four cores and
an L2 coherence directory), and even that runs a bare-metal parking handshake,
not a kernel.

## Re-deriving the evidence

```
grep -ril "ethernet\|rgmii\|mdio\|sdhci\|emmc\|framebuffer\|hdmi\|vga_" c930/rtl c930/sw
grep -rlc "fadd\|fmul\|fdiv\|flw" rv64imac/RTL          # no output = no FPU
grep -n "current_mode" rv64imac/RTL/riscv_core_csr_unit.sv
grep -n "c930_l2\|riscv_core_top #" c930/rtl/c930_soc_top.sv
```
