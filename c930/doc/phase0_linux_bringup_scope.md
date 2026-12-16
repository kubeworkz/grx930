# Phase 0 — Linux bring-up scope: board, DDR3, core, BootBox

**Status:** scope document for approval. **Not a gate record.** Modifies no
G0/G1/G2 record, authorises no LVS run, and changes no netlist and no file under
`c930/rtl/`, `rv64imac/RTL/`, `rv64imac/FPGA/` or `c930/asic_gf180mcu/`.

**Parent:** `grx930_linux_capability_plan.md` §4 work package 8 and §6 Phase 0.
**Related:** `grx930_linux_vehicle_decision.md` (routes A–D),
`grx930_linux_capability_gap.md` (per-gap evidence).

## 1. What Phase 0 is, and the claim it does not make

Phase 0 answers one question: **can this team get Linux to a console on real
hardware, over a real DDR3 controller, with the image loaded over UART, before
anyone spends money on a Linux-capable die?**

The definition is the plan's (§1): Linux 6.x to BusyBox, console on UART, no
networking, no storage, no SMP, no F/D userland.

Phase 0 is deliberately **not** run on the C930 core, because that core cannot
enter S-mode today. `riscv_core_csr_unit.sv` has `assign satp = 64'b0;` (`:292`),
no page-table walker and no `sfence.vma`; `sret` *is* wired into the core
(`riscv_core_top.sv:1928`, so the `//not connected yet` port comment at
`riscv_core_csr_unit.sv:117` is stale), but there is no U-mode and `sret`
returns to S-mode regardless of `sstatus.SPP`. Booting Linux on it in Phase 0 is
not a schedule question — it is impossible.

Phase 0 therefore builds a **second, separate FPGA SoC** around a stock
Linux-capable core. It proves the platform (DDR3, MIG, UART load, OpenSBI,
kernel, initramfs) — not the C930 machine.

## 2. The board, and a conflict to settle first

| Item | Value | Source |
|---|---|---|
| Board | Digilent Nexys Video | `xc7a200t_nexys_video.xdc` header |
| FPGA part (board) | **XC7A200T-1SBG484C** | Digilent Nexys Video specification |
| FPGA part (this repo's flow) | **`xc7a200tsbg484-1`** | `create_project.tcl`, the 2026-12-03 runs |
| Logic | 33,650 slices / 134,600 LUTs, 740 DSP, 13 Mb BRAM | Digilent |
| DDR3 | 512 MiB, 16-bit, single rank, 800 MT/s | Digilent reference manual §3.1 |
| Config flash | 32 MB quad-SPI | Digilent |
| Console | on-board USB-UART bridge | Digilent |

**The part/package conflict, and where it stands.** The board's part is
`SBG484` (`XC7A200T-1SBG484C`), and this repo's flow now builds the matching
`xc7a200tsbg484-1` (`create_project.tcl`; the 2026-12-03 synthesis run reports
`Loading part xc7a200tsbg484-1`). Earlier Vivado logs in the tree predate that
part change and are not evidence about this board. The pin sites in
`xc7a200t_nexys_video.xdc` — `i_clk` R4, `i_rst_n` G4, UART AA19/V18, LEDs
T14–Y13 — must still be checked against Digilent's Nexys Video master XDC
before they are trusted on the bench; nothing in the tree records a bitstream
built by this repo ever being configured on a Nexys Video. The only programming
command in the docs is `openFPGALoader -b arty_a7_100t` — an Arty A7-100T board
profile — against a bitstream built for a 200T part. The -200T Artix-7 in this
tree is a **Nexys Video**, which Digilent sells; no document here should name
an "Arty A7-200T".

**First Phase 0 task, before anything else:** build Phase 0's constraints from
Digilent's Nexys Video master XDC and its `NexysVideoMIG.prj`, not from the
repo's 200T XDC, and prove the pin sites on the bench before they are trusted.

## 3. DDR3 and the MIG parameters

These are Digilent's published MIG settings for this board (reference manual,
Table 3, Digilent's `NexysVideoMIG.prj`, and the MIG example XDC), not the
Arty A7 configuration carried over — the Arty's DDR3-1066 timings (CL 7,
CWL 6) are not used here.

| MIG setting | Value |
|---|---|
| Memory type | DDR3 SDRAM, Components |
| Memory part | **MT41K256M16HA-125** (the board ships MT41K256M16HA-187E; some revisions use MT41K256M16TW-107 or Zentel A3T4GF40ABF-GML / A3T4GF40BBF-HP) |
| Memory voltage | 1.5 V |
| Data width | 16 |
| Data mask | Enabled |
| Chip select | Disabled (single rank) |
| Clock ratio | 4:1 |
| Memory clock period (tCK) | 2500 ps → 400 MHz memory clock, **800 MT/s** |
| Input (system) clock period | 10000 ps → 100 MHz |
| CAS latency (CL) | 6 |
| CWL | 5 |
| Output driver impedance | RZQ/6 |
| Rtt (nominal) | RZQ/6 |
| Internal Vref | Enabled, 0.750 V (`INTERNAL_VREF 0.750`, bank 35) |
| Internal termination | 50 Ω |

