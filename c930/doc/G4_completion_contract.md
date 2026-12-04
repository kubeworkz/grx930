# G4 — the NPU completion IRQ contract

**Status:** implemented in firmware and documented; **not** run end to end (no
Verilator on the build host). Not a gate record; changes no G0/G1/G2 record.
Closes the SoC half of gap **G4** in `grx930_route_a_driver_scope.md`.

**Files:** `sw/firmware/uart_gemm_test.c` (APLIC setup, handler, completion
page), `sw/firmware/grx_bulk.h` (page layout), `rtl/c930_aplic.sv` (the
controller), `rtl/c930_npu_csr.sv` (the completion rules).

## 1. What the hardware actually provides

| Fact | Evidence |
|---|---|
| `o_npu_irq` is a **one-cycle pulse** at GEMM completion | `c930_soc_top.sv` wires it to APLIC source 1; `c930_aplic.sv` treats sources 1 and 2 as rising-edge |
| APLIC source 1 = NPU0, source 2 = NPU1, source 3 = UART | `c930_aplic.sv` header |
| Claim = read `0x4000_4014`; it returns the winning source and clears an edge source's pending bit. Complete = write the source index back | `c930_aplic.sv` semantics |
| Delivery is machine-external interrupt: `mie.MEIE` (bit 11) and `mstatus.MIE` (bit 3), vector from `mtvec` | `c930_aplic.sv`, `rv64imac/RTL/riscv_core_csr_unit.sv` |
| `STATUS.DONE` is a **latch**, set by any completion and cleared **only by the next `CTRL.START`** | `c930_npu_csr.sv` header, `tb_status_busy.sv` |
| `STATUS.BUSY` drops in the dispatch bubble between queued commands | `c930_npu_csr.sv` header |
| Batch completion is `QUEUE_STAT.occupancy == 0 && STATUS.BUSY == 0` | `c930_npu_csr.sv` header, `c930_architecture.md` |
| `PTA_STATUS.CAL_BUSY` widens "cannot dispatch" without touching BUSY | `c930_npu_csr.sv` header, `tb_npu_cal_queue.sv` |

The consequence that shapes everything below: **an IRQ identifies *that* a GEMM
completed, never *which* one**, because DONE carries no command tag and cannot
be cleared by the handler. A handler that waits for DONE and clears it would
have to start a new GEMM to do so. So the firmware counts completions and the
host counts them too; nothing claims per-command DONE semantics.

## 2. What the firmware does

At boot, before the banner:

1. writes the device descriptor (`0x9C00`, see `G3_bulk_ddr_upload.md`);
2. zeroes the completion page and writes its magic and version;
3. configures APLIC source 1 — priority 3, rising edge, enabled, threshold 0;
   UART (source 3) stays disabled so the byte path remains polled;
4. installs `npu_irq_handler` in `mtvec`, sets `mie.MEIE` and `mstatus.MIE`,
   then executes four NOPs as a slip buffer (the core can capture `mepc` a
   couple of instructions ahead of the enable; `sw/npu_test.c` and
   `sw/gen_aplic_test.py` both carry that workaround).

The handler is one asm blob, because a C epilogue lands after the `mret` and
the interrupted context's `ret` would re-enter it. It:

- claims the highest-priority pending source and completes it;
- if the source is 1, increments `seq` and stores a `STATUS` snapshot in the
  completion page;
