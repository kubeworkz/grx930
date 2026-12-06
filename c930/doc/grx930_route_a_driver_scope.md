# Route A — grxcp Linux backend for the C930 NPU

**Status:** scoping document for approval. Not a gate record. Modifies no
G0/G1/G2 record, authorises no silicon work.

**Purpose:** define route A well enough to fund. Route A is the cheapest way to
make "Linux compatible" true: the accelerator works **inside** a Linux host,
with no MMU, no DRAM PHY and no netlist change.

## 1. What route A delivers — and what it does not

**Delivers:** a `grxcp` backend that enumerates the C930 NPU from Linux, runs
`grxGemm`-class operations through it, and reports honest errors — over two
transports behind one interface:

| Transport | Target | Status today |
|---|---|---|
| **UART** | the v1 GF180MCU test chip (its only host interface) | firmware already runs GEMMs over UART, `18/18` cases pass |
| **MMIO** | an FPGA SoC or a future memory-mapped part | deferred to phase A2 |

**Does not deliver:** Linux *on* the chip, an MMU, S-mode, a DRAM interface, any
change to the frozen netlist, or any G0/G1/G2 record.

**Honest ceiling:** over 115200 8N1 the link carries ~11.5 KB/s, so moving the
full 64 KB window takes ~5.7 s. Route A on v1 is a **functional validation
vehicle**, not a performance product. At 921600 baud it is ~0.7 s — still a
demonstration. Performance claims need the MMIO transport (A2).

## 2. Interface contract it depends on

Everything below exists in RTL and is documented; the driver is written against
it, not against assumptions.

| Item | Value | Source |
|---|---|---|
| NPU0 CSR base | `0x4000_0000`, 64 B (`0x00`–`0x3C`) | `c930_architecture.md` §5, `c930_npu_csr.sv` |
| NPU1 CSR base | `0x4000_0040` window | `c930_npu_csr.sv` header |
| PTA block | `0x100`–`0x1DC`, `PTA_ID` magic at `0x100` | `c930_npu_csr.sv` header |
| CTRL `0x00` | bit0 START (write-only, one-cycle pulse) | `c930_npu_csr.sv` |
| STATUS `0x04` | bit0 BUSY, bit1 DONE (latched), bit2 ERROR | `c930_npu_csr.sv` |
| DIM_M/N/K | `0x08`/`0x0C`/`0x10` | `c930_npu_csr.sv` |
| A/B/C base | `0x14`/`0x18`/`0x1C`, offsets into the 64 KB DDR window | `c930_npu_csr.sv` |
| PREC `0x20` | bits[2:0] | `c930_npu_csr.sv` |
| QUEUE_STAT `0x38` | bits[3:0] occupancy, bit4 full | `c930_npu_csr.sv` |
| QUEUE_MAX `0x3C` | compile-time depth (4) | `c930_npu_csr.sv` |
| DMA window | 64 KB, byte-addressed, 4-byte aligned, **physical only** (no IOMMU) | `c930_architecture.md` §10.3 |
| Byte order | little-endian, 32-bit MMIO | `c930_architecture.md` §10.2 |

**The completion rule the driver must implement.** `STATUS.DONE` is a latched
level set by *any* queued GEMM and cleared only by the next `CTRL.START`;
`STATUS.BUSY` drops to 0 in the dispatch bubble between commands. Polling
DONE-then-BUSY is **wrong for a batch** — it can declare the batch finished
while the last command has only just launched. The predicate is:

> **`QUEUE_STAT.occupancy == 0 && STATUS.BUSY == 0`**

and `START` must never be written when `QUEUE_STAT.full` is set, because the
push needs FIFO space in the same cycle and a submission against a full FIFO is
**silently dropped**. Both rules are already the RTL's contract; the driver's
job is to honour them, and the acceptance test's job is to prove it did.

## 3. Gaps to close before or during the work

These are asks against firmware/hardware, not driver work. Each one is small,
but each one is a place a driver can silently lie today.