Two parameters to take from the bench and Digilent's `.prj`, **not** assumed here:

- **Clock type.** The board reference publishes a 100 MHz input clock; whether it
  reaches MIG single-ended or through a buffer is set by the board's clock pin and
  the imported `NexysVideoMIG.prj`.
- **ui_clk.** At 4:1 with a 400 MHz memory clock it is 100 MHz, which is what
  users of this board's MIG example report.

**Address map.** Phase 0's map is a LiteX choice, not the C930 map: DRAM at
`0x4000_0000`, and 512 MiB is `0x4000_0000`–`0x5FFF_FFFF`. The C930 window
(`0x8000`–`0xEFFF` inside its 64 KB DDR stub) is not used by Phase 0 and is not
changed by it.

**What "DDR works" means here:** MIG calibration completes, LiteDRAM read
leveling reports non-empty per-byte windows, and the integrity test in §6 B4
passes with two different patterns. A calibration failure is a Phase 0 *result*
— a reason to drop the rate — not a reason to change the C930 memory plan.

## 4. The stock core

| | **Chosen: VexRiscv `linux` (SMP-capable) in LiteX** | CVA6 (RV64GC) | Rocket Chip (RV64GC) |
|---|---|---|---|
| Width / MMU | RV32IMA, **Sv32** | RV64GC, Sv39 | RV64GC, Sv39 |
| Linux boot on Artix-7 DDR3 | **Established** — `linux-on-litex-vexriscv`, with `arty` and `nexys_video` in its board list | Genesys2 (xc7k325t) class | VC707 / KCU105 class |
| Build stack | LiteX + Migen (Python) | Scala/Chisel | Scala/Chisel |
| Licence cost | €0 | €0 | €0 |

Chosen because it is the only one of the three with a **documented, reproducible
Linux boot on Artix-7 with a MIG DDR3 controller and a UART image load**, which
is precisely what Phase 0 has to prove. Antmicro's numbers: VexRiscv SMP-LINUX at
100 MHz fits a 35T with room to spare (so a small fraction of the 200T) and
reaches Linux in about 4 s.

**The limitation, stated up front.** Sv32 on RV32 does **not** validate Sv39,
RV64 `satp` semantics or the C930 trap path. Phase 0 retires the *platform* risk,
not the *MMU* risk; that is Phase 1's work, and it is why a Phase 0 pass must not
be reported as "the chip is Linux compatible".

If the schedule needs the *correct width* proven early, the alternative is CVA6
on this board: RV64GC/Sv39, but with no established 200T DDR3 port here. That is
a separate risk to price, not a silent swap.

## 5. BootBox: the load path

**BootBox** is defined here as the Phase 0 UART load-and-boot harness — planned
as `synth_xilinx/phase0/bootbox.py` wrapping the LiteX loader, so one command
takes a cold board to a shell. It does not exist yet; this document is its
specification.

| Image | Typical size | Built from |
|---|---|---|
| `opensbi.bin` (`fw_jump`) | ~100–200 KB | `litex-hub/opensbi`, platform `litex/vexriscv` |
| `rv32.dtb` | ~20 KB | LiteX `csr.json` → device tree |
| kernel `Image` (rv32ima) | ~3.5–4.5 MB | buildroot `litex_vexriscv_defconfig` |
| `rootfs.cpio` (initramfs) | ~2–3 MB | same buildroot, BusyBox + the B4 test binary |
| `boot.json` | manifest | `linux-on-litex-vexriscv/images/boot.json` |

**Framing.** BootBox uses `litex_term --images=...`'s own serial framing. It
does **not** use the C930 G3 `'U'`/`'D'` bulk protocol in `grx_bulk.h`: that
firmware runs on the C930 core and is not part of Phase 0. Keeping the two
apart matters, because a BootBox pass is not evidence about G3.

**Speeds and time budget.** The repo records 115200 8N1 at ~11.5 KB/s, so 6–9 MB
of images is ~9–13 minutes there. `litex_term` supports 1 Mbaud
(`--speed=1e6`), where the same set is ~60–90 s. Phase 0 targets 1 Mbaud and
records 115200 as the fallback, because the board's USB-UART bridge decides
which of the two is reliable.

**Failure modes BootBox must report, never swallow:** no port found; image hash
mismatch before the first frame; a frame timeout with the byte offset reached;
BIOS CRC failure; MIG calibration failure; kernel panic, with the last 40 log
lines.

## 6. The exit criterion: BootBox v0

**A Phase 0 pass is one recorded BootBox v0 run, from a cold board, that
satisfies B1–B7. Any single failure is a fail; there is no partial pass.**

