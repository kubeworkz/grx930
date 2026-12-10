# Core E0b — divider and result-select retiming screen, 2026-12-09

Subject: `riscv_core_top` with the two-cycle target adder, balanced branch
comparator and retimed divider. Same ASAP7 RVT NLDM, Yosys 0.68, ABC 1 ns
target, OpenROAD ideal clock, zero wire, 1 ns period, 15 % I/O, 4/4 cache index
widths as E0. TT is 0.70 V, 25 °C; SS is 0.63 V, 100 °C.

## 2026-12-10 addendum: dead alignment-check removal

This addendum supersedes the RTL change, screen result and verdict below.  The
branch-alignment check tested `target[0]`, which is always zero: the branch
immediate has bit 0 cleared, and JALR clears it by ISA.  The dead logic is now
removed from the final RTL.

### RTL change

- `instr_addr_miss_ex` and `ex_target_lsb` are deleted.
- `riscv_core_branch_unit` no longer has `i_branch_unit_targetPC` or
  `o_branch_unit_addr_mismatch`.
- `i_csr_unit_instr_addr_misaligned` is tied to `1'b0`.
- The canonical `rv64imac/RTL` files and the GF180 mirror
  `c930/asic_gf180mcu/openlane2_rtl/src` carry the change together.
- The archived
  `rv64imac/RTL/Branch_Predicition/TOP WITH BRANCH PREDICTION/riscv_core_top.sv`
  is updated to match the new branch-unit interface; it is not in a build list.
- The separate FPGA (`rv64imac/FPGA/src`) and
  `c930/asic_gf180mcu/ws/template` copies are outside this ASIC flow and are
  unchanged.

A straight removal made the screen worse: TT WNS −1103.30 ps and SS
−2185.96 ps, against the retimed −775.58/−1649.02.  The dead logic changed the
ABC mapping and exposed long ripple paths.  The final RTL therefore uses the
existing prefix adders on three result paths:

- `riscv_core_booth.sv`: the 64-bit accumulator add is a 65-bit Kogge-Stone
  add.
- `riscv_core_mul_out.sv`: the 128-bit `~product + 1` negate is two 65-bit
  prefix adds; the low carry feeds the high half.
- `riscv_core_alu.sv`: the 64-bit add/subtract is a 65-bit prefix add.

These three changes are functionally equivalent to the previous arithmetic.

### Screen result after the removal

| Corner | WNS | TNS | Area | Retimed before removal | WNS change | Removal only |
|---|---:|---:|---:|---:|---:|---:|
| TT | **−852.69 ps** | −3,076,548.25 ps | 10,714 µm² | −775.58 ps | −77.11 ps | −1103.30 ps |
| SS | **−1796.75 ps** | −9,184,549 ps | 10,721 µm² | −1649.02 ps | −147.73 ps | −2185.96 ps |

The three path fixes recover 250.61 ps at TT and 389.21 ps at SS against the
removal-only screen.  Against the E0 baseline before the result-select change
(−1155.16/−2247.57), the final RTL keeps +302.47 ps at TT and +450.82 ps at SS
of the +379.58/+598.55 ps gain.  The exact retimed numbers are not reached:
the remaining 77.11 ps at TT and 147.73 ps at SS are the mapping cost of
deleting the dead logic.  Area is 7 µm² smaller at both corners.

Both corners still fail the E0b pass rule of zero-wire WNS at least −200 ps:
TT misses by 652.69 ps and SS by 1596.75 ps.  G1 stays closed.

### 2026-12-10 limiter classification

The final flat screen was repeated with the flat script.  The same RTL was
also run with the named script; a separate `src`-attribute netlist names the
cone.  That netlist uses the flat cell numbers, so a name from it can be read
against the flat log.

#### Flat-path check

The re-run flat TT log names the worst path `_182296_` -> `_181601_`
(−852.69 ps).  The named log names the same path `_181366_` -> `_180671_`.
All 49 cell/pin pairs in the two path lists differ by exactly +930 in the
Yosys private-name index; both clock pins are in that count.  Every stage has
the same type, pin, slew, cap, fanout and delay.  The two logs are one path.
The first two paths match at −852.69 ps and −816.66 ps.