| # | Gap | Why it matters | Owner |
|---|---|---|---|
| G1 | No reset register in the CSR map | Driver cannot recover a wedged NPU without a board-level reset | RTL (or a firmware command) |
| G2 | `START` on a full FIFO is silently dropped | Driver must pre-check `full`; there is no error to report | RTL (a STATUS bit would be better) |
| G3 | **Closed on the SoC side (2026-12-03).** `'U'`/`'D'` bulk upload and download, per-chunk CRC, and a descriptor page — `G3_bulk_ddr_upload.md` | Driver can place A/B and read C over UART | Firmware (landed) |
| G4 | **Closed on the SoC side (2026-12-03).** APLIC source 1 serviced by the firmware, completion page at `0x9E00` — `G4_completion_contract.md` | Completion is an event, not a `STATUS.DONE` poll | Firmware (landed) |
| G5 | `PTA_STATUS.CAL_BUSY` affects completion but has no driver-facing doc | Calibration can make a batch look finished or refuse dispatch | Doc (exists in RTL comments) |
| G6 | NPU1 at `0x40` is routed but not enumerated by any host code | Two devices or one? Must be stated | Design decision |

### 3.1 The `MAX_M/N/K` fix — what landed here, what did not

grxcp's `NPU_C930_MAX_M/N/K` are one SoC's synthesis parameters, and
`npu_c930_gemm` refuses a GEMM that exceeds them. With the semantics now agreed
(`c930_architecture.md` §14.7: the values are buffer sizes, not computational
limits) the refusal is a missing feature, not a guard.

**SoC side, landed:**

- firmware descriptor words 3–5 publish the build's `MAX_M/N/K`, because the
  CSR map cannot: `PTA_CAPS0` reports the array's rows/columns and operand
  widths, not the SoC's buffer sizes (`G3_bulk_ddr_upload.md` §4);
- `npu_tile` takes **runtime** split limits (`npu_tile_set_limits`) instead of
  compile-time `NPU_MAX_*`, and byte-addressed DDR access is injectable
  (`npu_tile_init_ddr`), so it runs in a host process;
- `sw/npu_tile_limits_test.c` runs 64×8×256 at 8/12/16 — 128 split GEMMs the
  old guard refused — and the same shape at 4/3/4 and 3/5/2, all matching the
  reference (12/12 checks).

**grxcp side, not in this repository:** delete `NPU_C930_MAX_M/N/K`, read words
3–5 from the descriptor, call `npu_tile_set_limits`, and remove the refusal in
`npu_c930_gemm`. **Owner: grxcp.** It lands with their phase-7 backend branch,
once a firmware image carrying the descriptor is what their CI runs against;
0.5 PM, inside route A's estimate below. Nothing in this repo can make that
change for them — their tree is not here.

## 4. Deliverables

| # | Deliverable | Contents |
|---|---|---|
| D1 | Transport abstraction | `open/close/read_reg/write_reg/upload/download` with one implementation per transport |
| D2 | UART transport | Framing, CRC, retry, baud negotiation, per-command timeout |
| D3 | CSR layer | Register map, discovery, version/caps via `PTA_ID`, NPU0/NPU1 enumeration |
| D4 | Buffer manager | 64 KB window allocator (reuse `npu_ddr_alloc.h`), alignment, ownership, upload/download |
| D5 | Command engine | Submission, queue-full guard, completion predicate, timeout, ERROR, reset/recovery |
| D6 | grxcp integration | Injectable read/write hooks with `void* ctx`, `populate_npu_properties`, derived `backend` field, allocator seam |
| D7 | Test suite | The A1–A10 acceptance tests below, runnable in CI against the DPI model and on hardware |
| D8 | Packaging and docs | `udev` rules, ABI/API doc, supported-device table, known-limits section |

D6 closes the three blockers grxcp already recorded (`phase7_roadmap.md`):
allocator, model seam on the enumerated device, and deriving `backend` instead
of hardcoding `GRX_BACKEND_SILICON`.

## 5. Acceptance test

Pass requires **all** of A1–A9 in CI against the DPI model, and A1–A9 repeated
on v1 hardware over UART for A10.

