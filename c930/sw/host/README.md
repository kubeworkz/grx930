# Route A host driver — scaffold

Userspace C99 for route A (`doc/grx930_route_a_driver_scope.md`): a `grxcp`
backend that enumerates the C930 NPU, submits GEMMs and reports honest
errors, with two carriers behind one seam.

```bash
make            # build libgrx_npu.a and the A1 test
make test       # run A1 and A3/A4 against sim/npu_dpi_shim.c
```

## What is here

| File | Contents |
|---|---|
| `grx_npu.h` | status codes, transport seam, caps and descriptor structs, the API |
| `grx_npu.c` | CSR layer, queue-full guard, `occupancy == 0 && !BUSY` drain, bulk split |
| `grx_csr.c` | PTA identity/caps decode, G3 descriptor decode (both validating) |
| `grx_dpi.c` | in-process carrier over `sim/npu_dpi_shim.c` (A1, A9) |
| `grx_uart.c` | POSIX tty carrier, G3 two-phase `'U'`/`'D'` framing and CRC |
| `tests/test_a1.c` | acceptance test A1 (enumerate) |
| `tests/test_a3_batch.c` | acceptance tests A3/A4 (batch completion, queue full) |

Two rules are the point of the command engine, and both are the RTL's
contract rather than this driver's choice:

- **A `START` against a full FIFO is silently dropped.** It is a one-cycle
  pulse whose push needs FIFO space in the same cycle. `grx_npu_submit()`
  refuses with `GRX_E_FULL` before writing anything, because there is no
  error bit to find afterwards.
- **A batch is complete when `QUEUE_STAT.occupancy == 0 && STATUS.BUSY == 0`.**
  `STATUS.DONE` is a latch cleared only by the next `START`, and it does not
  say which command completed; `BUSY` drops in the dispatch bubble between
  queued commands. Neither half alone is sufficient.

## Carriers

`grx_npu_read_csr()` needs a register window. The DPI carrier has one; the
UART carrier returns `GRX_E_UNSUPPORTED`, because the G3 firmware has no
register command. Over UART the CSR layer is therefore the descriptor page
at `0x9C00` (read with `'D'`) and the completion page at `0x9E00`, and
`grx_npu_enumerate()` leaves `caps_valid = 0` rather than inventing a
geometry. That is a property of the v1 carrier, not a stub.

## What A1 covers, and what it does not

A1: the device is found, `PTA_ID` magic and caps are read, and a dead or
absent bus fails in under 2 s with a distinct error. The test drives the
DPI model, writes the descriptor page the firmware writes at boot, and
checks the descriptor's limits, queue depth, chunk and window. It also
checks that a zero budget is a `GRX_E_TIMEOUT` rather than a hang, and
that a zero `PTA_ID` is `GRX_E_PROTO` rather than "absent".

A3/A4 (in `tests/test_a3_batch.c`) are the two rules above, against the
same model, and the model itself had to grow the queue first: its FIFO was
absent, so `QUEUE_STAT` read zero and a `START` during a running GEMM was
ignored. `sim/npu_dpi_shim.c` now models `c930_npu_csr.sv`'s queue --
snapshot on `START`, silent drop when full, one-cycle dispatch bubble -- and
the test proves each piece:

- five submissions against a depth of four fill the FIFO, a sixth returns
  `GRX_E_FULL` with no register written, and each accepted command's `C`
  comes back correct after one drain (A4);
- stepped one cycle at a time, the first completion leaves `DONE` set and
  `BUSY` clear with four commands still queued; a zero-budget drain there is
  a `GRX_E_TIMEOUT`, not "done", and the batch then finishes (A3);
- a raw `START` written against a full FIFO raises no error bit, takes no
  slot, clears `DONE`, and its `C` buffer stays poisoned -- the silent drop
  the guard exists for;
- a drain with no budget on a running command is `GRX_E_TIMEOUT`, and a
  carrier whose register writes are refused is `GRX_E_PROTO`, not
  `GRX_E_FULL`.

Not here yet, by design:

- **U1–U6** (round trip, CRC refusal, range refusal, chunk limit,
  descriptor read, large image): need a device or a simulated firmware at
  the other end of `grx_uart.c`. The framing and CRC are implemented and
  share `sw/firmware/grx_bulk.h`, but no byte has been pushed through a
  tty on this host.
- **A2, A5–A8, A10**: correctness sweep, bounds, error path,
  reset/recovery, throughput baseline, hardware.
- **A2 transport**: MMIO/UIO for an FPGA SoC or a later part. The seam is
  shaped for it; the carrier is not written.
- **D6, grxcp integration**: injectable read/write hooks, property
  population and the derived backend live in grxcp's tree, not this one.
- **A kernel module**: not required for the UART path, per the scope.

Nothing here touches the frozen netlist, and no gate record (G0/G1/G2)
mentions it.