`build/riscv_core_top_e0b_TT_attr.v` is the attribute twin of the flat
netlist.  After the `(* ... *)` lines are removed, it equals
`build/riscv_core_top_e0b_TT.v` line for line.  It names the flat cells:

- `_182296_` is a `riscv_core_booth` register
  (`riscv_core_booth.sv:39.1-55.6`).  It is one bit of the 7-bit `cnt_reg`
  group `_182295_`..`_182301_`; `_182301_` has `SETN` tied to reset, which
  matches the counter reset value 64.  The cone starts with `_102971_` (AND5
  of `_004971_`..`_004975_`), `_102973_` (AND3 of `_003124_`, `_004976_`,
  `_047410_`) and `_125825_` (OR5); these gates form the `cnt_reg`
  zero-compare cone.
- `_181601_` is a `riscv_core_pipe` register
  (`riscv_core_pipe.sv:26.1-43.4`).  Its QN output (`_008330_`) goes through
  an inverter (`_092740_`) and a buffer (`_092741_`) to
  `mem_read_address[59]`.  Its D pin is the Y pin of `_128151_`, an OAI22
  gate on `A1 _048972_`, `A2 _062530_`, `B1 _062537_`, `B2 _064890_`.
  `_048972_` is a buffer of `_008330_`, the same flop's QN, so `A1` is the
  feedback.  `_062530_` and `_062537_` are buffered control nets
  (`_043126_`, `_043130`), and each buffer copy drives 10 loads, so they are
  the shared select.  `_064890_` drives no other pin.  The path arrives at
  `B2`, the per-bit side, not at the shared select.

`_181366_` in the attribute netlist carries
`riscv_core_non_restoring.sv:66.3-92.8` with `D _024440_` and `QN _007963_`.
That is not the cell on this path: the named `_181366_` has `D _027431_` and
`QN _004972_`, the same connections as the flat `_182296_` (booth).  The name
is the same, the cell is not.

#### SS-path check

The SS log names the worst path `_182508_` -> `_181813_`, at −1796.75 ps
(arrival 2755.14 ps, required 958.39 ps).
`build/riscv_core_top_e0b_SS_attr.v` is the attribute twin of the SS netlist.
After the `(* ... *)` lines are removed, it equals
`build/riscv_core_top_e0b_SS.v` line for line (617,681 lines).

- `_182508_` has the same source block as the TT startpoint
  (`riscv_core_booth.sv:39.1-55.6`), and its QN is the same net `_004972_`.
  It is the same booth `cnt_reg` bit.
- `_181813_` has the same source block as the TT endpoint
  (`riscv_core_pipe.sv:26.1-43.4`), and its D is the same net `_024073_`.
  Its QN `_008330_` goes through an inverter (`_092844_`) and a buffer
  (`_092845_`) to `mem_read_address[59]`.
- The D pin of `_181813_` is the Y pin of `_128319_`, an OAI22 gate on
  `A1 _049093_`, `A2 _062652_`, `B1 _062658_`, `B2 _065007_`.  `_049093_`
  is a two-buffer copy of `_008330_`, the same flop's QN, so `A1` is the
  feedback.  `_062652_` (from NAND2 `_043234_`) and `_062658_` (from OR3
  `_043238_`) are buffered controls with 10 loads each, so they are the
  shared select.  `_065007_` drives only this pin.
  The path enters the per-bit side, as at TT.

Both path tables have the same 45 gates (47 pin rows from the startpoint QN
to the endpoint D).  The gate type is the same at every stage except three
drive strengths: SS uses `AND4x2`, `AND3x2` and `NOR3x2` where TT uses
`AND4x1`, `AND3x4` and `NOR3x1`.  One cone limits both corners.

At both corners the limiter is the booth counter compare cone into the
per-bit data side of the address pipe stage.  It is not the `div_out` negate,
and it is not the stage enable.  The compare is `_102971_`, `_102973_` and
`_125825_` at TT (`_103144_`, `_103146_` and `_125998_` at SS); the rest of
the path is a long combinational cone that ends at the endpoint data pin,
which this check does not classify.  The `div_out` cut below was measured on
a different cone; its regression does not classify the flat limiter.  The
registered-negate next candidate is not supported.

