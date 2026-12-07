# C930 SoC -- Xilinx Artix-7 Port

This directory contains the Vivado project flow for synthesizing the C930 SoC.

**Status:** FPGA validation is the current build. The first-silicon vehicle is the
GF180MCU test chip in [`../asic_gf180mcu`](../asic_gf180mcu); SKY130 is the recorded
September 2026 option, not the path being built.

> **Target, as of the 2026-12-03 rebuild: Nexys Video (`xc7a200tsbg484-1`).**
> `create_project.tcl` builds the board's own part, **`XC7A200T-1SBG484C`**
> (`xc7a200tsbg484-1` in Vivado's naming, device `7a200t-sbg484`), and adds
> `xc7a200t_nexys_video.xdc`. The 2026-12-03 run below synthesised and routed
> that part with that pin file; the measured results under it are from the
> earlier -100T (`XC7A100TCSG324-1`) Arty run and say so. The -35T (20.8K LUTs)
> was too small for the full NPU+DMA+64-bit-AXI design (~32K LUTs); the -100T
> (63.4K LUTs) fitted at 52%, and the -200T fits at 89% LUTs / 98% slices.
>
> **Vivado only licences here against the MAC the active licence is nodelocked
> to (`00:15:5d:56:1f:89` for the current Enterprise licence),** which the
> Hyper-V vSwitch blackholes, so WSL has no network while it runs — including
> the CI runner in this VM. `heal_mac.sh`, `fix-wsl-mac.sh` and
> `mac_watchdog.sh` read that MAC out of the licence itself rather than
> hard-coding it, and the MAC, address and default route have to be put back
> afterwards. There is no WebPACK fallback. Three copies exist but only one is
> usable: the December Enterprise file at `~/.Xilinx/Xilinx.lic`. The repo-root
> `Xilinx.lic` and root's renamed `Xilinx.lic.stale-00155dc5acf9` are the same
> August WebPACK/Basic licence (identical sha256), and every Vivado feature it
> grants -- `Vivado_Basic_Package`, `Vivado_Synthesis`, `Vivado_Implementation`,
> `Vivado_Simulation` -- is nodelocked to `00155dc5acf9` = `00:15:5d:c5:ac:f9`,
> a MAC this VM no longer has on any interface (`eth0` and `dummy0` carry
> `00:15:5d:56:1f:89`; `docker0` is unrelated), so FlexNet rejects them on
> hostid. Only its `ISE_WebPACK` increment is `HOSTID=ANY`, and that grants
> ISE, not Vivado. Nor would they cover what this flow consumes even if the
> hostid matched: the `-200T` runs are licensed by `Vivado_Enterprise_Package`
> -- Vivado logs "A valid Vivado Design Suite ENTERPRISE license has been
> detected ... expire on 02-feb-2027" and then "Got license for feature
> 'Synthesis' and/or device 'xc7a200t'". Without the Enterprise file Vivado
> refuses to launch, and the 200T does not build.

## Why Artix-7?

The ECP5-85F Fmax was limited by routing (87% routing-dominated critical path).
Artix-7 has **dedicated CARRY4/CARRY8 carry-chain primitives** -- the same
64-bit arithmetic paths that consumed ~7 ns of logic + 22 ns of routing on
ECP5 become ~3 ns logic + ~4 ns routing on Artix-7. Expected Fmax: **60-80 MHz**.

## Resource estimate (Yosys synth_xilinx, no Vivado needed)

Run `bash synth_xilinx/run_yosys_xilinx.sh` to get Xilinx-mapped resource counts
using the vendored oss-cad-suite (no Vivado install required).

| Resource | Artix-7 (Yosys) | ECP5-85F (nextpnr) |
|----------|-----------------|---------------------|
| **LUTs** | ~21K (7,939 LUT6 + 16K smaller) | 33,767 (LUT4) |
| **FFs** | 10,082 (FDRE+FDCE+FDPE) | 10,577 |
| **DSPs** | 19 (DSP48E1) | 21 |
| **BRAM** | 4 (RAMB36E1) | 16 DP16KD + 416 DPR16X4 |
| **Carry chains** | 636 (CARRY4, dedicated) | 0 (routed through LUT fabric) |
| **Latches** | 0 | 0 |

**LUT count dropped ~40%** because Artix-7's LUT6 packs 6 inputs vs ECP5's LUT4.
The **636 CARRY4** slices mean all 64-bit adders/subtractors use dedicated carry
hardware instead of routing through general interconnect -- this is the key to
higher Fmax.

## Measured results (Vivado 2026.1 P&R, xc7a200tsbg484-1, run of 2026-12-03)

Synth + place + route of `c930_soc_top` on the Nexys Video part with
`xc7a200t_nexys_video.xdc`, generics `ENABLE_NPU1=0 L2_NUM_SETS=32 CLK_DIV=2`
(device `7a200t-sbg484`, speed file -1). The run stopped at the reports and
wrote no bitstream.

| Metric | Value |
|--------|-------|
| Clocks | `sys_clk` 100 MHz (10.000 ns); `core_clk` 50 MHz (20.000 ns, CLK_DIV=2) |
| Setup WNS (`core_clk`) | **-5.495 ns** (1,843 failing endpoints) |
| Setup TNS (`core_clk`) | -1,132.201 ns |
| Setup WNS (`sys_clk`) | +7.787 ns (0 failing) |
| Hold WHS | +0.024 ns (`core_clk`), +0.688 ns (`sys_clk`); 0 failing |
| Pulse-width WPWS | +8.750 ns (`core_clk`), +4.500 ns (`sys_clk`); 0 failing |
| Implied `core_clk` Fmax | **39.2 MHz** (25.495 ns worst path) |
| Slice LUTs | 120,013 / 134,600 (89.16%) -- 116,316 logic + 3,697 memory |
| Slice Registers (FFs) | 59,852 / 269,200 (22.23%) |
| DSP48E1 | 244 / 740 (32.97%) |
| RAMB36E1 + RAMB18E1 | 54 + 2 = 55 Block RAM tiles / 365 (15.07%) |
| Slices | 32,992 / 33,650 (98.04%) |
| DRC | 2 critical warnings, 930 warnings, 128 advisories -- 1,060 checks |

`core_clk` misses 50 MHz. The 100 reported summary paths are led by 25 from
`u_npu/u_csr/cur_dim_n_reg[6]_replica_1/C` to
`u_npu/u_dma/watchdog_limit_reg[*]/D` (-5.495 ns), 25 from
`u_npu/u_core/u_act/col0_reg[0]/C`, 9 from
`u_cpu/u_riscv_core_mul_div/srcB_reg_reg[0]/C` and 3 from
`u_npu/u_dma/m_axi_araddr_reg[1]/C`. The critical path here is the NPU
CSR -> DMA path, not the FP16 accumulator chain that was critical on the -100T,
and at 89% LUT / 98% slice utilisation this is as much a congestion problem as
a logic-depth one. `run_synth.tcl` prints `1000 / (10 - WNS)`, a 100 MHz
reference, so its `Fmax = 64.5 MHz` line is not the `core_clk` number; 39.2 MHz
is.

The two critical warnings are NSTD-1 and UCIO-1 on the unconstrained testbench
ports `i_tb_rd_addr[4:8]` and `o_tb_rd_data[7:0]` (the XDC false-paths only
`i_tb_wr_*`). They block `write_bitstream`, which is why this run stops at the
reports.

## Measured results (Vivado 2026.1 P&R, XC7A100TCSG324-1, Arty A7-100T)

Routed with Vivado 2026.1 WebPACK on an 8 GB machine through WSL
(native-filesystem work copy, `-jobs 2`). Target: Arty A7-100T board
(upgraded from -35T which was too small for the full 64-bit AXI NPU).

| Metric | Value |
|--------|-------|
| **Core clock (CLK_DIV=2)** | **50 MHz** (100 MHz board / 2) |
| **Routed Fmax (core_clk)** | **44.6 MHz** (WNS -2.439 ns at 50 MHz) |
| Setup WNS (core_clk) | -2.439 ns (739 failing endpoints) |
| Setup WNS (sys_clk_pin) | +8.234 ns (0 failing) |
| Hold WNS | +0.071 ns (0 failing) |
| Pulse-width WNS | +4.500 ns (0 failing) |
| Slice LUTs | 32,767 / 63,400 (51.68%) |
| Slice Registers (FFs) | 14,939 / 126,800 (11.78%) |
| DSP48E1 | 43 / 240 (17.92%) |
| RAMB36E1 | 8 / 135 (5.93%) |
| DRC (post-impl) | **0 errors** (163 warnings: DSP pipelining + async RAM) |
| **Bitstream** | written by that run as `c930_soc_top.bit` (3.7 MB); not kept in this tree |
| **Critical path** | FP16 accumulator mantissa chain in PE(r1,c0): 21.4 ns |
|   Logic | 7.0 ns (32.8%) -- 15x CARRY4 + 18x LUT |
|   Route  | 14.4 ns (67.2%) -- routing-dominated |

**44.6 MHz on Artix-7 vs 29.6 MHz on ECP5** -- a **51% improvement**. The
dedicated CARRY4 carry chains reduce the FP16 mantissa extension from ~26 ns
logic on ECP5 to ~7 ns on Artix-7. The critical path remains routing-dominated
(67%), suggesting further gains from Vivado's post-place physical optimization
or a faster speed grade part.

The design fits comfortably on xc7a100t at 52% LUT utilization (was 76% on
-35T which caused placement failure). The 64-bit AXI widening, DMA prefetch,
and C write packing features from the ECP5 flow carry over unchanged.

**vs ECP5 comparison:** 44.6 MHz / 29.6 MHz = **1.51x Fmax improvement**. The
critical path is the same FP16 accumulator but Artix-7's CARRY4 slices cut the
logic depth from 40 LUT levels to 33 levels + 15 CARRY4.

## Out-of-context results (C4(b), Vivado 2026.1, xc7a200t-1 die; board part xc7a200tsbg484-1)

`synth_xilinx/ooc_synth.tcl` synthesizes, places and routes one module with a
clock constraint and no I/O buffers, so the report is the logic and not the
pinout. `run_ooc_c4b.sh` drives it; one run's cap is `OOC_TIMEOUT` (seconds:
7200 by default, 14400 for `npu_ptmc`). **Provenance:** every number below is
a 10.000 ns constraint — 100 MHz, the gate in grxcp's `pta_program_plan.md` —
with the NPU runs given the shape `c930_soc_top` instantiates (`MAX_M=8 MAX_K=16
MAX_N=12`), because the module's own defaults are the §6.2 shape and its
262,144-bit A staging buffer infers no RAM. The array, calibration and CSR rows
are 2026-12-04 runs on the SBG484 board part (`xc7a200tsbg484-1`), as is the
`c930_npu_act` "stage 6 split" row, which the `act` run reproduced exactly as
the FBG484 row had it. The two historical `c930_npu_act` rows ("as written",
"shortened") are 2026-09-24 runs on `xc7a200tfbg484-1` for RTL states that no
longer exist.

