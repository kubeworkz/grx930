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

#### Result-register cut (measured, reverted)

A second cut adds a `mul_result_q` result register.  Both corners got
worse, so the cut is not kept:

| Corner | WNS before | WNS after the cut | Change | TNS after the cut | Area |
|---|---:|---:|---:|---:|---:|
| TT | −852.69 ps | −1067.80 ps | −215.11 ps | −3,443,561.50 ps | 10,778 µm² |
| SS | −1796.75 ps | −2115.66 ps | −318.91 ps | −9,121,092.00 ps | 10,785 µm² |

The new TT path runs `_185498_` -> `_183696_` and takes 2043.90 ps.  The SS
first path is `_185738_` -> `_183936_` and takes 3072.12 ps.  The register
split the `_183916_` cone, but the cone `_185498_` -> `_183696_` is now the
limiter.  Both paths are one cone: `booth.state_reg[1]` ->
`mul_result_q[63]`.

The TT attribute netlist is a twin of the flat netlist: strip the `(*`
attribute lines and the two files are equal.  The endpoint is proven:
`_183696_` is `mul_result_q[63]`.  The register `src` is
`c930/asic_gf180mcu/openlane2_rtl/src/riscv_core_mul_div.sv:76.1-87.8`
in the cut file (`build/e0b_nextcut.patch`; the reverted baseline has the
`riscv_core_mul_div_ctrl` instance at those lines).  The `D` pin is
`_029694_` and the `QN` pin is `_002846_`; `_163208_` uses the same two
nets.

The startpoint is also proven.  `_185498_` is the booth FSM bit
`state_reg[1]`.  `_185497_` is `state_reg[0]` and resets to 1.  The
synthesized reset code is therefore `state_reg[0]=1, state_reg[1]=0`.
`_185498_` is 0 in the reset state.  These flops have no `src`.  An
attribute probe proves the names.  The proof has two steps.  A diagnostic splits the named
register bus and maps each bit to the flop auto name.  A normal-flow run
then sets the `probe_reg` attribute on that auto name after mapping.  Strip
the `probe_reg` lines and the probe netlist is byte-identical to the cut
attribute netlist
(`build/probe/riscv_core_top_e0b_TT_boothstate_attr.v`).  The attribute
then names the cut cell directly.

A second probe sets `probe_reg` on all 64 `mul_result_q` bits.  It names
`_183696_` as `mul_result_q[63]`.  The stripped netlist is byte-identical
to `build/riscv_core_top_e0b_TT_attr_nextcut.v`
(`build/probe/riscv_core_top_e0b_TT_mulresult_attr.v`).

The same method proves the SS path.  The SS startpoint `_185738_` is
`booth.state_reg[1]`, with `D(_000005_)` and `QN(_016256_)`; the TT
startpoint uses the same two nets.  `_016256_` drives the `NOR2`
`_153859_`, the SS twin of the TT path's `_153645_`.  The SS endpoint
`_183936_` is `mul_result_q[63]`, with `D(_029694_)`, the Y pin of
`_163457_`; the TT `_183696_` uses the same `D` and `_163208_` uses the
same Y.  The SS probe sets 66 attrs and keeps the cut area 10,784.928 µm².
The SS cut flat netlist was restored, so there is no byte-identical plain
reference; the path links and the area are the check.  They match
`build/e0b_nextcut_sta_SS.log`: `_185738_/QN` -> `_153859_` and
`_163457_/Y` -> `_183936_/D`
(`build/probe/riscv_core_top_e0b_SS_probe_attr.v`).

The TT and SS limiters share one cone: `booth.state_reg[1]` ->
`mul_result_q[63]`.  The startpoint and endpoint bits are equal, and the
first and last gates use the same nets `_016256_` and `_029694_`.  The
mapping differs (TT `_153645_`/`_163208_`, SS `_153859_`/`_163457_`), but
both netlists carry the same RTL cone, mapped differently.  This shared
cone is the target for the next cut.  Measure the cut on both corners.

The same two-step probe proves `multiplier_reg[18]` is `_183115_`
(`build/probe/riscv_core_top_e0b_TT_probe2_attr.v`).  That cell is
not on the 2043.90 ps path.  The earlier note that `_016256_` reaches
`_092162_[18]` was wrong: `_092162_` is an adder sum bus, not the
multiplier register.  `_016256_` drives the NOR/OR tree into the
`mul_result_q` data mux.  The limiter runs from the booth FSM state bit to
the `mul_result_q` mux, not from the booth product register.  That cut is
reverted; the state-select cut below is kept.

The screen re-run after each revert confirms the committed baseline: TT
−852.69 ps, SS −1796.75 ps, area 10,714/10,721 µm².

#### State-select cut (measured, kept)

The DONE state no longer selects the booth product.  The held
`{accumulator_reg, multiplier_reg}` pair drives the product in every
state, and the DONE state only asserts done.  The result register
`mul_result_q` captures on `mul_done`.  The old path from `state_reg[1]`
to `mul_result_q[63]` is no longer the limiter; the state bit now only
enables the result register.

Both corners improve at the worst negative slack:

| Corner | WNS before | WNS after the cut | Change | TNS after the cut | Area |
|---|---:|---:|---:|---:|---:|
| TT | −852.69 ps | −779.97 ps | +72.72 ps | −3,152,231.75 ps | 10,745 µm² |
| SS | −1796.75 ps | −1650.49 ps | +146.26 ps | −8,616,823.00 ps | 10,754 µm² |

The WNS improves at both corners, so the cut is kept on the WNS rule.
The TT TNS is 75,683.50 ps worse; the SS TNS is 567,726.00 ps better.
If the keep rule includes TNS, the TT corner fails it.  The E0b pass
rule is unchanged: both corners still miss zero-wire WNS at least
−200 ps (TT by 579.97 ps, SS by 1450.49 ps), so G1 stays closed.

The divider check passes 15 checks with 0 errors.  The multiplier check
passes 290 checks with 0 errors.  The booth unit check passes 206 checks
with 0 errors.  The checks use the canonical `rv64imac` tree; the screen
uses the mirror `c930/asic_gf180mcu/openlane2_rtl/src` tree.  The cut is
kept in both RTL trees.  It keeps the DONE state
and the result register from the earlier cuts and adds the product-select
removal; the earlier standalone versions are reverted.  The cut patch is
`build/e0b_statecut.patch`.

The new TT worst path is `_182218_` -> `_182815_`; the new SS worst path
is `_182496_` -> `_183093_`.  The old `_185498_` -> `_183696_` path is
no longer the limiter.

#### Low-carry cut (measured, reverted)

