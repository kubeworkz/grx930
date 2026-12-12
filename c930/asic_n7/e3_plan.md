# E3 — microarchitecture plan for the ASAP7 7 nm-class screen

**Status:** plan only. Do not build. The E0b stop decision (`9f1b98e`) keeps G1
closed and keeps this pass behind the 180 nm test chip.

**Date:** 2026-12-12

**Subject:** `riscv_core_top` on ASAP7 RVT NLDM, 1 ns period, zero wire.

**Basis:** `reports/e0_report.md`, `reports/e0b_core_report.md`, `manifest.txt`.

## 1. Scope and entry condition

E0 and E0b stop the core as it is. The best measured screen is WNS −671.98 ps at
TT and −1543.52 ps at SS against the −200 ps pass rule. The stop decision says
do not build the fanout pipeline now.

This plan is the scoped restart. It names the two or three stages to try, the
registers and cycles they cost, and what to measure before any RTL change. It
does not reopen G1.

Entry condition: the 180 nm test chip GDS is uploaded and its tapeout checklist
is signed. The shuttle slot is not the gate: Run 3 is sold out and Run 4 is
undated. Until the entry condition holds, no E3 work starts, including the
path-only models. They are part of E3, not a side study.

## 2. What the screen measured

| Item | TT | SS |
|---|---:|---:|
| E0 WNS | −1548.23 ps | −2840.23 ps |
| E0b baseline WNS | −671.98 ps | −1543.52 ps |
| Pass rule | > −200 ps | > −200 ps |
| Compare-output register cut | +104.24 ps; still −567.74 ps | +194.94 ps; still −1348.58 ps |
| Lane-31 enable cut | −748.97 ps (worse) | −1591.82 ps (worse) |

The first path starts at the EX/MEM address bit 0
(`u_riscv_core_pipe_alu_result_ex_mem.o_pipe_out[0]`) and ends in D-cache array
flops. After the array cut, the worst paths are one family: the top five at TT
span −651.22 to −645.27 ps, and at SS −1476.10 to −1470.08 ps. The spread is
about 6 ps. One change does not close the family.

The source buffers add 77 ps at TT and 297 ps at SS. The endpoint logic is
1.48 ns at TT and 2.03 ns at SS. The E0b array cut costs about 600 registers,
two stages of 256 data and 32 select bits, and two cycles. A two-stage fanout
model gives only +77 ps on the SS fanout path. The design next path is not
measured. That is why the first E3 task is a measurement, not a build.

## 3. The three cones

1. **Address and controller fanout.** `ex_mem_pipe_alu_result` feeds the 64-bit
   MMIO compare, the tag compare (`TAG_MEM[index]` and `VALID_MEM[index]`), the
   byte-lane decode, and the read word select. It also feeds the D-cache FSM
   (`FSM_TRANSITION_BLOCK`), whose `o_stall` drives the hazard unit.
2. **Store lane-write.** `dcache_memory.sv` builds `wr_base`, `wr_nbytes`,
   `wr_shifted` (a 256-bit barrel shift), `be_all[31:0]` (32 lane compares) and
   `wr_data_all[255:0]` (256 muxes). The array write is in the same cycle.
3. **Read return and AMO.** `read_data_reg` (the 256-bit line) feeds the word
   select (`READ_SIZE_SELECT`), the sign/zero extend, and the AMO ALU. At SS the
   late path is `read_data_reg[219]` into the array write (the AMO
   read-modify-write), not the load return.

## 4. Proposed stages

The pipeline becomes IF-ID-EX-M1-M2-M3-WB. M1 is the new decode stage. M2 is the
array stage. M3 replaces the existing `LOAD_DONE` window; it does the word
select, the extend and the AMO write. The existing EX/MEM register stays.

The existing MEM/WB bank moves to M2/M3 and carries the 266-bit WB payload. The
existing 64-bit `mem_wb_pipe_read_data` becomes the M3/WB load-data register.
The new banks are M1/M2 and a small M2/M3 bank. The table is the cost model;
bits come from the RTL widths, not from a run.