| module | LUTs | FFs | DSP | BRAM | WNS | Fmax | limiting path |
|---|---|---|---|---|---|---|---|
| `c930_npu_top` (systolic array) | 65,524 | 36,159 | 241 | 4 | −15.001 | **40.0** | CSR→DMA: `u_csr/cur_dim_n_reg[2]`→`u_dma/watchdog_limit_reg[31]`, 25.0 ns, 22 levels, 74% logic |
| `c930_npu_act` (as written) | 1,701¹ | 775 | 13 | 4¹ | −14.286 | **41.2** | stage 6 → `o_sat_count`, 37 levels |
| `c930_npu_act` (stage 6 shortened) | 1,491 | 846 | 13 | 3 | −9.539 | **51.2** | same cone, 27 levels |
| `c930_npu_act` (stage 6 split, `ACT_P` 8) | 1,713¹ | 905 | 13 | 4¹ | −8.016 | **55.5** | moves to stage 1: `xs_r_reg[6][0]` → `x1_reg[7]`, 28 levels |
| `c930_pta_cal` (calibration engine) | 3,785 | 4,051 | 15 | 0 | −3.117 | **76.2** | |
| `c930_npu_csr` (whole CSR) | 1,514 | 2,235 | 0 | 0 | **+3.411** | **151.8** | `act_iaddr_reg[6]`→`act_xs_mem_reg[3][16]`, 6.3 ns, 5 levels |