The probe shows one RTL cone at both corners.  The TT startpoint
`_182218_` and the SS startpoint `_182496_` have the same D and QN nets
(`_023850_`, `_008690_`).  The SS all-register attribute probe names
`_182496_` as `multiplier_reg[1]`; `_182495_` and `_182497_` are
`multiplier_reg[0]` and `[2]`.  The TT endpoint `_182815_` and the SS
endpoint `_183093_` have the same D and QN nets (`_027502_`,
`_005038_`); the probe names `_183093_` as `mul_result_q[59]`.  The TT
cells have the same D/QN, so they are the same bits.  The three QNs
`_008688_`, `_008690_`, `_008692_` enter the first gate.  The two long
gate chains map to the `comp_low` and `comp_high` 65-bit Kogge-Stone
adds in `riscv_core_mul_out.sv`.

The cut replaced the high add's carry-in `comp_low[64]` with the exact
flag `low_carry = ~|product[63:0]`.  The low add still supplies the low
result.  The first version used the wrong polarity (`|product`) and the
multiplier check failed 3 MULHSU cases; the corrected cut passes 290
checks with 0 errors.  The saved multiplier log is the corrected run; the
failing run was console output only.  The divider check passes 15 checks
with 0 errors.  The checks use the canonical `rv64imac` tree; the screen
uses the mirror `c930/asic_gf180mcu/openlane2_rtl/src` tree.

Both corners got worse:

| Corner | WNS before | WNS after | Change | TNS after | Area |
|---|---:|---:|---:|---:|---:|
| TT | −779.97 ps | −944.16 ps | −164.19 ps | −3,254,485.75 ps | 10,720 µm² |
| SS | −1650.49 ps | −1907.84 ps | −257.35 ps | −8,732,021.00 ps | 10,729 µm² |

The TT TNS is 102,254.00 ps worse and the SS TNS is 115,198.00 ps
worse.  Area is 25 µm² smaller at both corners.

The target path is no longer the first path.  The new first paths are
`_181147_` -> `_182367_` (TT) and `_181417_` -> `_182637_` (SS); they
are longer than the target path.  Both WNS got worse, so the cut is
reverted.  The RTL is back to the state-select cut; the two `mul_out`
files match the baseline hash
`bd3f025a1fc258b64d15bd76f62a9892c15d85e9a0a72b0daaa8ae9615f42b72`.
The probe log is `build/e0b_lowcarry_probe.log`; the cut patch is
`build/e0b_lowcarry.patch`.  The new first paths are classified below.

#### New first-path classification and next cut

The cut's new first paths are the same RTL cone at both corners:
`_181147_` -> `_182367_` at TT (−944.16 ps) and `_181417_` ->
`_182637_` at SS (−1907.84 ps).  The TT and SS startpoints have the
same D and QN nets (`_023472_`, `_009068_`), and the endpoints have
the same D and QN nets (`_031343_`, `_001197_`), so each pair is the
same RTL bit.

The startpoint is `multiplier_reg[1]`.  The endpoint is
`mul_result_q[63]`.  A new attribute probe on the cut netlist proves
both bits.  The auto-cell map is taken after `synth`, before
`dfflibmap`.  The probe sets the attributes after `dfflibmap`, before
`abc`.  `dfflibmap` preserves the auto-cell names, so the map names
the mapped flip-flops.  The map names every bit of
`multiplier_reg`, `accumulator_reg`, `cnt_reg`, `state_reg`,
`mul_result_q` and `mul_done_q`.  The probe twin has 202 attributes
and is structurally identical to `build/e0b_lowcarry_SS.v` after the
attribute lines are removed.  It names `_181417_` as
`multiplier_reg[1]` and `_182637_` as `mul_result_q[63]`.  The TT
cells have the same D/QN, so they are the same bits.  The earlier
all-register probe applied the attributes after `abc`, where the
auto-cell names no longer match the map; that is why it failed.

The path is booth product -> `mul_out` negate -> `mul_result_q`.  The
low-carry cut replaced the high add's carry-in `comp_low[64]` with
`low_carry = ~|product[63:0]`.  The OR reduction is still in series
with the high add, so the path is now OR reduction -> high add ->
result mux.  The path table has 45 gates at both corners: about 20
for the OR reduction, about 20 for the high add, and 5 for the result
mux.  The cut did not remove the cone; it moved the endpoint from
`mul_result_q[59]` to `mul_result_q[63]`.

Next cut: carry-select the high negate.  Compute
`comp_high_0 = ~product[127:64]` and
`comp_high_1 = ~product[127:64] + 1` in parallel, and select with
`low_carry`: `comp_high = low_carry ? comp_high_1 : comp_high_0`.
The OR reduction and the incrementer run in parallel; the select is
one level.  The path becomes max(OR reduction, incrementer) ->
select -> result mux, instead of OR reduction -> high add -> result
mux.  No extra cycle; `mul_done_q` is unchanged.  The area cost is
one 65-bit incrementer and a 64-bit mux; the high adder is replaced.
The expected gain is the high-add delay (~1.2 ns at SS, ~0.8 ns at
TT).  Measure both corners.

#### Carry-select high-negate cut (measured, reverted)

The next-cut proposal above was measured.  The high negate became a
carry-select: `comp_high_0 = ~product[127:64]` and
`comp_high_1 = ~product[127:64] + 1` are computed in parallel, and
`low_carry = ~|product[63:0]` selects between them.  The change is in
both `riscv_core_mul_out.sv` files.

The checks pass: `E0B_DIV_CHECK checks=15 errors=0` and
`MUL_DIV_PREFIX checks=290 errors=0`.

Both corners got slightly worse:

| Corner | WNS before | WNS after | Change | TNS before | TNS after | Area before | Area after |
|---|---:|---:|---:|---:|---:|---:|---:|
| TT | −779.97 ps | −810.77 ps | −30.80 ps | −3,152,231.75 ps | −3,296,956.75 ps | 10,745 µm² | 10,714 µm² |
| SS | −1650.49 ps | −1690.48 ps | −39.99 ps | −8,616,823.00 ps | −8,993,486.00 ps | 10,754 µm² | 10,719 µm² |

The TT TNS is 144,725.00 ps worse and the SS TNS is 376,663.00 ps
worse.  Area is 31 µm² smaller at TT and 35 µm² smaller at SS.  The
new first paths are `_181086_` -> `_182325_` at TT (−810.77 ps) and
`_181284_` -> `_182523_` at SS (−1690.48 ps).  Both paths have 45
gates: the OR reduction, the high incrementer, the select mux, and
the result mux.  The select mux adds one level after the parallel OR
reduction and incrementer.  The measured regression is consistent
with that extra level: the TT arrival is 1784.15 ps against
1754.69 ps, and the SS arrival is 2648.31 ps against 2607.90 ps.  The cut is reverted; the state-select
cut is kept.  The two `mul_out` files are back to the baseline hash
`bd3f025a1fc258b64d15bd76f62a9892c15d85e9a0a72b0daaa8ae9615f42b72`.
The shared `build/e0b_sta_TT.log`/`_SS.log` and
`build/riscv_core_top_e0b_TT.v`/`_SS.v` now hold the carry-select
run; the state-select copies are the `e0b_statecut_*` files.