#### Divider `div_out` cut (measured, reverted)

A cut replaced both ripples in the named `div_out` cone with the existing
65-bit Kogge-Stone subtractor (`0 - value`, `sub=1`).  The divider unit test
passed:

    E0B_DIV_CHECK checks=15 errors=0

The screen got worse at both corners:

| Corner | WNS before | WNS after the cut | Change | TNS after the cut | Area |
|---|---:|---:|---:|---:|---:|
| TT | −852.69 ps | −904.31 ps | −51.62 ps | −3,221,341.50 ps | 10,735 µm² |
| SS | −1796.75 ps | −1872.52 ps | −75.77 ps | −9,167,771.00 ps | 10,742 µm² |

The saved cut log has the summary only.  The RTL is reverted in both trees.

#### Booth-product cut (measured, reverted)

A cut added a `DONE` state to the booth.  The product now comes from
`{accumulator_reg, multiplier_reg}`, `done` is one cycle later, and every
multiply takes one more cycle.  The counter compare no longer gates the
product.

Both corners got worse, so the cut is not kept:

| Corner | WNS before | WNS after the cut | Change | TNS after the cut | Area |
|---|---:|---:|---:|---:|---:|
| TT | −852.69 ps | −1135.82 ps | −283.13 ps | −2,928,960.50 ps | 10,703 µm² |
| SS | −1796.75 ps | −2230.61 ps | −433.86 ps | −8,546,659.00 ps | 10,710 µm² |

The new TT path runs `_183916_` -> `_181357_` and takes 2109.85 ps.  The SS
first path is `_184126_` -> `_181567_`.  The limiter moved to the register at
`_183916_` and the cone after it, and that cone is slower.  The RTL is
reverted in both trees.

#### Result-register cut (measured, reverted)

The booth-product cut was re-run with a register on the multiplier result.
`mul_result` is registered when the booth pulses done, and the control FSM
sees the delayed done, so every multiply takes one more cycle.  The split is
at `mul_out`, before the mul/div and result muxes.  The patch is
`build/e0b_nextcut.patch`.

The booth, divider and mul_div tests pass:

    BOOTH_PREFIX checks=206 errors=0
    E0B_DIV_CHECK checks=15 errors=0
    MUL_DIV_PREFIX checks=290 errors=0

Both corners still got worse than the baseline:

| Corner | WNS before | WNS after the cut | Change | TNS after the cut | Area |
|---|---:|---:|---:|---:|---:|
| TT | −852.69 ps | −1067.80 ps | −215.11 ps | −3,443,561.50 ps | 10,778 µm² |
| SS | −1796.75 ps | −2115.66 ps | −318.91 ps | −9,121,092.00 ps | 10,785 µm² |

The new TT path runs `_185498_` -> `_183696_` and takes 2043.90 ps.  The SS
first path is `_185738_` -> `_183936_` and takes 3072.12 ps.  The register
split the `_183916_` cone, but the cone `_185498_` -> `_183696_` is now the
limiter.  The cut netlist has no attribute twin, so this report does not name
the source of `_185498_` or `_183696_`.  The RTL is reverted in both trees.

The screen re-run after each revert confirms the committed baseline: TT
−852.69 ps, SS −1796.75 ps, area 10,714/10,721 µm².

Next step: re-apply `build/e0b_nextcut.patch`, synthesize the TT attribute
netlist, and name `_185498_` and `_183696_` before the next cut.  The
register left a 2043.90 ps tail.  The stage enable and the registered negate
in `div_out` are not the next cut.

Artifacts: `build/e0b_divcut_run.log`, `build/e0b_div_check_divcut.log`,
`build/e0b_sta_TT.log`, `build/e0b_sta_TT_named_new.log`,
`build/riscv_core_top_e0b_TT.v`, `build/riscv_core_top_e0b_TT_attr.v`,
`build/e0b_sta_SS.log`, `build/riscv_core_top_e0b_SS.v`,
`build/riscv_core_top_e0b_SS_attr.v`, `build/e0b_synth_SS_attr.ys`,
`build/e0b_boothreg_run.log`, `build/e0b_boothreg_sta_TT.log`,
`build/e0b_boothreg_sta_SS.log`, `build/e0b_nextcut_run.log`,
`build/e0b_nextcut_sta_TT.log`, `build/e0b_nextcut_sta_SS.log`,
`build/e0b_nextcut_booth_check.log`, `build/e0b_nextcut_div_check.log`,
`build/e0b_nextcut_muldiv_check.log`, `build/e0b_nextcut.patch`.