| Bank | Fields | Bits | New? |
|---|---|---:|---|
| M1/M2 | `hit` 1, `mmio` 1, `be_all` 32, `wr_data_all` 256, `wd` 64, `addr` 64, `index` 4, `offset` 5, `size` 2, `rd` 5, `resultsrc` 2, `regwrite` 1, `ldext` 1, request type 5, `amo_op` 4, `pc` 64, `pc_plus` 64, `instr` 32, `csr_src` 64, `csr_sel` 29, `csr_op` 2, `csr_wen` 1, `mret` 1, `sret` 1 | **705** | yes |
| M2/M3 | `amo_data` 64, `amo_be` 32, `offset` 5, final `fault` 3, `hit` 1, `size` 2, `rd` 5, `resultsrc` 2, `regwrite` 1, `ldext` 1 | **116** | yes |
| M2/M3 WB payload | `alu_result` 64, `pc_plus` 64, `rd` 5, `instr` 32, `csr_src` 64, `csr_sel` 29, `resultsrc` 2, `csr_op` 2, `regwrite` 1, `mret` 1, `sret` 1, `csr_wen` 1 | **266** | no — the existing MEM/WB bank moves here |
| M3/WB | `mem_wb_pipe_read_data` 64 | **64** | no — existing |
| **Total new** | | **821** | |

Of the 705 M1/M2 bits, 266 are the WB payload that the existing bank holds at
M2/M3; M1/M2 carries it for one cycle. The M2/M3 bank adds 116 bits. Total new
flops: **821**, about 5 % more than the 15,965 in E0. The area estimate is 3–5 %
of the 10,533 µm²; the path-only model will report the real number.

The 821 is not the 600-register array cut. It carries the full WB payload (266)
and the raw AMO operand (64) across the new stage, which the cut did not.

Cycle cost: **one extra cycle per load and per store**. A load today uses two
MEM cycles (the array read and `LOAD_DONE`); it will use three (M1, M2, M3). A
store hit today uses one; it will use two (M1, M2). Load-use penalty grows by one
cycle. Branches resolve in EX and do not change.

The hazard unit adds a one-cycle `e3_mem_hold` for any load or store:
`hu_stall_mem = e3_mem_hold || d_chache_stall`. M1 holds for one cycle; the
cache's own stall extends the hold for a miss or MMIO. AMO and SC may add one
cycle to their existing multi-cycle sequence; measure it.

The two-stage option (M1+M2, no M3) keeps the existing MEM/WB bank at M2/WB and
does not add the M2/M3 bank. It costs **705** new flops and the same one extra
cycle, but the load return and the AMO write stay combinational in the
`LOAD_DONE` window. The three-stage option adds 116 flops and registers them.
The fork is whether the SS `read_data_reg` path is still late after A+B; the
model decides.

The E0b array cut used two stages of 256 data and 32 select bits and cost two
cycles. This plan keeps the 256-bit store data in one bank and reuses the read
register, so it targets one added cycle, not two. The model must confirm that
the single M2 array write meets the period.

Two details the model must test, not assume:

- M1 carries the tag/MMIO compare, the lane decode and the 256-bit shift in one
  cycle. If M1 itself is over 1 ns, the fallback is a pre-decode of `wr_base`
  and `wr_nbytes` in EX before the EX/MEM register, or a fourth stage.
- The AMO ALU in M2 takes the registered raw `wd` 64 and the read word. It does
  not slice `wr_data_all` at the base lane.

`fill` is not in the M1/M2 bank: `o_block_replace` is a controller output in M2,
and the AXI fill data enters at M2. The M1/M2 `wr_data_all` is store data only.
`fault` is not in the M1/M2 bank: the controller computes it in M2 from the
registered `size` and `addr`, then gates it with the request type. The final
`o_*_fault` bits are in the M2/M3 bank.

## 5. What to measure first

Do these in order, on a scratch copy. Do not change the design RTL. Run Step 0
and Cut A+B in the same pass; A+B is the real gate, and the census must not
delay it.

### Step 0 — fanout census

On the E0b TT and SS netlists, report every load of `ex_mem_pipe_alu_result[0]`
and of each address bit, grouped by cone: tag/valid, MMIO compare, lane decode,
read select, MEM/WB pipe, CSR fault. Give the gate count and the delay per
group. This says which cone owns the 1.48 ns and 2.03 ns.

Artifacts: `build/probe/e3_fanout_TT.log`, `build/probe/e3_fanout_SS.log`.

### Step 1 — path-only cut models

Use the E0b cut harness (`build/probe/run_cut_build.sh`, `cut_synth_*.ys`) and
build three cuts, each in its own scratch copy:

- **Cut A (store):** register `be_all` and `wr_data_all` after the shift; write
  the array from the register. This extends the report's compare-output
  register to the whole store payload.
- **Cut B (address/controller):** register `hit`, `mmio`, `fault`, `index`,
  `offset`; run `FSM_TRANSITION_BLOCK` and the array from the register. Hold the
  pipe for one cycle on every load and store, so the FSM has a full cycle.
- **Cut C (return):** register the 64-bit selected and extended read word before
  the MEM/WB bank.

For each cut, report WNS, TNS, area and flop count at TT and SS, and the top 20
paths. Then build A+B, and A+B+C.

### Step 2 — the next-path check

The first path is not enough. After each cut, list the top 20 paths and name the
next family. A cut that moves the first path but leaves a second family at the
same slack is not a fix.

### Step 3 — cycle and IPC cost

Count loads and stores in the existing tests: the 106-case GEMM sweep, the SoC
smoke, and the mul/div hold test. Compute the added cycles from the one-cycle MEM
cost. Record the IPC loss. If it is more than 5 %, stop at A+B (two stages) and
do not add M3.

### Step 4 — functional risk list

The stages touch forwarding, load-use, AMO/SC/LR, MMIO retire, cache
invalidation, CSR fault address, and xRET. List each test that must pass before
the cut is called correct: the 22-case sweep, the 106-case GEMM sweep,
`tb_mul_full_hold`, `tb_soc_smoke`, and the mul/div hold probe.

## 6. Go/no-go rule

Proceed to E3 RTL only if all of these hold:

- The combined A+B or A+B+C model gives zero-wire WNS > −200 ps at TT and SS.
- The top-20 list has no second family within 100 ps of the first.
- The measured IPC loss is no more than 5 % on the 106-case GEMM sweep and the
  SoC smoke. Record the number; if it is more, do not add M3.
- The listed tests pass on the model: the 22-case sweep, the 106-case GEMM
  sweep, `tb_mul_full_hold`, `tb_soc_smoke`, and the mul/div hold probe.

If the model lands between −200 and −400 ps, do not build. The next option is a
different microarchitecture (a store buffer, or a write-through store path), not
more stages. If it is worse than −400 ps, stop the 7 nm lane again.

E3 exit: the E0 gate at both corners, plus a wire-load check. A zero-wire pass
between −200 and 0 ps is not enough to start P&R.

## 7. Risks and open questions

- The zero-wire model is optimistic. Wire delay may eat the gain. The E0b report
  already says this.
- The address compare is wide: 55 tag bits and a 64-bit MMIO compare.
  Registering `hit` and `mmio` is the way to break it, and it costs a cycle on
  every memory operation.
- The FSM stall is the widest fanout. The plan holds the pipe for one cycle on
  every load and store so the FSM can run from a register. That is a deliberate
  IPC cost; measure it.
- M1 must fit the address compare and the lane shift in one cycle. The fallback
  is a pre-decode in EX or a fourth stage; the model decides.
- AMO, SC, LR and MMIO have multi-cycle states. The new M2 and M3 must keep their
  retire behaviour. The existing tests cover the duplicate-request bugs.
- `read_data_reg` is the array read register. In the SKY130 SRAM flow it is the
  macro output, not a flop. The E0 screen is the flop array only; the SRAM macro
  timing is not in it.
- The E0b screen reads the GF180 mirror top. E3 must update both the mirror and
  the canonical `rv64imac/RTL` copies, as the earlier changes did.

## 8. Out of scope

- No RTL change in this pass. The rule keeps E3 behind the 180 nm test chip.
- No P&R, no G1, no tapeout, no new PDK.
- No change to the E0 and E0b reports or their numbers.
- The lane-31 enable cut is not part of E3; it made the path worse.

## 9. References

- `reports/e0_report.md` — E0 zero-wire result.
- `reports/e0b_core_report.md` — E0b result, cuts and stop decision.
- `manifest.txt` — PDK, library hashes and constraints.
- `constraints/e0.sdc` — 1 ns period, 15 % I/O.
- `run_e0.sh` — pinned image and the two-corner run.
- `build/probe/run_cut_build.sh` — cut harness.
- `build/probe/fanout_TT.log`, `build/probe/fanout_SS.log` — fanout data.