The carry-select does not close the gap.  The low-carry, pipeline
and sign-fold cuts followed.  The sign-fold is measured below; its
first full-core M-extension test failed, and the fixed, refactored
version is kept.

#### Registered low-carry pipeline cut (measured, reverted)

The next cut split the 45-gate path across a cycle boundary.  The low
add in `riscv_core_mul_out.sv` drives `o_mul_out_low_carry =
comp_low[64]`.  `riscv_core_mul_div.sv` registers that bit in
`low_carry_q` on `mul_done`, feeds it to the high add's carry-in on the
next cycle, captures `mul_result_q` on the delayed enable
`mul_result_en`, and delays the control FSM's `mul_done_q` by one more
cycle.  The multiply takes one extra cycle.  The intended split was an
estimate of about 20 gates for the low carry and about 25 gates for
the high add plus result mux.

The first implementation connected the low add's 65-bit carry-out
(`o_add65_cout`) instead of `comp_low[64]`; that pin is the carry beyond
bit 64 and is always zero for this add.  The multiplier check caught it
with one MULHSU failure (a = b = 0x8000000000000000) in the console
run; the exact line is saved in
`build/e0b_pipe_muldiv_check_fail.log`.  The corrected cut outputs
`comp_low[64]` and passes `E0B_DIV_CHECK checks=15 errors=0` and
`MUL_DIV_PREFIX checks=290 errors=0`.  The checks are unit-level
through `riscv_core_mul_div`; a full-core multiply smoke with the
one-cycle-later done was not run.  The cut is reverted, so no core-level
test applies to the kept RTL.

Both corners got worse:

| Corner | WNS before | WNS after | Change | TNS before | TNS after | Area before | Area after |
|---|---:|---:|---:|---:|---:|---:|---:|
| TT | −779.97 ps | −825.36 ps | −45.39 ps | −3,152,231.75 ps | −3,299,289.50 ps | 10,745 µm² | 10,698 µm² |
| SS | −1650.49 ps | −1726.70 ps | −76.21 ps | −8,616,823.00 ps | −8,905,320.00 ps | 10,754 µm² | 10,704 µm² |

The TT TNS is 147,057.75 ps worse and the SS TNS is 288,497.00 ps
worse.  Area is 47 µm² smaller at TT and 50 µm² smaller at SS.  The new
first paths are `_180147_` -> `_174320_` at TT (−825.36 ps) and
`_180383_` -> `_175316_` at SS (−1726.70 ps); they are not classified.
The target path is no longer the limiter, and both corners are worse.
The regression may be a mapping effect, not only the extra stage.  The
cut is reverted; the state-select cut is kept.
The two `mul_out` files are back to the baseline hash
`bd3f025a1fc258b64d15bd76f62a9892c15d85e9a0a72b0daaa8ae9615f42b72`.
The shared `build/e0b_sta_TT.log`/`_SS.log` and
`build/riscv_core_top_e0b_TT.v`/`_SS.v` now hold the pipeline run; the
pipeline copies are the `e0b_pipe_*` and
`riscv_core_top_e0b_*_pipe.v` files.

#### Sign-fold into mul_in (measured, fixed, refactored)

The 128-bit negate moved out of `mul_out`.  `mul_in` now selects the
booth operands so the unsigned booth array produces the final
two's-complement product.  For MUL/MULH it negates the multiplicand
when the multiplier is negative.  For MULHSU it keeps the signed
multiplicand and the unsigned multiplier.  For MULHU it keeps both
unsigned.  For MULW it sign-extends the 32-bit multiplicand and uses the
32-bit multiplier magnitude before the same selection.  The booth takes a signed flag.  In the signed case it
sign-extends the multiplicand and the accumulator into the 65-bit add;
in the unsigned case it keeps the zero extension.  The shift uses
explicit sign bits: bit 64 of the add result is the carry in unsigned
mode and the sign in signed mode, and the no-add step shifts in the
accumulator sign for signed mode and 0 for unsigned mode.  The
combinational `carry_reg` variable is gone.  `mul_out` now only selects the low
or high half and sign-extends the MULW result.  The two 65-bit negate
adds and the `comp_product` mux are gone.  The sign inputs on
`mul_out` are removed from the port list and the `mul_div`
connections; the sign bits still feed `div_out`.  The change is in
both RTL trees; `mul_div` adds the `mul_booth_signed` connection.  The
measured run predates the dead-port removal; the removed ports were
unused, so the synthesized logic is unchanged.

The first version kept the logical shift.  The second added the
arithmetic shift but kept the zero-extended accumulator.  Both failed
the same two MULHSU cases (`0xffff...` x `0xffff...` and `0x8000...`
x `0xffff...`); the failing lines are saved in
`build/e0b_signfold_muldiv_check_fail.log`.  The final booth
sign-extends the accumulator in the 65-bit add and shifts
arithmetically in the signed case.  The checks passed:
`E0B_DIV_CHECK checks=15 errors=0`, `MUL_DIV_PREFIX checks=290
errors=0`, `BOOTH_PREFIX checks=206 errors=0`, `BOOTH_SIGNED_PREFIX
checks=2 errors=0`.  The booth check included two direct signed
vectors.  The checks were unit-level and did not include the
`(-1, MAX)` vector; that gap is why they passed the buggy booth.

With the first sign-fold, the full-core directed test failed.
`c930/build/tb_mul_full.sv` boots the SoC with
`c930/build/mul_test.hex`; the image runs 64 M-extension operations
plus the mulw/store deadlock case, and `c930/build/gen_mul_test.py`
computes the reference values.  Test 17,
`mulh(-1, 0x7fffffffffffffff)`, returned `0x7fffffffffffffff` instead
of `0xffffffffffffffff`.  That is the high half of the unsigned
product of the same operands, so the signed path was the failing part.
The log is `c930/build/tb_mul_full_signfold_fail.log`.

The cause was the signed zero-bit path in `riscv_core_booth.sv`.  The
add path shifted `{booth_sum, multiplier_reg}` and sign-extended the
65-bit sum correctly.  The zero-bit path shifted
`{carry_reg, accumulator_reg, multiplier_reg}`, but `carry_reg` is a
combinational variable, not a register: the `always_comb` sets it to
0 at the top of every evaluation.  A zero multiplier bit therefore
shifted the negative accumulator in with a 0 sign bit, which is the
unsigned high half.  The first fix used the accumulator's own sign bit:
`$signed({accumulator_reg[XLEN-1], accumulator_reg, multiplier_reg}) >>> 1`.
The final refactor removes the shift expression and the combinational
`carry_reg` variable.  `add_sign` is `booth_sum[XLEN]`; `shift_sign` is
the accumulator sign in signed mode and 0 in unsigned mode.  The add
step shifts `{add_sign, booth_sum[XLEN-1:1]}` and the no-add step
shifts `{shift_sign, accumulator_reg[XLEN-1:1]}`.  Both produce the
same bits as the fixed shift.  The change is in both RTL trees.  A direct booth run with
`a=0xffffffffffffffff`, `b=0x7fffffffffffffff`, signed now returns
`0xffffffffffffffff8000000000000001`
(`c930/build/tb_booth_case_fixed.log`; the pre-fix run is
`c930/build/tb_booth_case.log`).