Current `build/e0b_sta_TT.log` SHA-256:
`1e7c96a0b3cc7312bcf7ea097bfa319b751f84fa57cd452d1b2ff8736b22b13d`;
`build/riscv_core_top_e0b_TT.v` SHA-256:
`52c8ebeba85da46fa8a1157ca85ad9a8b77070c751bd53428978aa823ed0f078`.
`build/e0b_sta_SS.log` SHA-256:
`2f1f93b4561775b9c13f3172d1dcd3665c769c01a10aaf05911b65a997455c4c`;
`build/riscv_core_top_e0b_SS.v` SHA-256:
`4e832c405c64948438b9d618f6f7eb0e8784e544760eb7677bf3164dff889e1d`;
`build/riscv_core_top_e0b_SS_attr.v` SHA-256:
`b154f3ed20d6c7eb5f4646ed9c027bbfe672e60777e2b32a72eea2d24d28a912`.

### Functional checks

    BOOTH_PREFIX checks=206 errors=0
    MUL_DIV_PREFIX checks=290 errors=0
    ALU_PREFIX checks=4504 errors=0
    STATIC_PASS
    TOP_TIE_PASS
    BRANCH_CSR_PASS checks=4545

The booth test drives random and edge 64x64 products through
`riscv_core_booth`.  The multiplier test drives MUL/MULH/MULHSU/MULHU/MULW
through `riscv_core_mul_div`.  The ALU test covers every control value in
64-bit and word form.  The canonical full-SoC compile
`make build/tb_c930_soc.vvp` exits 0.

The focused branch/CSR test (`probes/tb_e0b_branch_csr.sv`, run by
`probes/run_e0b_branch_csr.sh`) checks every branch funct3, enable off, edge
operands and 500 random operand pairs against a reference.  It checks the CSR
trap causes for ebreak (3), ecall (11), illegal instruction (2) and
instruction-address-misaligned (0).  It also builds the old
`taken && target[0]` condition with the CSR input tied to 0 and checks that no
trap is taken.  It then drives the same condition into the CSR input and checks
cause 0, so the no-trap case is sensitive to the check.  The script's static
part confirms that the canonical, mirror
and archived tops have no `instr_addr_miss_ex`, `ex_target_lsb`, branch target
or mismatch names, and that the CSR input is tied to `1'b0`.
A Yosys elaboration of the mirror top also checks that the CSR cell's
`i_csr_unit_instr_addr_misaligned` connection is the constant `1'b0`; it fails
if the old net returns.  The script generates the Yosys script from
`scripts/e0b_synth_TT.ys` at run time, so the file list stays in step with the
screen.  The simulation is unit-level; the top tie is checked by source
inspection and Yosys elaboration, not a full-core simulation.

The full 106-case `tb_c930_soc` sweep was not completed after the removal.
The last complete sweep (`build/tb_c930_soc_retimed.log`) predates both the
result-select change and this removal.  The final partial run
(`c930/build/tb_c930_soc_final_partial.log`) reached 3 `[TEST]`, 1 `[PASS]`
and 0 `[FAIL]` before it was stopped.  The branch/CSR removal and the three
arithmetic changes are compile-checked and unit-tested, not end-to-end proven.
The focused branch/CSR test covers the removed check and the CSR trap causes at
unit level.

### Artifacts

- `probes/tb_e0b_booth_prefix.sv`, `build/e0b_booth_prefix_check.log`
- `probes/tb_e0b_mul_div_prefix.sv`, `build/e0b_mul_div_prefix_check.log`
- `probes/tb_e0b_alu_prefix.sv`, `build/e0b_alu_prefix_check.log`
- `probes/tb_e0b_branch_csr.sv`, `probes/run_e0b_branch_csr.sh`,
  `build/e0b_branch_csr_check.log`
- `probes/e0b_top_tie.ys`, `build/e0b_top_tie.json`,
  `build/e0b_top_tie_yosys.log`
