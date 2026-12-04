// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Gridworkz
// -----------------------------------------------------------------------------
// grx_uart.h -- the POSIX UART carrier for route A.
//
// This is the transport the v1 test chip is reached over: the G3 two-phase
// 'U'/'D' framing, with a CRC-16/CCITT-FALSE per chunk.  There is no
// register command in that firmware, so read32/write32 return
// GRX_E_UNSUPPORTED: over UART the CSR layer is the descriptor page at
// 0x9C00 and the completion page at 0x9E00, not a register window.
//
// It is NOT the phase A2 MMIO/UIO transport.
//
// The A1 test does not use this: A1 runs against the DPI model.  This
// carrier's own acceptance tests are U1-U6 in doc/G3_bulk_ddr_upload.md,
// run by tests/test_u1_uart.c against tests/uart_fw_sim.c, a firmware
// simulated in a child process on the far end of a pty.  A pty has no baud
// rate, so those runs say nothing about wire timing: A8 still needs a board.
// -----------------------------------------------------------------------------

#ifndef GRX_UART_H
#define GRX_UART_H

#include "grx_npu.h"

#ifdef __cplusplus
extern "C" {
#endif

// Allocate a transport.  The port is opened by grx_npu_open(), which calls
// this transport's open() with the same path.  `baud` must be one of
// 115200, 230400, 460800 or 921600; anything else is GRX_E_ARG at open.
grx_status grx_uart_create(uint32_t baud, grx_transport **out);

// Release it.  Call after grx_npu_close(), which only closes the port.
void grx_uart_destroy(grx_transport *t);

// Per-chunk deadline in milliseconds (default 2000).  A chunk that does not
// complete in time is GRX_E_TIMEOUT; the firmware keeps waiting for its
// payload, so the link must be reset rather than retried in place.
void grx_uart_set_timeout(grx_transport *t, uint32_t timeout_ms);

// Diagnostic tracing, off by default: a normal submit does not pay a
// per-byte CRC for a check nothing reads.  On, each 'G' folds the C it
// drains into a CRC-16/CCITT-FALSE (sw/firmware/grx_bulk.h) in this
// carrier's own instance; the bytes are already in hand, so no extra wire
// traffic is involved.
void grx_uart_trace_c(grx_transport *t, int on);

// That CRC and its length, so a test can compare what 'G' streamed with
// what 'D' returns from C's DDR without a second read.  *len is 0, and the
// return 0, when tracing is off or no traced 'G' has completed.
uint16_t grx_uart_last_c(grx_transport *t, uint32_t *len);

#ifdef __cplusplus
}
#endif

#endif // GRX_UART_H