The fixed sign-fold passes the full-core directed test: all 64 checks
plus the two store checks, 5452 cycles
(`c930/build/tb_mul_full_signfold_fixed.log`), and the full SoC smoke
passes both GEMM cases and prints `[PASS] timing-change SoC smoke`
(`c930/build/tb_soc_smoke_signfold_fixed.log`, `SMOKE_EXIT=0`).  The
checks also pass at unit level on the fixed tree:
`BOOTH_PREFIX checks=206 errors=0`, `BOOTH_SIGNED_PREFIX checks=3
errors=0` and `MUL_DIV_PREFIX checks=295 errors=0`
(`build/e0b_booth_prefix_check_fixed.log`,
`build/e0b_mul_div_prefix_check_fixed.log`).  The refactored tree passes
the same probes (`build/e0b_booth_prefix_check_refactor.log`,
`build/e0b_booth_prefix_check_refactor_mirror.log`,
`build/e0b_mul_div_prefix_check_refactor.log`) and the same full-core M
test at 5452 cycles (`c930/build/tb_mul_full_refactor.log`).  The
refactored SoC smoke passes both GEMM cases and prints `[PASS]
timing-change SoC smoke` (`c930/build/tb_soc_smoke_refactor.log`,
`SMOKE_EXIT=0`).  The probes now include
the exact failing vector, `mulh(-1, 0x7fffffffffffffff)`.  The pre-fix
suite did not: the booth's two signed vectors used all-ones
multipliers, and the 290-check mul_div suite passed the buggy booth,
so the full-core M test was the discriminator.  With the added vector
the pre-fix booth fails `BOOTH_SIGNED_PREFIX checks=3 errors=1` and
`MUL_DIV_PREFIX checks=295 errors=2` (the MULH and MULHSU cases;
`build/e0b_booth_prefix_check_buggy.log`,
`build/e0b_mul_div_prefix_check_buggy.log`).  The mirror
`riscv_core_booth.sv` also returns the correct signed result in a
direct run (`c930/build/tb_booth_case_mirror.log`).  The state-select cut
stays; the fixed, refactored sign-fold is kept in both RTL trees.  The sign-fold-only
patch against the state-select baseline is
`c930/build/signfold_only.patch`; `c930/build/signfold_both.patch`
holds the combined state-select and sign-fold diff;
`c930/build/signfold_active/` holds the refactored combined tree, and
`c930/build/signfold_buggy/` holds the pre-fix copy.

The WNS, TNS and area table below is the re-run E0b screen on the
refactored tree.  The first attempt stopped at Yosys elaboration because
the main synthesis scripts did not read `riscv_core_add32_radix4.sv`,
which the target adder already instantiates; the failed run log is
`build/e0b_refactor_run_fail_missing_radix4.log`, and the successful
rerun overwrote the detailed Yosys error in `build/e0b_synth_TT.log`.
The table uses the fixed main scripts with that read line added.

Both corners improve:

| Corner | WNS before | WNS after | Change | TNS before | TNS after | Area before | Area after |
|---|---:|---:|---:|---:|---:|---:|---:|
| TT | −779.97 ps | −624.82 ps | +155.15 ps | −3,152,231.75 ps | −2,477,567.50 ps | 10,745 µm² | 10,669 µm² |
| SS | −1650.49 ps | −1362.41 ps | +288.08 ps | −8,616,823.00 ps | −7,347,224.00 ps | 10,754 µm² | 10,677 µm² |

The after column is the combined tree: it includes the target-adder cut
as well as the sign-fold and booth shift refactor.  Against the
target-adder-only numbers in that section it adds 70.28 ps at TT and
44.28 ps at SS.  The E0b screen reads the GF180 mirror tree
(`c930/asic_gf180mcu/openlane2_rtl/src`); the full-core M test and the
SoC smoke read `rv64imac/RTL`.  At the time of this run the mirror
`riscv_core_mul_div.sv` did not have the canonical result-hold logic or
the `i_mul_div_stall_ex` port, so the timing netlist and the tested
netlist differed in that block.  The 2026-12-11 addendum closes this
split.

The TT TNS is 674,664.25 ps better and the SS TNS is 1,269,599.00 ps
better.  Area is 76 µm² smaller at TT and 77 µm² smaller at SS.  The
new first paths are `_178487_` -> `o_addr_from_control_to_axi[46]` at
TT and `_178710_` -> `_179866_` at SS; they are not classified.  Both
were confirmed by the re-run screen.  The result path no longer
contains the negate.  The refactored version passes the unit probes,
the full-core M test and the full smoke, so the cut is kept.  Both
corners still miss the E0b pass rule of zero-wire WNS at least −200 ps
(TT by 424.82 ps, SS by 1162.41 ps), so G1 stays closed.

The shared `build/e0b_sta_TT.log`/`_SS.log` and
`build/riscv_core_top_e0b_TT.v`/`_SS.v` hold the refactored run; the
refactor copies are `build/e0b_refactor_sta_*`,
`build/e0b_refactor_synth_*`, `build/e0b_refactor_run.log` and
`build/riscv_core_top_e0b_*_refactor.v/.json`.  The `e0b_signfold_*`
files hold the earlier pre-fix measurement.

#### Sign-fold first-path classification (measured on the pre-fix run; not repeated for the refactor)

The cutmap probe flow was run again on the sign-fold netlist with the
auto-cell map and both probes extended to the qualified instances: the
booth's `multiplier_reg`, `accumulator_reg`, `cnt_reg` and `state_reg`,
the `mul_div`'s `mul_result_q` and `mul_done_q`, the `mul_div_ctrl`'s
`state_reg`, the target adder's `high_a_q`, `high_b_q`, `low_sum_q`
and `carry_q`, and the `if_id` pipes' `pc`, `instr`, `pc_plus_offset`
and illegal-compressed registers.  The map resolves 428 of the 462
selected bits (`build/probe/e0b_cutmap_map.txt`); the unqualified
`state_reg` select that made `state_reg[1]` and `mul_result_q[62]`
share `$auto$ff.cc:337:slice$46964` in the earlier 202-entry map is
gone.  The SS probe is `build/probe/riscv_core_top_e0b_SS_cutmap_attr.v`;
the TT probe is `build/probe/riscv_core_top_e0b_TT_cutmap_attr.v` (the
same map, TT liberty).