- `build/e0b_final3_run.log`, `build/e0b_sta_TT.log`, `build/e0b_sta_SS.log`
- `build/riscv_core_top_e0b_TT.v`, `build/riscv_core_top_e0b_SS.v`

SHA-256 after the removal:

    3fb8e6231a70c26a43b6a01914a7141d443843030965d0325fc8ccf29a0e7082  rv64imac/RTL/riscv_core_top.sv
    f6b53b981e526ed1069e4dc44402c20bef961b03629522dd9dfe7bba2453aff3  c930/asic_gf180mcu/openlane2_rtl/src/riscv_core_top.sv
    a1863e75c24a0ab1232d0f2b61d720bdadac9a6b6456abc387aa83561cb1ccc1  both riscv_core_branch_unit.sv
    374cc1e8fd05a0a7af1b89662acff1117c68aac614837ed13819fb61e9992666  both riscv_core_booth.sv
    bd3f025a1fc258b64d15bd76f62a9892c15d85e9a0a72b0daaa8ae9615f42b72  both riscv_core_mul_out.sv
    cd16a2fd045ca60c1bf87a3aee5246a89c452c31665cf0c5e96f06847349cc51  rv64imac/RTL/riscv_core_alu.sv
    931dc8203ee09cba7013efec9fe0dd899efa76044e6f79f85d3e2cc8b568f37a  c930/asic_gf180mcu/openlane2_rtl/src/riscv_core_alu.sv

### Verdict

The dead branch-alignment check is removed from the final RTL.  The removal
plus the three prefix-adder fixes gives TT −852.69 ps and SS −1796.75 ps.
That keeps most, not all, of the result-select timing gain: 77.11 ps at TT and
147.73 ps at SS are lost to the changed synthesis mapping.  E0b still fails
both corners and G1 stays closed.


## RTL change

> Historical section.  Superseded by the 2026-12-10 addendum above.

The first change targets the divider part of the ALU result path. The target
adder and the comparator were not changed again.

- `riscv_core_add65_prefix.sv`: new 65-bit Kogge-Stone add/subtract unit. The
  non-restoring accumulator needs the extra sign bit.
- `riscv_core_non_restoring.sv`: the divisor is registered at issue; the
  64-bit ripple add/subtract is replaced by the prefix unit; the raw quotient
  and remainder are registered after the last divide step; a separate cycle
  corrects the remainder; a final cycle presents `done` and the result. The
  final positive-remainder case no longer reloads the previous accumulator.
  Division takes two cycles longer, and the control FSM waits on
  `o_non_restoring_done`. The quotient output register is retained: removing it
  made the synthesised WNS worse.
- `riscv_core_div_in.sv`: the 32-bit word complements are zero-extended before
  `+1`, and `REMW` selects from the word sign bits. Before these fixes, a
  negative or dirty-upper word operand used the wrong sign; the directed
  `E0B_DIV_CHECK` catches both cases.
- The canonical `rv64imac/RTL` files and the tapeout mirror
  `c930/asic_gf180mcu/openlane2_rtl/src` were changed together. The E0b file
  lists, `c930/asic/synth_yosys.ys`, `c930/asic/librelane/config.yaml`,
  `c930/asic_gf180mcu/synth_gf180mcu.ys` and
  `c930/asic_sky130_test_chip/config.json` include the new prefix module.

The previous hierarchy-preserving run showed why this cone was selected: TT
and SS worst paths started at `alucontrol_id_ex` and ran through
`riscv_core_non_restoring` and `div_out` to the EX/MEM result register. This
change cuts that path at the registered divisor, the prefix adder and the
quotient/remainder output registers.

## Result-select/CSR change

> Historical section.  Superseded by the 2026-12-10 addendum above.

The post-divider TT and SS screens still failed in the result-select/CSR cone.
The hierarchy-preserving path started at `u_riscv_core_pipe_resultsrc_mem_wb`
and reached the CSR trap-PC register through the WB forwarding mux, the ALU,
the branch-target mux and the branch unit. The branch-target mux was only
needed for the target-alignment check, not for the branch decision.