¹ synthesis cell counts; the rest are routed Slice LUTs and BRAM tiles. The two
are not the same metric and should not be subtracted across the rows.

The split moved S_ACT's critical path out of stage 6 and into stage 1's 48 × 32
product — which is where grxcp's program plan said the risk was, and it was
second in line behind a stage no estimate had named. At 55.5 MHz S_ACT is now
faster than the array build's 40.0, so further work on it buys nothing until the
CSR→DMA coupling is addressed.

**Nothing here reaches 100 MHz except the CSR.** The array build's 40.0 MHz is
set by the CSR→DMA coupling between blocks — the FP16 accumulator chain between
PEs, which was the old *digital baseline* and which no PTA work touches, is no
longer the slowest path. The full four-core SoC routes `sys_clk` at ~121 MHz but
`core_clk` at 39.2 MHz (WNS −5.495 ns, `doc/c930_architecture.md`), within a
megahertz of this NPU block alone, so `core_clk` is waiting on the NPU and not
on the surrounding logic; the -100T whole-SoC build's 44.6 MHz says a smaller
device does not rescue 100 MHz either.

### Two that have not synthesized on this VM

* **`c930_npu_top` with `PTM_C`.** The 2026-09-24 attempt peaked at 6,474 MB
  against a 5,926 MB WSL VM and was still short of finishing synthesis after
  an hour of swapping, where the array build routed in thirteen minutes. The
  2026-12-04 attempt, after the overcommit and swappiness tuning, survives
  memory: peak 5,364 MB, with 332 MB free at the end of Timing Optimization.
  What killed it was the harness's own `timeout 7200`, 44 minutes into
  Technology Mapping — 1:11:23 to reach that stage, stopped at 2:00:00, which
  is the cap and not Vivado. That log is kept as
  `build/ooc_npu_ptmc/vivado_121851_timeout.log` and the run has been
  relaunched under a four-hour cap, now the script's `npu_ptmc` default, so its
  numbers are still pending.