The probes classify the starts separately.  The TT startpoint
`_179653_` carries `probe_reg =
"u_riscv_core_target_adder_2cyc_ex.high_a_q[14]"` and `src =
riscv_core_target_adder_2cyc.sv`: the TT first path starts inside the
target adder on the registered high operand.  The SS startpoint
`_179876_` is `u_riscv_core_pipe_pc_plus_offset_if_id.o_pipe_out[32]`
(the `if_id_pipe_pc_plus_offset[32]`; `src = riscv_core_pipe.sv`).  The
probe does not attach that name: the bit is one of the 34 selected
bits the map did not resolve (`pc_plus_offset[0]`, `[1]` and
`[32]`-`[63]`; the map resolved `[2]`-`[31]` only).  The bit is inferred
from the cell order: the 32 high cells `_179876_`-`_179907_` are the
unresolved `pc_plus_offset[32]`-`[63]` in cell order, so `_179876_` is
`[32]` and `_179907_` is `[63]`.

The endpoints `_168953_` (SS) and `_168729_` (TT) also carry no
`probe_reg` attribute.  Their D/Q nets place both on
`u_riscv_core_target_adder_2cyc_ex.low_sum_q[3]`: `_168953_` is the
fourth cell of the target adder's 32 `low_sum_q` flip-flops, so the bit
is `[3]` in cell order; its D is the `_116931_` AOI21 hold mux with
`_010542_` its own QN and the low sum bit `_056530_` on `.A2`, and
`_056530_` comes from the low add's `_045878_` input, the fourth
`if_id_pipe_pc` bit.  The TT `_168729_`'s D is the
same kind of hold mux (`_130593_`, with `_007644_` its own QN and the
low sum bit `_056493_`); the fourth-cell position gives the same
`low_sum_q[3]` bit.  In the
cutmap netlist `_010542_` fans out to `_116931_` (AOI21) and `_137934_`
(OAI22); the `_136282_`/`_154671_` AOI21s quoted earlier are in the
all-register netlist, not in the cutmap run, so the comparator link is
inferred from the target adder's role, not from those gate IDs.

The first path is the target adder's 32-bit prefix add plus its
operand muxes: the TT runs from `high_a_q[14]` through the high add,
the SS from `if_id_pipe_pc_plus_offset[32]` through the low add into
`low_sum_q[3]`.  The path tables give 48 gates at SS and 47 at TT;
that count comes from the reported path table, and the gate-by-gate
target-adder attribution is inferred from the register map.  The
earlier `booth.state_reg[1]` -> `mul_result_q[63]` cone and the booth
-> `mul_out` path are no longer the limiter.  The classification is on
the pre-fix netlist; the refactor screen was not classified.

Next cut: target the target adder 2cyc's prefix add and its operand
muxes, not the multiplier.  Candidate: replace the low `add32_prefix`
with a radix-4 prefix tree, so the 32-bit tree drops from five levels
to three; the high add that the TT path uses takes the same structure.
Alternatively, move the `pc`/`imm` input muxes in front of the IF/ID
register.  The earlier claim that the branch-target alignment is no
longer the limiter is stale for this RTL.  Measure both corners.  The
2026-12-11 addendum shows the hold run's first paths are in the D-cache
line-write cone, not the target adder.  The addendum drops lane-31 as
the limiter; the data-side probe names the write-data lane mux at TT and
read data at SS instead.

#### Target-adder cut measurement

The cut was built and measured at both corners.  The target adder's low
and high 32-bit adds now use `riscv_core_add32_radix4`, a 4-bit radix-4
block carry network, and the target adder's immediate is selected and extended
in IF and registered in the IF/ID pipe (`if_id_pipe_imm`), so the low
add starts from register outputs.  The ALU keeps its own `immext_id`.
The block carries ripple within each four-block group and use radix-4
group carries between the groups; this is not a full 8-block prefix
tree, and the measured WNS/TNS stand.

| Corner | WNS before | WNS after | Change | TNS before | TNS after | Area before | Area after |
|---|---:|---:|---:|---:|---:|---:|---:|
| TT | −729.90 ps | −695.10 ps | +34.80 ps | −3,011,833.75 ps | −2,531,575.75 ps | 10,641 µm² | 10,691 µm² |
| SS | −1577.54 ps | −1406.69 ps | +170.85 ps | −8,427,830.00 ps | −7,457,003.50 ps | 10,647 µm² | 10,692 µm² |

Both corners improve: WNS by 34.80 ps at TT and 170.85 ps at SS, TNS by
480,258.00 ps and 970,826.50 ps.  Area grows by 50 µm² at TT and 45 µm²
at SS, mostly from the new 64-bit IF/ID immediate register; the second
main decoder's unused outputs are pruned.  Both corners still miss the
−200 ps rule (TT by 495.10 ps, SS by 1206.69 ps), so G1 stays closed.
The cut is kept on the WNS rule.  A directed top-level branch/JAL test
passed with the cut: `c930/build/tb_branch_imm.sv` boots
`c930/build/branch_test.hex` through the full SoC and exercises
compressed and 32-bit BNE/BEQ/JAL/JALR, forward and backward; the pass
magic 0x600D appeared after 416 cycles.  The same test passed after
416 cycles with the cut reverted
(`c930/build/tb_branch_imm_baseline.log`), so the IF immediate path and
the radix-4 low add hold the branch/JAL targets exercised here.  The full
`c930/build/tb_soc_smoke.sv` smoke passes on the kept baseline: both
GEMM cases verify and it prints `[PASS] timing-change SoC smoke` after
the 20,000-cycle liveness mark
(`c930/build/tb_soc_smoke_statecut.log`).  A pure revert that also
removed the state-select cut also passed
(`c930/build/tb_soc_smoke_signfold_reverted_full.log`).  The earlier
logs stopped at 10,000 cycles because the run was cut off, not because
of a stall.  Of the RTL changes since the last passing smoke, the
sign-fold baseline was the failing one; the directed full-core M test
failed with it.  The fixed sign-fold passes the directed test and the
full smoke (see the sign-fold section).  That directed test is the
discriminator here.
The adder unit was checked against random vectors.  The target-adder
run's new first paths were the I-cache AXI address output:
`_179050_` -> `o_addr_from_control_to_axi[58]` at TT and `_179263_` ->
`o_addr_from_control_to_axi[19]` at SS.  The target adder is no longer
the limiter.  The refactor re-run in the sign-fold section includes this
cut; it measures −624.82 ps at TT and −1362.41 ps at SS, 70.28 ps and
44.28 ps better than the target-adder-only numbers in this table.  That
comparison also includes the booth shift refactor.

Target-adder cut artifacts: `build/e0b_synth_TT_radix4.log`,
`build/e0b_synth_SS_radix4.log`, `build/e0b_sta_TT_radix4.log`,
`build/e0b_sta_SS_radix4.log`, `build/riscv_core_top_e0b_TT_radix4.v`,
`build/riscv_core_top_e0b_SS_radix4.v`, `scripts/e0b_synth_TT_radix4.ys`,
`scripts/e0b_synth_SS_radix4.ys`.