- `riscv_core_top.sv`: the branch unit now gets a direct `ex_target_lsb`.
  For a branch it is `pc_plus_imm[1:0]`; for a JALR it is
  `src_a_ex[1:0] + src_b_ex[1:0]`. Neither value passes through the full ALU
  result or the `mux_to_stg2` target mux.
- `instr_addr_miss_ex` is now `id_ex_pipe_branch && ex_target_lsb[0]`, not the
  64-bit branch comparator output. This keeps the original branch-only
  exception behavior. JAL/JALR misalignment is outside this check, as it was
  before this change.
- The canonical `rv64imac/RTL` file and the GF180 mirror
  `c930/asic_gf180mcu/openlane2_rtl/src/riscv_core_top.sv` carry the change
  together. The branch unit's now-unused mismatch output is left open.

An attempt to register the WB forwarding mux and an attempt to split the
multiplier two's-complement correction were both measured and reverted because
they made the TT screen worse.

## Functional checks

> Historical section.  Superseded by the 2026-12-10 addendum above.

The earlier target/comparator checks still pass:

    BRANCH_CORE_PASS checks=20013
    TARGET_ADDER_PASS checks=2002

The divider was checked with Icarus Verilog:

    DIV_RANDOM checks=200 errors=0
    E0B_DIV_CHECK checks=15 errors=0

`DIV_RANDOM` drives the non-restoring unit with 200 unsigned dividend/divisor
pairs and fixed edge vectors. `E0B_DIV_CHECK` checks signed and unsigned
DIV/REM, the W forms, dirty upper 32-bit halves, word-sign selection and
division by zero through `riscv_core_mul_div`. Its source is
`probes/tb_e0b_div_check.sv`.

The full `tb_c930_soc` sweep passed against the divider RTL before the
result-select/CSR change. From `c930`: 

    make soc > build/tb_c930_soc_retimed.log 2>&1

Icarus rebuilt `build/tb_c930_soc.vvp` from the current `CORE_RTL` source list
and ran all 106 GEMM cases (68 directed, 38 randomized) plus 16 FP special
checks. The log has 122 `[PASS]` lines, zero `[FAIL]` lines, no watchdog
trigger, and ends with `[PASS] all SoC NPU tests passed`; `make` exited 0 after
1,080,000 simulated cycles. The startup still prints the pre-existing
non-fatal `sw/boot.hex` missing-file message from `c930_bootrom`; the testbench
preloads `sw/npu_prog.hex` and the complete sweep passes.

After the result-select/CSR change, Icarus rebuilt the same SoC from the current
canonical RTL and a two-case smoke passed: `M=1 N=1 K=1` and `M=1 N=4 K=4`.
The smoke log ends with `[PASS] timing-change SoC smoke` and `vvp` exited 0.
The complete 106-case sweep was not rerun after this change.

## Screen result

> Historical section.  Superseded by the 2026-12-10 addendum above.

Command, from `c930/asic_n7`:

    bash run_e0b_core.sh

| Corner | WNS | TNS | Area | Before this change | WNS gain | TNS gain |
|---|---:|---:|---:|---:|---:|---:|
| TT | **−775.58 ps** | −2,986,561 ps | 10,721 µm² | −1155.16 ps / −4,456,832.5 ps | +379.58 ps | +1,470,271.5 ps |
| SS | **−1649.02 ps** | −8,144,507 ps | 10,728 µm² | −2247.57 ps / −10,577,335 ps | +598.55 ps | +2,432,828 ps |

Both corners still fail the E0b pass rule of zero-wire WNS at least −200 ps:
TT misses by 575.58 ps and SS by 1449.02 ps. Area is 17 µm² larger at TT and
19 µm² larger at SS. No G1 place and route was started.

The screen reads the GF180 mirror top. The SoC smoke reads the canonical
`rv64imac/RTL` top. The two tops differ in pre-existing logic, so the timing
numbers apply to the mirror and the smoke applies to the canonical source.

## Post-change path

> Historical section.  Superseded by the 2026-12-10 addendum above.

The final flat TT screen has WNS −775.58 ps and TNS −2,986,561 ps. The
branch-target alignment path is removed from the critical cone. The final flat
screen is limited by another path; this report does not name the final flat
startpoint. The flat number above is the signoff value.