| # | Test | Exact pass condition |
|---|---|---|
| B1 | One command | After a power cycle, a single `bootbox` invocation reaches a shell prompt with no jumper change, no second tool and no keypress |
| B2 | Boot log contents | The log contains, in order: LiteX BIOS banner with CRC, `SDRAM: 524288KiB 16-bit @ 800MT/s`, an OpenSBI version line, a `Linux version 6.` line containing `rv32`, and a BusyBox `#` prompt |
| B3 | Memory is DRAM | The kernel's available-memory line reports **≥ 400 MiB**, proving the image runs from DDR3 and not from a stub or a small SRAM |
| B4 | DDR integrity | A test binary in initramfs writes then reads 64 MiB at `0x4000_0000` twice — all-zeros/all-ones, then address-in-address — printing a CRC32 per pattern that the host recomputes independently; **both** must match |
| B5 | Repeatability | 10 cold power cycles, **10/10** pass B1–B4 with the same recorded image hash |
| B6 | Time bound | Each pass completes within **2 min at 1 Mbaud** (fallback: within 15 min at 115200), measured from command start to prompt |
| B7 | Retained artifacts | `c930/doc/phase0_bringup/` holds `boot.log`, `bootbox_versions.txt`, `bitstream.sha256`, `images.sha256`, `ddr_leveling.log` |

**BootBox v0 is passed only when B7's artifacts exist and B5's ten logs are in
them.** The result is recorded by appending a dated result file to that
directory — never in `G0_*`, `G1_*` or `G2_*`.

**What a pass means:** Linux boots on this team's bench from real DDR3, loaded
over UART, reproducibly. **What it does not mean:** anything about the C930 core,
Sv39, RV64 Linux, interrupts, performance, or the gates.

## 7. Handover to Phase 1

| Phase 0 produces | Phase 1 consumes it as |
|---|---|
| A working `mig_7series_nexys_video_200t.tcl`, XDC and pin map | The DDR path the Linux-capable C930 variant re-uses |
| A verified UART load path and the BootBox harness | The regression harness for kernel/initramfs images |
| A known-good OpenSBI + DTS + buildroot recipe (rv32) | The build recipe, re-targeted to rv64 and Sv39 |
| Bench evidence that this board's DDR3 runs at 800 MT/s | The board that hosts the Linux-capable C930 variant |

**Not carried over:** Sv32 does not become Sv39; the VexRiscv trap path does not
become the C930 trap path; the C930 core still needs `satp`, a walker,
`sfence.vma`, `sret`, delegation and S interrupts before Linux can be tried on
it.

## 8. Risks

| Risk | Impact | Mitigation |
|---|---|---|
| Pin map not bench-verified on this board | Pin sites wrong; programming fails | Build Phase 0 constraints from Digilent's master XDC and `.prj`, then verify pins on the bench first |
| MIG calibration fails at 800 MT/s | No DDR; Phase 0 stalls | Drop to 666 MT/s (tCK 3000 ps) and record it; do not change the memory plan |
| RV32 is the wrong width | Phase 0 does not de-risk Sv39 | Scoped here in writing; CVA6 (RV64) is the priced alternative |
| UART unreliable above 115200 | Load takes 9–13 min | 1 Mbaud target, 115200 fallback, minutes accepted |
| Toolchain drift (LiteX/VexRiscv/OpenSBI/kernel pins) | The boot stops reproducing next month | B7 pins every commit in `bootbox_versions.txt` |
| Phase 0 read as "Linux compatible" | Wrong customer/foundry claim | §1 and §6 state what it does not prove; no gate record touched |

## 9. What must not happen

- No file under `c930/rtl/`, `rv64imac/RTL/`, `rv64imac/FPGA/` or
  `c930/asic_gf180mcu/` is edited for Phase 0.
- No `G0_*`, `G1_*` or `G2_*` record is created, edited or re-signed.
- `create_project.tcl`'s part, `ENABLE_NPU1`, and the C930 XDCs are not changed:
  Phase 0 gets its own project and its own constraints.
- Phase 0 is not quoted as evidence in a customer questionnaire, datasheet or
  foundry document that the chip is Linux compatible.
- A partial run, or a BootBox run against a model rather than the board, is not
  recorded as a pass.

## 10. Decisions requested

1. **Approve Phase 0 as scoped** — Nexys Video, 512 MiB DDR3, VexRiscv rv32,
   exit B1–B7 — inside the plan's €40k–€80k Phase 0 band.
2. **Confirm the board is on the bench.** If the only board available is an Arty
   A7-100T, Phase 0 cannot host this SoC and the board has to be bought before
   the work starts.
3. **Name the owner** — software/boot lead, currently unassigned as the plan's
   §10 records.
4. **Accept the RV32 limitation in writing**, or fund the CVA6 (RV64) variant as
   a separate risk item.