The directed test artifacts are `c930/build/tb_branch_imm.sv`,
`c930/build/branch_test.S`, `c930/build/branch_test.hex` and
`c930/build/tb_branch_imm.log` and
`c930/build/tb_branch_imm_baseline.log`; the cut-off smoke logs are
`c930/build/tb_soc_smoke_ifimm_fail.log` and
`c930/build/tb_soc_smoke_reverted.log` (the same content); the cut's
RTL diff is `build/e0b_target_adder_cut_rtl.patch`.  The full-core M
test artifacts are `c930/build/tb_mul_full.sv`,
`c930/build/mul_test.S`, `c930/build/mul_test.hex`,
`c930/build/tb_mul_full_signfold_fail.log`,
`c930/build/tb_mul_full_signfold_fixed.log`,
`c930/build/tb_mul_full_reverted.log` and
`c930/build/tb_mul_full_statecut.log`; the sign-fold-only patch is
`c930/build/signfold_only.patch`; the full smoke logs are
`c930/build/tb_soc_smoke_statecut.log`,
`c930/build/tb_soc_smoke_signfold_reverted_full.log` and
`c930/build/tb_soc_smoke_signfold_fixed.log`.

Artifacts: `build/e0b_divcut_run.log`, `build/e0b_div_check_divcut.log`,
`build/e0b_sta_TT.log`, `build/e0b_sta_TT_named_new.log`,
`build/riscv_core_top_e0b_TT.v`, `build/riscv_core_top_e0b_TT_attr.v`,
`build/riscv_core_top_e0b_TT_nextcut.v`,
`build/riscv_core_top_e0b_TT_attr_nextcut.v`,
`build/e0b_synth_TT_nextcut.log`, `build/e0b_synth_TT_attr_nextcut.log`,
`build/e0b_sta_SS.log`, `build/riscv_core_top_e0b_SS.v`,
`build/riscv_core_top_e0b_SS_attr.v`,
`scripts/e0b_synth_SS_attr.ys` (current script, moved from `build/`; it
reads `riscv_core_add32_radix4.sv`, unlike the target-adder-cut run's
pre-radix4 script),
`build/e0b_boothreg_run.log`, `build/e0b_boothreg_sta_TT.log`,
`build/e0b_boothreg_sta_SS.log`, `build/e0b_nextcut_run.log`,
`build/e0b_nextcut_sta_TT.log`, `build/e0b_nextcut_sta_SS.log`,
`build/e0b_nextcut_booth_check.log`, `build/e0b_nextcut_div_check.log`,
`build/e0b_nextcut_muldiv_check.log`, `build/e0b_nextcut.patch`,
`build/probe/e0b_boothmap.ys`, `build/probe/e0b_boothmap.log`,
`build/probe/e0b_boothstate.ys`, `build/probe/e0b_boothstate.log`,
`build/probe/e0b_ctrlmap.ys`, `build/probe/e0b_ctrlmap.log`,
`build/probe/e0b_synth_TT_probe2.ys`,
`build/probe/e0b_synth_TT_probe2.log`,
`build/probe/riscv_core_top_e0b_TT_probe2_attr.v`,
`build/probe/e0b_synth_TT_booth_attr.ys`,
`build/probe/e0b_synth_TT_booth_attr.log`,
`build/probe/riscv_core_top_e0b_TT_booth_attr.v`,
`build/probe/e0b_synth_TT_boothstate_attr.ys`,
`build/probe/e0b_synth_TT_boothstate_attr.log`,
`build/probe/riscv_core_top_e0b_TT_boothstate_attr.v`,
`build/probe/e0b_mulresultmap.ys`, `build/probe/e0b_mulresultmap.log`,
`build/probe/e0b_synth_TT_mulresult_attr.ys`,
`build/probe/e0b_synth_TT_mulresult_attr.log`,
`build/probe/riscv_core_top_e0b_TT_mulresult_attr.v`,
`build/probe/riscv_core_top_e0b_TT_mulresult.json`,
`build/probe/e0b_synth_SS_probe_attr.ys`,
`build/probe/e0b_synth_SS_probe_attr.log`,
`build/probe/riscv_core_top_e0b_SS_probe_attr.v`,
`build/e0b_statecut.patch`, `build/e0b_statecut_run.log`,
`build/e0b_statecut_sta_TT.log`, `build/e0b_statecut_sta_SS.log`,
`build/e0b_statecut_synth_TT.log`, `build/e0b_statecut_synth_SS.log`,
`build/riscv_core_top_e0b_TT_statecut.v`,
`build/riscv_core_top_e0b_SS_statecut.v`,
`build/e0b_statecut_div_check.log`, `build/e0b_statecut_muldiv_check.log`,
`build/e0b_statecut_booth_check.log`, `build/e0b_lowcarry.patch`,
`build/e0b_lowcarry_probe.log`, `build/e0b_lowcarry_run.log`,
`build/e0b_lowcarry_sta_TT.log`, `build/e0b_lowcarry_sta_SS.log`,
`build/e0b_lowcarry_synth_TT.log`, `build/e0b_lowcarry_synth_SS.log`,
`build/e0b_lowcarry_TT.v`, `build/e0b_lowcarry_SS.v`,
`build/e0b_lowcarry_muldiv_check.log`,
`build/e0b_lowcarry_div_check.log`,
`build/probe/riscv_core_top_e0b_SS_allregs_attr.v`,
`build/probe/e0b_synth_SS_allregs_attr.ys`,
`build/probe/e0b_synth_SS_allregs_attr.log`,
`build/probe/e0b_allregs_map.txt`,
`build/probe/e0b_boothmap_current.log`,
`build/probe/make_allregs_probe.js`,
`build/probe/riscv_core_top_e0b_SS_lowcarry_allregs_attr.v`,
`build/probe/e0b_synth_SS_lowcarry_allregs_attr.ys`,
`build/probe/e0b_synth_SS_lowcarry_allregs_attr.log`,
`build/probe/e0b_lowcarry_allregs_map.txt`,
`build/probe/make_lowcarry_allregs.js`,
`build/probe/e0b_cutmap.ys`, `build/probe/e0b_cutmap.log`,
`build/probe/e0b_cutmap_map.txt`,
`build/probe/e0b_synth_SS_cutmap_attr.ys`,
`build/probe/e0b_synth_SS_cutmap_attr.log`,
`build/probe/riscv_core_top_e0b_SS_cutmap_attr.v`,
`build/probe/make_cutmap.js`, `build/probe/make_cutmap_map.js`,
`build/probe/make_cutmap_probe.js`,
`build/e0b_carrysel_run.log`,
`build/e0b_carrysel_synth_TT.log`, `build/e0b_carrysel_synth_SS.log`,
`build/e0b_carrysel_sta_TT.log`, `build/e0b_carrysel_sta_SS.log`,
`build/riscv_core_top_e0b_TT_carrysel.v`,
`build/riscv_core_top_e0b_SS_carrysel.v`,
`build/e0b_carrysel_div_check.log`,
`build/e0b_carrysel_muldiv_check.log`,
`build/e0b_pipe_run.log`, `build/e0b_pipe_synth_TT.log`,
`build/e0b_pipe_synth_SS.log`, `build/e0b_pipe_sta_TT.log`,
`build/e0b_pipe_sta_SS.log`, `build/e0b_pipe_div_check.log`,
`build/e0b_pipe_muldiv_check.log`,
`build/e0b_pipe_muldiv_check_fail.log`,
`build/riscv_core_top_e0b_TT_pipe.v`,
`build/riscv_core_top_e0b_SS_pipe.v`,
`build/e0b_signfold_run.log`, `build/e0b_signfold_synth_TT.log`,
`build/e0b_signfold_synth_SS.log`, `build/e0b_signfold_sta_TT.log`,
`build/e0b_signfold_sta_SS.log`, `build/e0b_signfold_div_check.log`,
`build/e0b_signfold_muldiv_check.log`,
`build/e0b_signfold_muldiv_check_fail.log`,
`build/e0b_signfold_booth_check.log`,
`build/e0b_signfold_div_check.vvp`,
`build/e0b_signfold_muldiv_check.vvp`,
`build/e0b_signfold_booth_check.vvp`,
`build/riscv_core_top_e0b_TT_signfold.v`,
`build/riscv_core_top_e0b_SS_signfold.v`.