- otherwise increments a spurious-claim counter (a source enabled behind the
  firmware's back would show here rather than being silently swallowed);
- restores the registers it used and `mret`s.

The command path never polls `STATUS.DONE`. `'G'` waits for one completion and
`'Q'` for `count`, then appends `OP_COUNT`, `CYCLE_LO`, `STALL_CT` and
`QUEUE_STAT` to the page **before** sending its ACK. A refused `START` produces
no completion, so the wait also ends on `STATUS.ERROR` with an empty queue and
an idle engine — otherwise a bad command would hang the firmware forever.

## 3. The completion page at `0x9E00`

Read it with `'D'`; `'U'` refuses the range. Ten 32-bit words:

| Word | Offset | Field | Written by |
|---|---|---|---|
| 0 | `0x00` | magic `"GRC1"` (`0x47524331`) | boot |
| 1 | `0x04` | record version `1` | boot |
| 2 | `0x08` | `seq` — completions serviced, monotonically increasing modulo 2³² | **IRQ handler** |
| 3 | `0x0C` | `STATUS` snapshot at the interrupt | **IRQ handler** |
| 4 | `0x10` | `OP_COUNT` | command path, before ACK |
| 5 | `0x14` | `CYCLE_LO` (free-running; not per-command) | command path, before ACK |
| 6 | `0x18` | `STALL_CT` | command path, before ACK |
| 7 | `0x1C` | `QUEUE_STAT` at publication | command path, before ACK |
| 8 | `0x20` | `seq` again, so a single 32-byte read can be checked | command path |
| 9 | `0x24` | spurious APLIC claims | IRQ handler |

`CYCLE_LO` is the core's free-running counter, not a per-GEMM duration — the
per-command figure is the difference between two reads. `DMA_LAST` at `0x28` is
the latched per-GEMM DMA count and is not in the page; a host that needs it
reads the CSR over the A2 transport, not over UART.

## 4. The contract, as a driver must implement it

**Guaranteed**

1. `seq` increments exactly once per completed GEMM, never for a refused
   `START` and never for a UART byte.
2. Commands complete in submission order (the NPU's command FIFO is in-order
   and single-engine), so the k-th completion after a batch is the k-th
   submitted command.
3. After a command's ACK (`'A'` for `'G'`/`'Q'`), the page's `seq` includes that
   command's completion and words 4–8 describe it.
4. A host write cannot alter the page: `'U'` refuses `0x9C00`–`0x9FFF`.
5. A completion observed without an outstanding command means "a GEMM finished
   at some point", **not** "the device is idle". Idle is `QUEUE_STAT == 0 &&
   STATUS.BUSY == 0`; the page's word 7 is a snapshot, not a live register.

**Not guaranteed**

1. **One IRQ per host command.** If the host is slow, `seq` can advance by more
   than one between reads; wait on a *delta*, never on equality.
2. **A host interrupt.** There is no interrupt line from the SoC to a UART
   host. The APLIC delivers to the CPU only; the page is the host-facing
   artifact and the host polls it (typically after issuing a command, with a
   bounded timeout).
3. **A per-command identifier.** There is none. A batch is counted, not tagged.
4. **Bounded latency after an error.** A refused `START` raises `STATUS.ERROR`
   and no IRQ; the firmware escapes the wait on ERROR + empty queue + idle, but
   a wedged engine with no completion and no error has no timeout (gap G1: no
   reset register), so the host must bound its own wait and reset the board.

## 5. The host-side sequence

```
'D' 0x9C00 64        -> descriptor; check magic, version, MAX_M/N/K
'U' chunks           -> A at 0x8000.., B at 0x9000.. (chunked, CRC each)
'G' prec M N K       -> read C[M*N*4]; then 'A'
'D' 0x9E00 40        -> seq advanced by 1, STATUS has DONE
```

For a batch, send `'Q'`, read its single ACK, then require `seq` to have
advanced by `count`. Between commands, `seq` is allowed to be unchanged.

## 6. Verification

| Check | Result |
|---|---|
| Firmware builds with the handler, APLIC setup and page (`riscv64-unknown-elf-gcc -march=rv64imac -mabi=lp64`) | pass; 3978 B text, 256 B BSS, no compiler warnings (the linker still prints its pre-existing RWX LOAD warning) |
| APLIC claim/complete semantics, priority order across NPU0/NPU1/UART | covered by the existing `sw/gen_aplic_test.py` + SoC test, **not re-run here** |
| `npu_irq_handler` entered on completion, `seq` advancing, page fields | **not run** — needs a UART-driving RTL bench; the C++ bench (`sim/tb_uart_echo.cc`) needs Verilator, absent on this host |
| Host read of the page over `'D'` | **not run** (same reason) |

This is the honest state: the contract is implemented and compiles, the APLIC
it depends on has its own passing integration test, and the composition has not
been executed. Until it has, no one should report the IRQ path as working.

## 7. Acceptance tests

| # | Test | Pass criterion | Status |
|---|---|---|---|
| I1 | Build | firmware links for rv64imac, no new warnings | **pass** |
| I2 | One completion | one `'G'`; `seq` +1, `STATUS` has DONE and not ERROR, counters non-zero | **run** — `tests/test_i1_gemm_cmd.c`, over the pty firmware |
| I3 | Batch | `'Q' count=8`; `seq` +8, `QUEUE_STAT == 0`, C is A x B (a start zeroes `kt_reg` and `acc[]`, so each queued GEMM discards the last and nothing restores C), and a `'Q'` with M=9, K=17 or count=0 is refused before the FIFO with a bare `'E'`, leaving `seq`, `QUEUE_STAT`, `STATUS` and C unchanged (nothing dispatches, so no ERROR latch) | **run** — same test, a raw `'Q'` frame with count=8, since no driver path batches |
| I4 | No IRQ on refusal | a `'G'` with `M=0`; `seq` unchanged, `STATUS.ERROR` set, next valid `'G'` completes | **run** — same test, `M=0` |
| I5 | Page is read-only | `'U'` to `0x9E00` returns code 1 and `seq` still reads back | not run |
| I6 | Spurious counter | enable UART APLIC source deliberately in a bench build: claims land in word 9, not in `seq` | not run |

I4 and I5 are the ones that catch the two ways this contract can lie: counting
a refused start as a completion, and letting a host rewrite the record it is
about to read.

## 8. What stays out of scope, and who owns it

| Item | Why it cannot be done here | Owner | When it lands |
|---|---|---|---|
| Host interrupt (epoll/signal) on v1 | the v1 board exposes only UART TX/RX; the SoC's UART IRQ (APLIC source 3) and NPU IRQ are CPU-side, and no modem-status pin is wired to the host | grxcp | never on v1; grxcp polls the completion page with a bounded timeout |
| Host interrupt on the MMIO transport | needs UIO/PCIe MSI and a host that can take an interrupt; that is the A2 transport | TBD at A2 kickoff | with A2 (3–4 PM, deferred) |
| Per-command completion tag / W1C `DONE` | the CSR map has no free per-command word and DONE is cleared by `START`; changing that is an RTL change | RTL | a respin, if ever — **not v1**; would re-open G0/G1/G2 |
| Firmware timeout and device reset | no reset register (gap G1) | RTL (reset register) or firmware (a reset command) | G1 ask; not scheduled |
| `PTA_STATUS.CAL_BUSY` in the completion predicate | calibration widens "cannot dispatch" in the RTL, but the page reports `STATUS`, not the PTA block | firmware/doc (G5) | G5 ask; the page's word 3 can carry bit 3 once G5 lands |

The first row is the one a reader is most likely to expect and not get: **there
is no interrupt a Linux host can receive on v1.** What G4 closes is the
on-chip path (NPU pulse → APLIC → handler → durable record) and the definition
of the record; the host-side wakeup is a poll by physics, not by omission.