| # | Test | Pass criterion |
|---|---|---|
| A1 | Enumerate | Device found, `PTA_ID` magic and caps read; a dead/absent bus fails in **< 2 s** with a distinct error, never a hang |
| A2 | Correctness | The 18-case sweep from `grx930_tapeout_readiness.md` (INT8/INT16/FP16/BF16/INT4 over 10 shapes) matches the CPU reference — exact for integer, within the recorded 2 % tolerance for float |
| A3 | Batch completion | 8 queued commands; the driver must not report done early. Verified against a deliberately slowed command so the DONE/BUSY trap is actually exercised |
| A4 | Queue full | Submitting past `QUEUE_MAX` returns a defined `EBUSY`-class error; **no silent drop**, and the queue drains correctly afterwards |
| A5 | Bounds | Oversized (`>64 KB`), unaligned (`base[1:0] != 0`) and overlapping buffers are rejected before any DMA |
| A6 | Error path | `STATUS.ERROR` set by the device surfaces as a failed command with the error code, and the next `START` succeeds |
| A7 | Reset/recovery | Transport drop mid-command, module/unload reload, and buffer leak check: no allocated block survives a failed run |
| A8 | Throughput baseline | Recorded GEMM latency over UART at 115200 and 921600; regression gate on the numbers, not a target |
| A9 | CI without hardware | A1–A8 run against `npu_dpi_shim` in CI; this is the phase-7 exit gate grxcp asked for |
| A10 | Hardware-in-loop | A1–A9 repeated on v1 silicon over UART, with the run log and firmware hash retained |

A2 is the acceptance test in one line: **the same 18 cases that pass in
simulation must pass from a Linux process through the driver**, or route A is
not delivered.

## 6. Effort

Revised from the vehicle memo's 3–5 PM estimate, which assumed a userspace shim
only. A defensible scope with two transports, CI and hardware bring-up is:

| Phase | Work | Person-months |
|---|---|---|
| **A1 — approve now** | D1–D7 minus the MMIO transport: UART transport, CSR layer, buffer manager, command engine, grxcp integration, tests A1–A10 on v1 | **6–8 PM** |
| **A1 firmware — G3/G4** | bulk `'U'`/`'D'`, descriptor, APLIC handler, completion page — **landed 2026-12-03** | **0 remaining** (was 1.5–2 PM) |
| **grxcp limits change** | consume descriptor words 3–5, call `npu_tile_set_limits`, unrefuse larger GEMMs — grxcp's tree | **0.5 PM**, inside A1's 6–8 |
| **A2 — defer** | MMIO/UIO transport for an FPGA SoC or future part; performance acceptance | **3–4 PM** |

**A1 cost: €60k–€105k** at the assumed €10k–€13k/PM. **Calendar: 8–12 weeks**
with two engineers (one driver/firmware, one grxcp integration and test).

## 7. Dependencies and assumptions

- v1 silicon or a bitstream-accurate model is available for A10. Until silicon
  returns, A10 runs against the Verilator SoC (`make verilate-grxcp`).
- Firmware now exposes G3 (bulk upload) and G4 (completion IRQ + page); both
  are implemented on the SoC side. The remaining dependency is the host side:
  the transport library and the descriptor read live in grxcp's tree.
- `npu_dpi_shim` stays register-accurate; A9 depends on it.
- No kernel module is required for the UART path (userspace transport is the
  right shape there). A2 will need UIO or a small platform driver.

## 8. Risks

| Risk | Impact | Mitigation |
|---|---|---|
| UART throughput makes the sweep take minutes | Slows validation, not correctness | Batch uploads, 921600 baud, accept minutes for A10 |
| Firmware gap G3 regresses | Large matrices impractical over UART | `'U'`/`'D'` landed with a CRC and a two-phase header; `make bulk_test` holds the framing rules |
| Silent FIFO-full drop (G2) | Lost commands, wrong results | Driver pre-checks `full`; A4 proves it; ask RTL for an error bit |
| No reset (G1) | Wedged device needs a power cycle | Would need a firmware reset command; A7 covers only drop and close/reopen |
| grxcp hooks change shape | Rework in D6 | `void* ctx` first parameter now, as grxcp requested |

## 9. Decision requested

1. **Approve A1 only** — 6–8 PM, €60k–€105k, 8–12 weeks.
2. **Name the two owners**: driver/firmware and grxcp integration.
3. **Authorise the six gap asks** (G1–G6) to firmware/RTL; G3 and G5 are on the
   critical path, the rest can follow.
4. **Defer A2** until a memory-mapped host exists (FPGA SoC or later part).

This does not approve route B, C or D, and does not touch the frozen netlist.