SHAs after the sign-fold run (`build/e0b_signfold_sta_TT.log`,
`build/riscv_core_top_e0b_TT_signfold.v`, `build/e0b_signfold_sta_SS.log`,
`build/riscv_core_top_e0b_SS_signfold.v`):
`0c4cb6d6f35be38251c7b5f1d42968a5823895f43106fc04db735d8a2b619647`;
`6eca644203ca62caf903ceffecfd5407dfae0357ba50d2c0d9aa66d57a489edc`.
`afc8089947138116b12a30ec9be8919ba33c6a5a1488f090f0293f160211cdef`;
`aac2a6ba4e4ca3391a1760fb48d980a9f70ff438cc7678baae3de2216ac78161`;
`build/riscv_core_top_e0b_SS_attr.v` SHA-256 (carry-select attribute twin):
`b154f3ed20d6c7eb5f4646ed9c027bbfe672e60777e2b32a72eea2d24d28a912`.

### Functional checks

    BOOTH_PREFIX checks=206 errors=0
    MUL_DIV_PREFIX checks=295 errors=0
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
comparator were not changed. The branch-target alignment path was no
longer the critical path in this run; the sign-fold classification
below makes it the first path again. E0b is not
a pass, G1 stays closed, and no place and route is authorized.

## 2026-12-11 addendum: mirror result-hold alignment

The GF180 mirror `riscv_core_mul_div.sv` now has the canonical result-hold
stage and the `i_mul_div_stall_ex` port, and the mirror top connects the port
to `hu_stall_ex`.  The two `mul_div` files are byte-identical
(`f2a786fa2c0f1b7681cb7e28e8622bd7518a4e63868915d2d5a0e8805ea22928`).  This
closes the split recorded in the sign-fold section.

The hold test keeps `en` high and holds `stall_ex` high from issue through
the hold, then releases after five cycles.  It checks that `done` stays high, `busy`
stays low, the result stays stable, and a second operation runs after release.
It passes on both trees: `MUL_DIV_HOLD checks=21 errors=0`
(`build/e0b_mul_div_hold_mirror.log`, `build/e0b_mul_div_hold_canonical.log`).
The unit probes pass on both trees: `BOOTH_PREFIX checks=206 errors=0`,
`BOOTH_SIGNED_PREFIX checks=3 errors=0`, `MUL_DIV_PREFIX checks=295 errors=0`
(`build/e0b_booth_prefix_check_refactor.log`,
`build/e0b_booth_prefix_check_refactor_mirror.log`,
`build/e0b_mul_div_prefix_check_refactor.log`,
`build/e0b_mul_div_prefix_check_refactor_mirror.log`).  The booth probe now
waits for `done` to drop before it starts the next operation, so a missed start
cannot hang the run.  The bench is `probes/tb_e0b_mul_div_hold.sv`;
`probes/run_e0b_mul_div_hold.sh` compiles and runs it against both trees.

The full-core M test passes at 5452 cycles
(`c930/build/tb_mul_full_hold.log`, `MUL_EXIT=0`).  The SoC smoke passes both
GEMM cases and prints `[PASS] timing-change SoC smoke`
(`c930/build/tb_soc_smoke_hold.log`, `SMOKE_EXIT=0`).

The E0b screen re-ran on the mirror tree with the hold logic
(`build/e0b_hold_run.log`, `E0B_EXIT=0`):

| Corner | WNS refactor | WNS hold | Change | TNS refactor | TNS hold | Area refactor | Area hold |
|---|---:|---:|---:|---:|---:|---:|---:|
| TT | −624.82 ps | −671.98 ps | −47.16 ps | −2,477,567.50 ps | −2,840,948.75 ps | 10,669 µm² | 10,672 µm² |
| SS | −1362.41 ps | −1543.52 ps | −181.11 ps | −7,347,224.00 ps | −7,929,369.50 ps | 10,677 µm² | 10,677 µm² |

The hold logic's whole-run cost is 47.16 ps of WNS and 363,381.25 ps of TNS
at TT, and 181.11 ps of WNS and 582,145.50 ps of TNS at SS.  Area is 3 µm²
larger at TT and unchanged at SS.

Both new first paths are in the D-cache line-write cone, not the
result-hold path.  A cutmap probe names the startpoint at both corners
as `u_riscv_core_pipe_alu_result_ex_mem.o_pipe_out[0]`: TT `_179051_`,
SS `_179257_`.  That is the EX/MEM ALU-result bit 0, which is the
D-cache address bit 0.  The probe sets `probe_reg` after `dfflibmap`;
after the `probe_reg` lines are removed, the probe netlists are
byte-identical to the attribute netlists
(`build/probe/riscv_core_top_e0b_TT_pipemap_attr.v`,
`build/probe/riscv_core_top_e0b_SS_pipemap_attr.v`).  The TT and SS
startpoints have the same D and QN nets (`_025107_`, `_007628_`), so
they are one RTL bit.

The endpoints `_172082_` (TT) and `_172288_` (SS) are D-cache
line-array bits that capture line bit 254, not read-data registers.
The endpoint cells are `DFFHQNx1` flops with no reset.  The probe names
`u_riscv_core_dcache_top.dcache_memory.read_data_reg[254]` as a
different flop (`_181931_` at TT, `_182137_` at SS, both
`DFFASRHQNx1`, D `_028081_`), so the path does not reach the read-data
register.  The earlier "D-cache read-data mux" label is wrong.