* **`c930_ptm_c` alone.** Reached Technology Mapping and was still there after
  an hour, with four Vivado helper processes of about 1 GB each.

Neither is a statement about the design. The PTA's cost is therefore measured
for the calibration engine and the CSR but **not** for the tile, which is the
largest row of `pta_cpu_integration.md` §6.1 and is still owed — that row
stays blank until `PTM_C` finishes or is abandoned, and the candidates are
still a `-jobs 1` run and a bigger WSL allocation.

## Boot firmware: LEDs light on power-up

`c930_ddr_stub.sv` is a **real 512-byte boot memory** (8 BRAM banks x 16 lines
x 32 bits, shared read arbiter), initialized with the tiny NPU GEMM kick-off
firmware (`c930/sw/npu_boot.c`). On board power-up the core boots straight
into it: the firmware programs a fixed 2x4x2 INT8 GEMM over MMIO, the NPU DMA
fetches A/B from the stub, and the result C = {1,2; 5,6} lands at 0x120.

Expected LED behavior on the **Nexys Video** — `LED0`–`LED3` are the pins the
XDC binds (`T14`, `T15`, `T16`, `U16`):

| LED | Signal | Behavior |
|-----|--------|----------|
| LED0 | `o_npu_busy` | lights for the GEMM duration |
| LED1 | `o_npu_done` | pulses on completion |
| LED2 | `o_npu_error` | stays dark (0 errors) |
| LED3 | `o_npu_irq` | pulses with done |

Verified end-to-end in simulation by `c930/tb/tb_kickoff.sv` (boots the exact
stub + firmware that goes into the bitstream; `[KICK PASS] busy=1 done=1
error=0`, C={1,2,5,6}). Program the board with a bitstream built for this part:

```bash
# Nexys Video (XC7A200T-1SBG484C): bitstream and loader profile must agree.
openFPGALoader -b <nexys-video-profile> c930/build/vivado/c930_soc_top.bit
```

This tree has no such bitstream yet: the 2026-12-03 run stops at the reports
because the unconstrained testbench ports are DRC critical warnings, and the
bitstream the -100T run wrote is not in `build/vivado/` any more. `arty_a7_100t`
is an **Arty A7-100T** profile and the -100T bitstream is Arty material —
neither is a Nexys Video bitstream, so the command above needs both a build for
`XC7A200T-1SBG484C` and that board's profile name from
`openFPGALoader --list-boards`.

The board clock is divided to 50 MHz via CLK_DIV=2. The -100T bitstream was
timing-verified (WNS > 0 at 100 MHz, more margin at 50 MHz) and DRC-clean; the
2026-12-03 -200T run does not close 50 MHz (WNS -5.495 ns, 39.2 MHz) and wrote
no bitstream.

## WSL environment prerequisites (Windows 11 + WSL2 Ubuntu)

Vivado runs as a Linux process inside WSL in this setup (Linux installer at
`/mnt/c/Users/kubew/Vivaldo/2026.1`). The following one-time fixes were needed
and are now baked into the machine:

1. **Locale** -- Vivado's `rdiArgs.sh` exports `LC_ALL=en_US.UTF-8` and aborts
   if it is missing. Generate it: `sudo locale-gen en_US.UTF-8`.
2. **License hostid** -- the free WebPACK license must be nodelocked to the
   **WSL `eth0` MAC**, not the Windows physical MAC (flexlm runs inside WSL).
