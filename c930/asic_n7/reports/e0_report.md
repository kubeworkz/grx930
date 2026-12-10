# E0 — zero-wire probe, 2026-12-08

Subject: `riscv_core_top` from the tapeout tree `c930/asic_gf180mcu/openlane2_rtl/src`,
with `ICACHE_INDEX_WIDTH=4` / `DCACHE_INDEX_WIDTH=4` (512 B I and 512 B D flop caches).
Synthesis: Yosys 0.68, ABC delay target 1 ns, ASAP7 RVT NLDM from this worktree's
`asap7/` copy. STA: OpenROAD 26Q4, ideal clock, zero wire load (no SPEF, no estimated
parasitics), 1 ns period, 15 % I/O.

## Result

| Corner | WNS | TNS | Cells | Area | Flops |
|---|---|---|---|---|---|
| TT (0.70 V, 25 °C) | **−1548.23 ps** | −5,717,962 ps | 91,647 | 10,532.6 µm² | 15,965 |
| SS (0.63 V, 100 °C) | **−2840.23 ps** | −12,452,029 ps | 91,831 | 10,542.5 µm² | 15,965 |

TT worst path: 65 combinational gates (plus launch/capture flops), data arrival
2523.35 ps against a required 975.12 ps. Required time already includes a 24.88 ps
library setup time on a 1000 ps clock. The E0 netlist names the startpoint `_167760_`
(`build/e0_sta_TT.log`); in the name-preserving equivalent it is `_166972_`, whose D
input is `u_riscv_core_branch_unit.i_branch_unit_srcB[3]`
(`build/riscv_core_top_e0_TT_named.v:526367-526374`). The path runs through the
branch-unit cone. Cell counts exclude 123 `$scopeinfo` markers; area is the liberty
cell area. The 4/4 cache data arrays are present: 4,096 flops per cache = 512 B each.

## Pass rule

The plan's E0 gate is logic-only WNS better than −20 % of the period, i.e. > −200 ps.
**Both corners fail**: TT is 7.7× the allowed miss, SS is 14.2×. The 1 ns target is
missed by 1.55 ns at TT and 2.84 ns at SS with no wire delay at all.

## Reading

This is a logic-depth result, not a wire or floorplan result. The WNS cone is 65
complex gates deep; at ~20 ps per gate that is already ~1.3 ns before sizing and
slew, and the mapped result is 2.52 ns. The current microarchitecture, synthesized
as-is, is roughly a 0.4 GHz design at TT and 0.35 GHz at SS on a 7 nm-class stack —
about 14–16× faster than the 180 nm test chip's 40 ns, not 40×.

E0 rules out the core **as-is**; it does not rule out pipelining the branch-unit
cone, which is the first thing an E3 microarchitecture pass should try. (A separate
default-synthesis check found a 210-level M/D path; that run did not use the E0
mapping constraints, so it is not used as a claim about the E0 netlist.)

Per the decision review's rule, E0 failing means: stop the 7 nm question and finish
the 180 nm test chip. Do not start G1/E3.

## Reproduce

Check out the RTL from the commit E0 ran at: `0bb7b15`.  The branch tip has
later RTL, and the E0 scripts do not list the modules that RTL adds, so
synthesis fails there.  The runner and scripts stay at the branch tip.

    cd C:/Users/kubew/grx930-n7
    git checkout 0bb7b15 -- c930/asic_gf180mcu/openlane2_rtl/src
    bash c930/asic_n7/run_e0.sh

The runner mounts this worktree at `/work`, uses
`openroad/orfs@sha256:f9aecc32b6c4557b4744998ac249704057c9962327a0437b569736573cb001a3`,
reads ASAP7 from `c930/asic_n7/asap7/`, and runs synth + STA for TT and SS. It
propagates a failed synthesis instead of timing a stale netlist.

ASAP7 PDK (lib, LEF, config) is installed in the worktree. Yosys and OpenROAD are not
copied into it; they come from the pinned Docker image, so the runner requires Docker.
The exact `E0_LIBS` list is in `run_e0.sh`; the manifest records the RTL and library
hashes.

## Caveats

- Zero wire load and an ideal clock are optimistic. P&R adds wire delay, although
  sizing and buffering can recover some of the gate delay seen here.
- RVT only. LVT/SLVT is unmeasured; even a 30 % gain would not close a 2.8× miss.
- No retiming or pipelining was applied; that is a microarchitecture change, outside E0.
- Cell count is delay-mapped, not area-mapped; an area map would be smaller and slower.
- E0 uses the core's default reset PC; the test chip overrides `CORE_RESET_PC` to
  0x10000. This is a reset-vector constant, not the measured branch-unit path.
- The 180 nm record (125,210 cells / 33,856 flops) is the full `grx930_test_chip`,
  not the core. The cell comparison is therefore not like-for-like: the 180 nm figure
  includes extra logic, so the 7 nm ratio looks better than a core-to-core comparison
  would. The 2.1× flop gap is not explained by this run.