Do not change the target adder or the comparator for this result. The next
timing work should target the multiplier result path.

## Artifacts

> Historical section.  Superseded by the 2026-12-10 addendum above.

- `scripts/e0b_synth_TT.ys`, `scripts/e0b_synth_SS.ys`
- `scripts/e0b_synth_TT_named.ys`, `scripts/e0b_synth_SS_named.ys`
- `scripts/e0b_synth_TT_hier.ys`, `scripts/e0b_synth_SS_hier.ys`
- `scripts/e0b_sta.tcl`, `run_e0b_core.sh`
- `probes/tb_e0b_div_check.sv`
- `build/e0b_2bit_run.log`
- `build/e0b_synth_TT.log`, `build/e0b_synth_SS.log`
- `build/e0b_sta_TT.log`, `build/e0b_sta_SS.log`
- `build/e0b_div_rand_test.log`, `build/e0b_div_check.log`
- `build/riscv_core_top_e0b_TT.v`, `build/riscv_core_top_e0b_SS.v`
- `c930/build/tb_soc_smoke.log`
- `rv64imac/RTL/riscv_core_non_restoring.sv`
- `rv64imac/RTL/riscv_core_add65_prefix.sv`
- `rv64imac/RTL/riscv_core_div_in.sv`
- `rv64imac/RTL/riscv_core_top.sv`
- `c930/asic_gf180mcu/openlane2_rtl/src/riscv_core_top.sv`

SHA-256:

    e1e3fe0f6f67dcdf7e213bd7db8889359a30c34b98942bb9f58f9ea0bec70529  e0b_synth_TT.log
    2cdc41e1175c81d3e0251484b0801d4b1bda9b2e1517fb408c4226c07d0e2935  e0b_synth_SS.log
    760b87ffddf332a70a82edd0ca0aa882501f6105a15983609aeb2ae4616ca51d  e0b_sta_TT.log
    f9f4e50e60cd0215edeae854fca7afc92911801d67feaa1b111b316cac1b803b  e0b_sta_SS.log
    1a0960417cba162d2b1f5ac8faf451fe89dbd72a8e388b35671464e9e404a18f  riscv_core_top_e0b_TT.v
    c92f66a34ce8de37444eb1494124af8360f654e7e93ab18f385969d20e97a4e7  riscv_core_top_e0b_SS.v
    0cd7d70bddf76e396804ce3272582275419cff184cbb1dd88cd8acd6cd943d53  tb_soc_smoke.log
    98c192f187b2a6432788ecde73d609af4028eef04f732605584d6d8d32c46442  rv64imac/RTL/riscv_core_top.sv
    e5bb93834efee0e3765e5b6bec7e7a43d35671ebfce2ca3f004da2a8c0f7d25a  c930/asic_gf180mcu/openlane2_rtl/src/riscv_core_top.sv
    cc6004df94044163325db37d513a6c1ed2e87e462b87c702866402cd616dda4f  rv64imac/RTL/riscv_core_non_restoring.sv
    d209014ff71b29e04fcd0343bb8f81d68e559cf0535d98cbfb67dd73ed4670b4  rv64imac/RTL/riscv_core_add65_prefix.sv
    1ec87b1404f699f485ca2e22575a4276e3c06277c5441c621b0f7eb0195c46b0  rv64imac/RTL/riscv_core_div_in.sv
    9fa4e7d79cd79ae21e717e584bf417e1f779e8d081fc6d8df2335bb9d15c70ae  e0b_div_rand_test.log
    302563f909746ad9e9db8a6bc173bad26a80b069a82bf67855d028e6ab0f50c1  e0b_div_check.log

## Verdict

> Historical section.  Superseded by the 2026-12-10 addendum above.

Core E0b **fails** the zero-wire screen at both corners. The result-select/CSR
change removes the former worst path and improves WNS by 379.58 ps at TT and
598.55 ps at SS; TNS improves by 1,470,271.5 ps and 2,432,828 ps. The core is
still 575.58 ps behind at TT and 1449.02 ps behind at SS. The target adder and
comparator were not changed. The branch-target alignment path is no longer the
critical path; the remaining limiter is not classified in this run. E0b is not
a pass, G1 stays closed, and no place and route is authorized.
