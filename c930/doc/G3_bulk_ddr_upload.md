# G3 — bulk DDR upload and download over the v1 UART

**Status:** implemented in firmware and host-checked. Not a gate record; changes
no G0/G1/G2 record. Closes the SoC half of gap **G3** in
`grx930_route_a_driver_scope.md`.

**Files:** `sw/firmware/uart_gemm_test.c` (commands), `sw/firmware/grx_bulk.h`
(normative constants and CRC), `sim/test_grx_bulk.c` (host checks),
`sw/firmware/Makefile` (build).

## 1. The gap this closes

`uart_gemm_test.c` could run a GEMM only on operands that the testbench had
preloaded through the DDR backdoor. A Linux host has no backdoor: it has a
UART, and `'G'`/`'Q'` read fixed addresses. Unless the host can put bytes into
DDR and get them back, every large operand has to be compiled into the testbench
and route A cannot run on v1 at all.

`'U'` and `'D'` are that path. They are deliberately simple: byte-addressed,
chunked, CRC-checked, and unable to touch the firmware, the stack, or either
read-only page.

## 2. Wire protocol

All integers are little-endian. Every command is **two-phase**: the host sends
the header and waits for `'K'` before sending a payload. A header the firmware
refuses therefore never leaves an unread payload in the receiver — the failure
mode a one-phase framing has, where the payload bytes are then parsed as the
next command.

```
'U' addr[4] len[4]                     -> 'K'             (proceed)
                                            'E' code       (refused; no payload)
payload[len] crc[2]                    -> 'A'             (written)
                                            'E' code       (CRC; DDR untouched)

'D' addr[4] len[4]                     -> 'K'
payload[len] crc[2] 'A'                    (on success)
                                            'E' code       (refused; no payload)
```

| Field | Meaning |
|---|---|
| `addr` | byte address in DDR, `0x0000`–`0xFFFF`; subject to the window rule below |
| `len` | `1`–`256` (`GRX_BULK_CHUNK`); larger is refused with code 3 |
| `crc` | CRC-16/CCITT-FALSE over `addr[4] ‖ len[4] ‖ payload` |

`crc` is init `0xFFFF`, polynomial `0x1021`, no reflection, no final xor. Its
check value is `"123456789"` → `0x29B1`, which `sim/test_grx_bulk.c` asserts.
Both directions use the same frame layout, so a chunk read back with `'D'`
carries the CRC an upload of the same bytes would have.

### Error codes

After `"ERR_BULK"` and one hex byte, the firmware sends `'E'`:

| Code | Name | Meaning |
|---|---|---|
| 0 | `GRX_BULK_OK` | never sent; reserved |
| 1 | `GRX_BULK_ERR_RANGE` | address is outside the window, or the chunk touches a read-only page |
| 2 | `GRX_BULK_ERR_CRC` | the frame's CRC did not match; **nothing was written** |
| 3 | `GRX_BULK_ERR_CHUNK` | `len` is 0 or above 256; the header is refused before any payload is read |

`"ERR_BULK"` is 8 bytes plus 2 hex digits plus `'E'` = 11 bytes, matching the
firmware's existing `ERR_DIM` style. A host that does not recognise the string
still sees a non-`'A'`, non-`'K'` reply and must treat it as an error.

## 3. Window and read-only pages

| Range | `'U'` | `'D'` | Contents |
|---|---|---|---|
| `0x0000`–`0x7FFF` | refused | refused | firmware text/data, BSS, stack (top `0x8000`, growing down) |
| `0x8000`–`0x9BFF` | allowed | allowed | F0 A buffer (16 KB at `0x8000`), `'G'` A/B/C at `0x9000`/`0x9400`/`0x9800` |
| `0x9C00`–`0x9FFF` | **refused** | allowed | device descriptor at `0x9C00`, completion page at `0x9E00` |
| `0xA000`–`0xEFFF` | allowed | allowed | free bulk space; F0 B/C at `0xC000`/`0xC800` |
| `0xF000`–`0xFFFF` | refused | refused | outside the 64 KB DDR model |

A chunk must lie entirely inside one row; a write that only *touches* the
read-only range is refused. Reads may cross into it, which is how the descriptor
and completion page are fetched.

The upload stages the whole chunk in a 256-byte BSS buffer and writes DDR only
after the CRC matches. A corrupted chunk is a no-op, not a partially written
buffer. A *later* chunk of a multi-chunk image failing leaves the earlier chunks
in place: the protocol is atomic per chunk, not per image, and says so.

## 4. Device descriptor at `0x9C00`

Written once at boot; read with `'D'`. Twenty 32-bit words:

| Word | Offset | Field | Value in this firmware |
|---|---|---|---|
| 0 | `0x00` | magic | `0x47524431` (`"GRD1"`) |
| 1 | `0x04` | descriptor version | `1` |
| 2 | `0x08` | host protocol version | `2` |
| 3 | `0x0C` | `MAX_M` | `GEMM_MAX_M` (8 by default; 64 in the F0 build) |
| 4 | `0x10` | `MAX_N` | `GEMM_MAX_N` (12) |
| 5 | `0x14` | `MAX_K` | `GEMM_MAX_K` (16) |
| 6 | `0x18` | command queue depth | `4` |
| 7 | `0x1C` | DDR window | `65536` |
| 8 | `0x20` | bulk chunk max | `256` |
| 9 | `0x24` | bulk window start | `0x8000` |
| 10 | `0x28` | bulk window end | `0xF000` |
| 11 | `0x2C` | completion page | `0x9E00` |
| 12 | `0x30` | completion record version | `1` |
| 13 | `0x34` | flags | `0x7`: IRQ serviced, page maintained, words 3–5 are tile limits |
| 14–16 | `0x38`–`0x40` | default A/B/C addresses | `0x9000`/`0x9400`/`0x9800` |
| 17–19 | `0x44`–`0x4C` | reserved | `0` |

**Why the limits are here.** A host cannot read `MAX_M/N/K` from the CSR map:
`PTA_CAPS0` reports the array's rows/columns and operand widths, not the SoC
instantiation's buffer sizes. Hardcoding one SoC's numbers in a driver is wrong
by construction, which is exactly the grxcp gap in
`message_to_grx930_team.md`. The firmware is built for one SoC shape, so it is
the component that can publish the shape — and now does. When the firmware is
built with `-DGEMM_MAX_M=64 -DGEMM_MAX_N=8 -DGEMM_MAX_K=256`, the descriptor
says so, and a driver that reads it needs no recompilation.

## 5. Timing and framing limits

At 115200 8N1 the link carries about 11.5 KB/s, so one 256-byte chunk is about
22 ms plus 10 header bytes and 11 reply bytes (~25 ms). A 16 KB A matrix is 64
chunks, ~1.6 s. At 921600 it is ~0.2 s. This is why the protocol is chunked: the
host gets progress and can retry a single chunk instead of a whole image.

The firmware has no per-command timeout. `uart_read_char()` blocks, so if a host
dies mid-payload the firmware waits for the next byte. The host's remedy is to
complete or reset the link; this firmware has no reset command either (gap G1),
so on v1 the recovery is a board reset. Stated here rather than hidden.

## 6. Verification

| Check | Command | Result |
|---|---|---|
| Header compiles clean | `gcc -std=c99 -Wpedantic -Werror -Isw/firmware` on `sim/test_grx_bulk.c` | pass |
| CRC check value, frame coverage, window rules, page placement | `./build/bulk/test_grx_bulk` | **25 passed, 0 failed** |
| Firmware builds with the new commands | `make TARGET=uart_gemm_test CROSS_COMPILE=riscv64-unknown-elf- ASM_SRCS=start_sim.S` | pass; 3978 B text, 256 B BSS |
| UART end-to-end upload/download on the Verilator SoC | needs Verilator, which is not installed on this host | **not run** |

The end-to-end test is the one that matters and is still outstanding: the
firmware compiles and the shared half is tested, but no byte has been pushed
through the UART with `'U'`. `sim/tb_uart_echo.cc` is where it goes (a `'U'`
chunk, a `'D'` read-back, a CRC-corrupted chunk that must leave DDR unchanged),
and it needs `verilator` or a port to the Icarus benches.

## 7. Acceptance tests (for the host side, once transport is wired)

| # | Test | Pass criterion |
|---|---|---|
| U1 | Round trip | any 256-byte chunk uploaded then downloaded is byte-identical, CRCs equal |
| U2 | CRC refusal | a chunk with one flipped payload bit returns code 2 and DDR still holds the old bytes |
| U3 | Range refusal | `0x7F00`, `0x9C00`, `0xF000` and a chunk straddling `0x9C00` all return code 1 |
| U4 | Chunk limit | `len = 257` returns code 3 and the next command is interpreted correctly (no desync) |
| U5 | Descriptor | `'D'` of `0x9C00`, 64 bytes gives magic `GRD1`, version 1, and the same `MAX_*` the firmware was built with |
| U6 | Large image | 16 KB A uploaded in 64 chunks and read back matches; measure the time at 115200 and 921600 and record it (A8 baseline) |

U4 is the one a one-phase design would fail; it exists to keep the two-phase
rule honest.

## 8. Not in scope

| Item | Why not | Owner | When |
|---|---|---|---|
| Host transport library (`upload()/download()` with retry) | grxcp's side of route A, not the SoC's | grxcp | with the route-A driver backend |
| Streaming upload straight into the NPU without a DDR landing buffer | needs an NPU DMA write port from the host; not in v1 | RTL | not planned for v1 |
| Multi-chunk atomic commit (rollback of chunks 1..n-1) | needs a shadow region or a commit record; the 64 KB window has no room | firmware | only if a use case needs it |
| Any upload while a GEMM is running | the host is single-threaded over UART; the firmware cannot read a command while it streams C | — | by design |