3. **MAC pinning** -- WSL2 regenerates virtual NIC MACs on every boot, which
   silently invalidates the nodelocked license. `/etc/wsl.conf` runs
   `/usr/local/bin/fix-wsl-mac.sh` at boot to re-pin `eth0` to the licensed MAC
   (tracked here as `synth_xilinx/fix-wsl-mac.sh`). That MAC is read from the
   licence's `HOSTID` (`mac_from_license.sh`), not hard-coded, so it follows a
   licence renewal. Currently `00:15:5d:56:1f:89`; the old constant
   `00:15:5d:c5:ac:f9` belongs to the superseded August licence -- see
   [Why the licence files disagree](#why-the-licence-files-disagree).
4. **Memory** -- this machine has 7.7 GB RAM; `~/.wslconfig` had
   `memory=8GB` which exhausted the machine and wedged the VM mid-synthesis.
   Now `memory=5GB` + `swap=10GB`.
5. **Native-FS work copy** -- running Vivado against `/mnt/c` (drvfs) is slow
   and can wedge under I/O + memory pressure. The flow is copied to
   `~/vivado_work` (WSL ext4) and driven by `run_impl_native.sh`;
   `run_impl_wsl.sh` is the /mnt/c variant. `-jobs 2` keeps peak memory low.

### Deploying the licence/MAC scripts

The scheduled task `\grx930_build_retry` runs `retry_task.cmd` from
**`C:\Users\kubew\grx930-build`**, which is a *linked git worktree* of this
repository (`.git` there is a file pointing at `.git/worktrees/grx930-build`),
checked out on branch `l2-bram`. A fix committed here therefore changes
nothing there -- a stale tree there is what kept healing `eth0` to the August
hostid after the constant had been fixed here.

Because it is a worktree, the sync is git rather than `cp`:

```
bash c930/synth_xilinx/sync_deployed.sh --check   # git diff -- report drift, change nothing
bash c930/synth_xilinx/sync_deployed.sh           # path-scoped git checkout into the worktree
```

The checkout is scoped by **pathspec, not a file list**, at this checkout's
HEAD, so it cannot deliver an uncommitted file and a newly added script is
picked up without editing the tool. A sync moves exactly the files matching,
in `c930/synth_xilinx`:

- `*mac*.sh` -- `heal_mac.sh`, `mac_watchdog.sh`, `mac_from_license.sh`,
  `fix-wsl-mac.sh`, `check_mac_pinning.sh`
- `*retry*` -- `run_full_wsl_retry.sh`
- `*.cmd` -- `retry_task.cmd`

Seven files are in scope on this machine (six differ right now, `retry_task.cmd`
having already been copied by hand). A sync also restores executable mode bits
that a `cp` drops -- the hand copy left three of them `100644` against
`100755` in the commit. It does **not** touch the `Makefile`, this
README, the Tcl flows (`.tcl`), constraints (`.xdc`), `synth_xilinx.ys`,
`tb_xsim.sv`, `sync_deployed.sh` itself, or `run_impl_wsl.sh` -- that last one
only carries a corrected hostid in an error message, so it stays out of scope.
That distinction matters because `l2-bram` trails this branch: the whole
directory is ~35 files apart, the automation scripts are seven.

A sync leaves those files **staged but uncommitted** in the worktree, so a
`git reset` there would throw them away. On this machine they were committed to
`l2-bram` as `fc7407a`, which is what makes the scheduled task run content it
cannot quietly lose.

Joining the two branches is a **real merge, not a fast-forward**: `l2-bram` now
carries `fc7407a` of its own, so `merge --ff-only` no longer applies. Nor do the
MAC commits cherry-pick -- their README context is 505 commits newer than this
tree, and the first one conflicts. What remains is:

```
git -C ../grx930-build merge <branch>
```

The merge base is `e669c27`, so that merge brings the same 965 files a
fast-forward would have -- 711 of them design, RTL and flow outside this
directory. That is a decision about what the scheduled build synthesises, not a
sync detail. The scripts themselves merge without conflict: `l2-bram`'s copies
of the eight files in `fc7407a` are now identical to the branch's, content and
mode alike (`9f16498` aligned the last execute bit on `run_impl_wsl.sh`), so
that merge is content-neutral for them.

`check_mac_pinning.sh` runs both guards -- no hard-coded licensed MAC, and no
drift between the checkout and the worktree (delegated to
`sync_deployed.sh --check`) -- and is the one to run before trusting the
automation:

```
bash c930/synth_xilinx/check_mac_pinning.sh
```

It also runs without being remembered: `make -C c930 check-mac-pinning` invokes
it by hand, and `run_full_wsl_retry.sh` runs it as a **pre-flight on every
tick**, ahead of the "already complete" early exit, so `retry.log` always
records the verdict rather than only the ticks that reach a launch. A failure
stops **only a tick that would otherwise build**: there it logs `PRE-FLIGHT
FAILED` and exits non-zero rather than build from a stale worktree or a
hard-coded MAC. When the routed checkpoint is already present the drift is
logged and the tick still exits 0 -- nothing those scripts describe can affect
a finished bitstream, and a task that fails every five minutes for it is noise
rather than a signal. The pre-flight calls this checkout's copy with the
worktree as its argument, because run from inside the worktree the guard would
compare the tree with itself.

### Why the licence files disagree

More than one copy of the licence exists on this machine and they name
different hostids, which is what made a WSL restart plus `heal_mac.sh` break
Vivado licensing:

| File | Generated | Product | HOSTID |
|---|---|---|---|
| `Xilinx.lic` (repo root) | 2026-08-20/21 | Vivado WebPACK/Basic | `00155dc5acf9` = `00:15:5d:c5:ac:f9` |
| `/root/.Xilinx/Xilinx.lic.stale-00155dc5acf9` | 2026-08-20/21 | byte-identical copy of the repo file | `00155dc5acf9` = `00:15:5d:c5:ac:f9` |
| `~/.Xilinx/Xilinx.lic` | 2026-12-03 | Vivado Enterprise + ML Enterprise | `00155d561f89` = `00:15:5d:56:1f:89` |

The root copy was generated off the MAC WSL happened to have in August, when
the flow only needed WebPACK. The `xc7a200t` work needs an Enterprise licence,
so a new one was generated on 2026-12-03 — off whatever MAC that VM boot drew,
which WSL2 randomises per boot. Vivado loads `~/.Xilinx/Xilinx.lic` (nothing
sets `XILINXD_LICENSE_FILE` in this shell), so **the December file is the
active one** and the August hostid is dead weight. The scripts still pinned the
August MAC, so `heal_mac.sh` dutifully set a hostid Vivado no longer accepts and
the next launch failed with "a valid license was not found".

Hence the derivation: `mac_from_license.sh` reads the `HOSTID` out of the file
Vivado will use (`XILINXD_LICENSE_FILE` if set, else `~/.Xilinx/Xilinx.lic`,
including the real users' homes when the caller is root) and the scripts pin
that. The hard-coded value survives only as a fallback for an unreadable
licence. When the Enterprise licence expires on 02-feb-2027 and is replaced,
re-running `heal_mac.sh` picks up the new MAC with no script edits.

**Root had a second copy** at `/root/.Xilinx/Xilinx.lic` (2026-09-16, sha256
`9d81b8eb…`, identical to the repo-root August file). It is invisible to a
normal user, and while the helper searched `$HOME` before the real users'
homes, a root-run `heal_mac.sh` picked it and restored the dead August MAC —
that is why the first run after the fix still healed to
`00:15:5d:c5:ac:f9`. On 2026-12-06 it was renamed to
`Xilinx.lic.stale-00155dc5acf9` rather than deleted: it is a valid backup of
the August WebPACK licence and costs nothing to keep, but that name is not one
FlexNet loads, and the search order now reads `/home/*` before `$HOME`, so
neither the helper nor Vivado can select it. A root-run Vivado would now fail
with a missing licence instead of silently using a dead hostid — the loud
failure is preferable, since Vivado is always launched as the normal user here.
If you ever re-run Vivado as root, use the active licence explicitly:
`XILINXD_LICENSE_FILE=/home/kubew/.Xilinx/Xilinx.lic vivado …`.

## Vivado P&R (for definitive Fmax)

For the actual routed Fmax, Vivado is needed (Yosys only estimates resources).

### Prerequisites

- **Xilinx Vivado** (2023.2 or later; WebPACK edition is free for XC7A35T)
- `vivado` must be on PATH

```bash
# Source Vivado environment (adjust path to your install)
source /opt/Xilinx/Vivado/2023.2/settings64.sh
# or on Windows:
# C:\Xilinx\Vivado\2023.2\settings64.bat
```

## Quick start

```bash
cd c930/synth_xilinx

# Full flow (synth + impl + timing, ~15-30 min on 8-core):
make impl

# Or step by step:
make project    # ~30s  -- create Vivado project
make synth      # ~5min -- synthesis only (LUT/FF/DSP counts)
make impl       # ~20min -- full place + route + timing

# View reports:
make reports
```

## DDR3 (board part MT41K256M16HA-187E; MIG part MT41K256M16HA-125) integration

The Nexys Video has a 512 MB DDR3 chip directly connected to the FPGA — the
board ships Micron `MT41K256M16HA-187E` (some revisions use
`MT41K256M16TW-107`, Zentel `A3T4GF40ABF-GML` or `A3T4GF40BBF-HP`), 16-bit bus,
routed to a 1.5 V-powered HR bank, as `xc7a200t_nexys_video.xdc` records.
Digilent's MIG settings select the `MT41K256M16HA-125` part at a 2500 ps clock
period (400 MHz memory clock, 800 MT/s) and 1.5 V — the same values
`doc/phase0_linux_bringup_scope.md` §3 records. The c930_ddr3l module replaces
the behavioral DDR stub (c930_ddr.sv) with a MIG 7 Series controller that
bridges the CPU cache-line ports and NPU DMA to the real DDR3 chip.

### Architecture

The DDR wrapper (rtl/c930_ddr3l.sv) has the same port list as c930_ddr,
so c930_soc_top instantiates it unchanged via the `USE_DDR3L` parameter
(the generic, module and file names predate this fix):

- `USE_DDR3L = 0` (default): behavioral DDR (simulation, ECP5 flow)
- `USE_DDR3L = 1`: MIG DDR3 controller (Nexys Video synthesis)

The wrapper includes:
1. Cache-line → AXI4 bridge FSM (icache/dcache reads → 4-beat bursts)
2. AXI4 arbiter (icache > dcache > NPU DMA priority)
3. MIG 7 Series IP instantiation (AXI4 slave interface)
4. Clock domain crossing (core_clk ↔ ui_clk via toggle synchronisers)

### MIG IP generation

Before synthesis with the MIG DDR3 controller, the MIG IP must be generated
for **this board's part**, and no checked-in script configures it. `mig_7series_arty_a7_100t.tcl`
is the **Arty A7-100T** configuration — `MT41K128M16JT-125`, 256 MB, 16 bits,
DDR3-1066 (tCK 1875 ps), FPGA part `xc7a100tcsg324-1` — so it generates a
controller for the wrong board and the wrong chip. The Nexys Video script named
in `doc/phase0_linux_bringup_scope.md` (`mig_7series_nexys_video_200t.tcl`)
has not been written yet.

Create `mig_7series_0` in the MIG Customizer with:

| Setting | Value |
|---------|-------|
| FPGA part | `xc7a200tsbg484-1` |
| Memory part | `MT41K256M16HA-125` (MIG selection; the board ships `-187E`), 16 bits, 512 MB |
| DRAM type / VDDQ | DDR3 / 1.5 V |
| Max clock period | 2500 ps → 400 MHz memory clock, 800 MT/s |
| Clock ratio / input clock | 4:1, 10000 ps (100 MHz) |
| Data width | 16 |
| Data mask / chip select | Enabled / disabled (single rank) |
| CAS latency / CWL | 6 / 5 (Digilent `NexysVideoMIG.prj`) |
| Output driver / Rtt | RZQ/6 / RZQ/6 |
| Internal Vref / termination | Enabled, 0.750 V (bank 35) / 50 Ω |

The Customizer derives tCK, CL, tRCD, tRFC and the other DRAM timings from
the memory part, and the DDR pin sites from the board files (or the Pin
Selection page); accept them unless the board schematic says otherwise. Then:

```tcl
create_ip -name mig_7series -vendor xilinx.com -library ip -module_name mig_7series_0
# set the rows above in the Customizer, then generate the output products:
generate_target all [get_files mig_7series_0.xci]
```

This creates `mig_7series_0.xci` in the project directory. The MIG IP
automatically constrains the DDR physical pins — you do NOT need to
manually add ddr3_dq, ddr3_addr, etc. to the XDC.

### Synthesis with the MIG DDR3 controller (`USE_DDR3L=1`)

Update `create_project.tcl` to set the generic:
```tcl
set_property generic {USE_DDR3L=1} [get_runs synth_1]
```

Or override in the Makefile:
```bash
make impl EXTRAGeneric="-generic USE_DDR3L 1"
```

The DDR3 XDC (ddr3l.xdc, a historical file name) adds false-path constraints
for the clock-domain crossing between core_clk and ui_clk.

### DDR3 memory map

The DDR3 provides 512 MB of flat, byte-addressed memory:
- 0x0000_0000 .. 0x0000_FFFF : first 64 KB (firmware + NPU buffers)
- 0x0001_0000 .. 0x1FFF_FFFF : remainder (general data)

The firmware must be loaded via JTAG/UART before the first boot,
as DDR3 is volatile and uninitialized at power-up.

## Output files

| File | Description |
|------|-------------|
| `build/vivado/post_synth_utilization.rpt` | Post-synthesis resource counts |
| `build/vivado/post_synth_timing.rpt` | Post-synthesis timing estimate |
| `build/vivado/post_impl_utilization.rpt` | Post-implementation resource counts |
| `build/vivado/post_impl_timing.rpt` | Post-implementation timing (definitive Fmax) |
| `build/vivado/post_impl_timing_paths.rpt` | Top 100 critical paths |

## Board connections — Digilent Nexys Video pins

These are the **Nexys Video Rev. A** (`XC7A200T-1SBG484C`) pin sites from
`xc7a200t_nexys_video.xdc` — the file `create_project.tcl` adds, and the sites
the 2026-12-03 run above synthesised and routed.

| Signal | Pin | Description |
|--------|-----|-------------|
| `i_clk` | R4 | 100 MHz oscillator (LVCMOS33) |
| `i_rst_n` | G4 | Active-low reset button (LVCMOS15) |
| `o_uart_txd` | AA19 | UART TX -> FTDI RX |
| `i_uart_rxd` | V18 | FTDI TX -> UART RX |
| `o_npu_busy` | T14 | LED0 -- NPU busy indicator (LVCMOS25) |
| `o_npu_done` | T15 | LED1 -- NPU done indicator |
| `o_npu_error` | T16 | LED2 -- NPU error indicator |
| `o_npu_irq` | U16 | LED3 -- NPU IRQ indicator |

The NPU1 status LEDs are constrained as well, though `ENABLE_NPU1=0` ties them
off: `o_npu1_busy` V15 (LED4), `o_npu1_done` W16 (LED5), `o_npu1_error` W15
(LED6), `o_npu1_irq` Y13 (LED7).

## What changes from the ECP5 flow

| Aspect | ECP5 (nextpnr) | Artix-7 (Vivado) |
|--------|----------------|-------------------|
| Carry chains | CCU2C (routed) | CARRY4/CARRY8 (dedicated) |
| Block RAM | DP16KD / DPR16X4 | RAMB36E1 / RAMB18E1 |
| DSP slices | TRELLIS_DSP | DSP48E1 |
| Constraints | `.lpf` | `.xdc` |
| Router | nextpnr (open-source) | Vivado (proprietary) |
| Measured Fmax | 29.6 MHz (seed 2) | **44.6 MHz** (-100T run) |

## What stays the same

- **RTL is identical** -- no modifications needed for Xilinx
- **DDR stub** -- `c930_ddr_stub.sv` is the 512-byte boot memory: 8 BRAM
  banks (16 lines x 32 bits) with a shared read arbiter (icache > dcache >
  AXI), plus the embedded GEMM kick-off firmware; an FF line-array version
  cost ~5K LUTs and blew the -35T budget, the banked BRAM version is ~1.1K
- **Cache geometry** -- parameterized through `riscv_core_top`, unchanged
- **Testbench** -- the full `tb_c930_soc.sv` Icarus testbench can also be
  compiled with Vivado xsim (add `tb_xsim.sv` for a quick smoke test)

## Customization

### Different board variant

Change the `part` in `create_project.tcl`:
- Nexys Video: `xc7a200tsbg484-1` (**current target** — `xc7a200t_nexys_video.xdc`)
- Arty A7-100T: `xc7a100tcsg324-1` (`arty_a7_100t.xdc`, the -100T run)
- Arty A7-35T:   `xc7a35tcsg324-1` (too small for full NPU+DMA)
- Nexys A7-100T: `xc7a100tcsg324-1` (same FPGA, more I/O; use `arty_a7_100t.xdc`)
- Nexys A7-50T:  `xc7a50tcsg324-1` (borderline fit)
- Basys 3:       `xc7a35tcpg236-1` (too small; update XDC pins)

### Real DDR3 memory

Replace the `c930_ddr_stub.sv` with a Xilinx MIG (Memory Interface Generator)
DDR3 controller. The core's cache ports (`i_icache_rd_*`, `i_dcache_rd_*`,
`i_dcache_wr_*`) become the MIG's AXI slave interface.

### Larger cache / NPU

The `ICACHE_INDEX_WIDTH` and `DCACHE_INDEX_WIDTH` parameters on `riscv_core_top`
control cache size. Default 7 = 128 lines x 8 words = 8 KB each.
For Artix-7-100T, you can increase to 8 (32 KB each) -- still fits in BRAM.