The last gates are `_102664_`, `_102665_` and `_102666_` at TT
(`_102844_`, `_102845_` and `_102846_` at SS), with `_048331_` driving
the `_103504_` OAI32 A3 (`_048490_` at SS).  That gate also takes the fill bit
`i_block_from_axi_data_cache[254]` (`_049056_` at TT, `_049218_` at SS)
and the shifted store value (`wr_shifted`).  The cut trial below does
not support lane-31 as the limiter.  The gates lose their `src` after
ABC, so the cone is read from the flat netlists; SS is the same cone
with shifted cell names.

The 2026-12-12 cut trial rewrites `wr_base + wr_nbytes` as a 6-bit
`wr_end` and tests `wr_end[5]` for lane 31.  The rewrite is
functionally correct: the 32-lane mask matches the old expression for
every base 0..31, size 1/2/4/8 and lane 0..31.  It was built in a
scratch copy of the same flow, not in the design RTL
(`build/probe/dcache_mem_cut.sv`, `build/probe/cut_synth_TT.ys`,
`build/probe/cut_synth_SS.ys`).  It makes the same cone worse.  WNS is
−748.97 ps at TT, 77 ps worse than the −671.98 ps baseline, and
−1591.82 ps at SS, 48 ps worse than −1543.52 ps.  Area is 10,749 µm² at
TT and 10,755 µm² at SS, 77 and 78 µm² larger.  The first path in that
build starts at `_180859_` (TT) and `_181099_` (SS); both have the same
`src` as `_179051_` (`riscv_core_pipe.sv:26.1-43.4`) and the same D/QN
nets `_025104_`/`_007631_`.  The cut endpoints are `_176145_` (TT) and
`_176496_` (SS), both `DFFHQNx1` array flops.  That is consistent with
the same lane-write cone after renumbering.  The enable change does not
shorten the first path; it makes it worse.

Of the two byte-enable cuts tested, a register at the compare output is
the only one with a clear gain on this path, and it is not enough.  The
compare output arrives at 1547.70 ps at TT and 2319.59 ps at SS; the
required times are 979.96 and 971.01 ps.  Registering it leaves path
slack of −567.74 ps and −1348.58 ps, a gain of only 104.24 ps and
194.94 ps.  It also needs a full store-write pipeline stage: 32 enable
bits, 256 data bits, the
line index, the fill select, a valid bit and one extra store cycle.
These are path-only numbers, before any remap.  The cut still misses
the −200 ps rule, so it is not built.

The data-side probe names the limiter.  The store path enters the array
mux `_103504_` at A3, the net `_048331_` (TT) / `_048490_` (SS), not at
the byte-enable side.  At TT the A3 cone is the lane-select path into the
mux; the line-write data bit on the A3 side is `wr_data_all[254]`.
The path's side inputs, read from the attribute netlists and named
through the probe netlist, give
`u_riscv_core_pipe_wd_ex_mem.o_pipe_out[34]` at both corners, plus
`u_riscv_core_dcache_top.dcache_memory.read_data_reg[40]` at TT and
`read_data_reg[52]` at SS.  The mux's other inputs are address bits 3
and 4, the flop `_181592_`, and the fill bit
`i_block_from_axi_data_cache[254]`.  The store-data bit is the same at
both corners; the read-data bit changes with the corner.  Both are side
inputs to the early gates, not the A3 path; at SS the side input is
`read_data_reg[52]` and the late path is `read_data_reg[219]`.  At TT the
late path is the
address-to-lane select, so the limiter is the lane-select path into the
write-data mux, not the lane-31 enable `be_all[31]`.  At SS, after the
lane-select path, the late array-write path is the read-data bit
`u_riscv_core_dcache_top.dcache_memory.read_data_reg[219]`, not the
lane-select path.

After the array cut, the worst paths are one family.  Both corners
start at `alu_result_ex_mem[0]` (`_179051_` at TT, `_179257_` at SS) and
fan out to controller and pipe flops.  The top five at TT are
`_170963_` (−651.22 ps), `_179114_` (−649.96), `_170931_` (−647.19),
`_179113_` (−646.62) and `_170930_` (−645.27).  The top five at SS are
`_179320_` (−1476.10 ps), `_179261_` (−1473.56), `_179284_`
(−1470.54), `_180042_` (−1470.50) and `_179319_` (−1470.08).  The
spread is about 6 ps at each corner.  The only common node is the
source; the source buffers add about 77 ps at TT and 297 ps at SS, and
the endpoint logic is 1.48 ns and 2.03 ns.  The −200 ps rule is not
reachable with one change; it needs two or three pipeline stages across
the address and controller cone.  The two-stage model gives about
+77 ps on the SS fanout path, but the design next path is not measured.

Decision: stop the E0b timing work and do not build the fanout
pipeline.  The address and controller fanout is a wide family; one
change does not close it, and two or three pipeline stages are needed
across the whole cone.  The array cut costs about 600 registers, two
stages of 256 data and 32 select bits, and two cycles.  The measured
changes do not close the −200 ps rule: the two-stage model gives about
+77 ps on the SS fanout path, and the design next path is not measured.
The probe results stay; G1 stays closed.

The probe artifacts are `build/probe/e0b_pipemap.ys`,
`build/probe/e0b_pipemap.log`, `build/probe/e0b_pipemap_map.txt`,
`build/probe/e0b_synth_TT_pipemap_attr.ys`, its log and netlist,
`build/probe/e0b_synth_SS_pipemap_attr.ys`, its log and netlist, and the
`build/probe/make_pipe_cutmap.js`, `build/probe/parse_pipe_cutmap.js`
and `build/probe/make_pipe_probe.js` helpers.  The cut trial artifacts
are `build/probe/dcache_mem_cut.sv`, `build/probe/run_cut_build.sh`,
`build/probe/cut_run.log`, `build/probe/cut_TT_attr.v`,
`build/probe/cut_SS_attr.v`, `build/probe/cut_sta_TT.log` and
`build/probe/cut_sta_SS.log`.  The data-side probe artifacts are
`build/probe/path_side.py`, `build/probe/side_TT.txt`,
`build/probe/side_SS.txt`, `build/probe/arraynet_TT.log`,
`build/probe/arraynet_SS.log`, `build/probe/fanout_TT.log` and
`build/probe/fanout_SS.log`.

The hold logic is not the first path.  Both corners still miss the −200 ps
rule: TT by 471.98 ps and SS by 1343.52 ps.  G1 stays closed.

The screen reads the mirror tree and the functional tests read the canonical
tree, but the `mul_div` hold block is now the same in both.  The changed-file
hashes are `f2a786fa2c0f1b7681cb7e28e8622bd7518a4e63868915d2d5a0e8805ea22928`
for both `mul_div` files, `9a08741a9c5acf897c2b0bd7fe1d4b025394bd34943b9e20d0be3e08ba339e0c`
for the canonical top, and `8a10add2cdec524115a357481ca6bcf2dd6826fd3f2850f98d240bbde0901a68`
for the mirror top.  The mirror top connection is checked by E0b synthesis;
the hold behavior is checked at unit level.
