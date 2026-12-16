# Route A host driver — scaffold

Userspace C99 for route A (`doc/grx930_route_a_driver_scope.md`): a `grxcp`
backend that enumerates the C930 NPU, submits GEMMs and reports honest
errors, with two carriers behind one seam.

```bash
make            # build libgrx_npu.a and the acceptance tests
make test       # A1, A3/A4, A5 and A6 against sim/npu_dpi_shim.c,
                # then U1-U6 against a simulated firmware on a pty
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
| `tests/test_a5_bounds.c` | acceptance test A5 (unaligned, out-of-window, overlapping, oversized) |
| `tests/test_a6_error.c` | acceptance test A6 (STATUS.ERROR surfaces as `GRX_E_DEVICE`) |
| `tests/test_u1_uart.c` | acceptance tests U1-U6 (G3 bulk over the UART carrier) |
| `tests/test_i1_gemm_cmd.c` | acceptance tests I2-I4 ('G'/'Q' and the completion page) |
| `tests/uart_fw_sim.c` | the firmware those tests talk to, forked onto a pty |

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
geometry. That is a property of the v1 carrier, not a stub. What is
missing there is the register window, not the GEMM: `'G'` and `'Q'` are the
command path, so `grx_npu_submit()` over this carrier runs the firmware's
GEMM on its fixed A/B/C buffers and returns only when the device has
completed it, `grx_npu_drain()` has nothing outstanding to wait for, and
the completion page at `0x9E00` is read with `'D'`.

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

A5 (`tests/test_a5_bounds.c`) proves the screening happens before any DMA:
unaligned bases, bases below, at or straddling the window, and overlapping
A/B/C ranges are refused with `GRX_E_RANGE` while the destination `C` stays
the poison the test wrote and no command register is written. Oversized
bulk uploads (past the window, and over 64 KB), an upload to the read-only
completion page, and an empty upload are refused the same way, and a legal
GEMM afterwards completes.

A6 (`tests/test_a6_error.c`) injects a device fault at the register level,
because the driver's own pre-check (A5) cannot produce one: a raw
`CTRL.START` with a base outside the window latches `STATUS.ERROR` with
nothing queued, `C` stays the poison, and `grx_npu_drain()` reports
`GRX_E_DEVICE`. A legal `submit()` afterwards clears `ERROR` and
completes, as the RTL's `CTRL` write does.

## U1–U6: the UART carrier

`tests/test_u1_uart.c` is the G3 test table (`doc/G3_bulk_ddr_upload.md`)
run against `tests/uart_fw_sim.c`: the firmware's command loop, window
rules, chunk rule, CRC and `ERR_BULK` reply, deciding everything with
`sw/firmware/grx_bulk.h` — the same header the firmware compiles — behind a
pty in a forked child. The driver on the other end is the real
`grx_uart.c`, so every frame crosses a tty line discipline.

- **U1** a 256-byte chunk up and back is byte-identical, and the frame CRCs
  agree;
- **U2** a payload with one bit flipped is refused with code 2 and DDR keeps
  the old bytes; a code-2 answer to a frame the carrier built surfaces as
  `GRX_E_CRC`, and re-sending the chunk succeeds;
- **U3** `0x7F00`, `0x9C00`, `0xF000` and a chunk straddling `0x9C00` are
  refused with code 1, the next header is still read correctly, and the
  carrier refuses the same addresses before any byte is sent;
- **U4** `len` 257 and 0 are refused with code 3, and the next command is
  interpreted correctly — the property that makes the framing two-phase;
- **U5** `'D'` of `0x9C00` yields `GRD1`, version 1, protocol 2 and the
  MAX_M/N/K the firmware was built with (no register window on this carrier,
  so no caps, while `submit` runs `'G'` and the round trip returns
  C = A x B, and a CRC-16 of the C `submit` drained equals the CRC of the
  C that `download` returns from DDR);
- **U6** 16 KB at `0xA000` uploads in 64 chunks and reads back identical at
  both 115200 and 921600, with the simulator confirming it saw exactly 64
  `'U'` and 64 `'D'` commands.

Writing U6 found a real defect, now fixed: `grx_npu_upload()` and
`grx_npu_download()` checked the whole span with the per-chunk rule, so any
image larger than 256 bytes was refused as `GRX_E_CHUNK` and the split loop
below the check could never run. They now validate the span once and split.

What these tests cannot show: a pty has no baud rate, so no timing claim
follows from them (A8 still needs a board); and the simulator does not send
the firmware's boot banner, which `open()` drains with a flush.

## G4's command path: run on the UART carrier

`tests/test_i1_gemm_cmd.c` runs I2-I4 over the same pty firmware. `'G'`
numbers `prec M N K` and replies `C[M*N*4]` then `'A'`; `'Q'` adds a 16-bit
`K` and a count and replies one byte. No driver path batches identical
GEMMs, so `'Q'` has no seam hook: I3 writes that frame itself, as U2-U4
write theirs. The driver's `grx_npu_submit()` uses
`'G'`, and on this carrier it requires the firmware's fixed A/B/C bases
(`0x9000`/`0x9400`/`0x9800`) because the command has no way to be told
others. The firmware writes C into C's DDR and streams it; the carrier
drains that stream to keep the framing, so the caller reads C with
`grx_npu_download()`. U5 compares the CRC-16 of the C `submit` drained
with the CRC-16 of what `download` returns, so the drained bytes are
checked and not only the trailing `'A'`. The carrier records that CRC in
its own instance, only when tracing is on, and a diagnostic accessor,
`grx_uart_last_c()`, reports it: a normal submit pays no per-byte CRC,
nothing extra goes on the wire, and the seam and protocol are unchanged.
U5 checks that it is off before turning it on with `grx_uart_trace_c()`. A seam hook that returned the CRC would need an out-parameter
and a way for `submit` to hand it back (an API change), and framing C
with a tag or reading it back twice would change the firmware or double
the C traffic. It is synchronous: the command returns only after
the device completed, so there is no host-side FIFO to guard and nothing
left for `grx_npu_drain()` to wait for. A drain here is `GRX_OK` at once --
a zero budget included, because nothing is outstanding -- not
`GRX_E_UNSUPPORTED`, which would report an error for a wait already
satisfied and make every caller special-case the carrier.

The firmware's refusal is the text `"ERR_DIM"` + `'E'`, which a host with
M*N > 0 cannot tell from C. With M*N == 0 the refusal is unambiguous,
which is why I4 uses M=0; the driver refuses such a frame before the wire,
so only a narrower firmware than its own descriptor can produce it.

Not here yet, by design:

- **A2, A7, A8, A10**: correctness sweep, reset/recovery, throughput
  baseline, hardware.
- **A2 transport**: MMIO/UIO for an FPGA SoC or a later part. The seam is
  shaped for it; the carrier is not written.
- **D6, grxcp integration**: injectable read/write hooks, property
  population and the derived backend live in grxcp's tree, not this one.
- **A kernel module**: not required for the UART path, per the scope.

Nothing here touches the frozen netlist, and no gate record (G0/G1/G2)
mentions it.
