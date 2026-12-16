// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Gridworkz
// -----------------------------------------------------------------------------
// uart_fw_sim.h -- a simulated v1 firmware on the far end of a pty.
//
// U1-U6 (doc/G3_bulk_ddr_upload.md) and I2-I4 (tests/test_i1_gemm_cmd.c,
// doc/G4_completion_contract.md) are tests of the wire, so they need a peer
// that answers like sw/firmware/uart_gemm_test.c does.  This is that peer:
// the same 'U'/'D' two-phase framing, the same window and chunk rules
// from sw/firmware/grx_bulk.h, the same CRC, the same "ERR_BULK" reply, and a
// 64 KB DDR with the descriptor page the firmware publishes at boot.  It runs
// in a forked child on the master side of a pty; the driver under test is the
// ordinary grx_uart carrier on the slave side, so every byte crosses a real
// tty line discipline.
//
// It is not the firmware: it computes GEMMs in C rather than on hardware,
// and it does not emit the boot banner.  Its 'G' and 'Q' paths speak the
// firmware's framing, on the FW_GEMM_A/B/C and FW_F0_A/B/C buffers.
// -----------------------------------------------------------------------------

#ifndef UART_FW_SIM_H
#define UART_FW_SIM_H

#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    UART_FW_NORMAL = 0,     // answers as the firmware does
    UART_FW_FAULT_RANGE,    // one-shot: refuse the first legal command, code 1
    UART_FW_FAULT_CRC,      // one-shot: refuse the first legal payload, code 2
    UART_FW_FAULT_CHUNK,    // one-shot: refuse the first legal command, code 3
    UART_FW_FAULT_GEMM      // one-shot: fail the first 'G' before it writes C
} uart_fw_mode;

// The GEMM command's fixed A/B/C bases in the simulated DDR, which the
// descriptor publishes and U5 checks (uart_gemm_test.c GEMM_A/B/C_ADDR).
#define FW_GEMM_A 0x9000u
#define FW_GEMM_B 0x9400u
#define FW_GEMM_C 0x9800u

// Counters the child hands back when it exits.  A test that says "64 chunks"
// should be able to show 64 commands arrived, not just infer it.
typedef struct {
    uint32_t uploads;    // 'U' payloads accepted and written to DDR
    uint32_t downloads;  // 'D' payloads sent
    uint32_t refusals;   // "ERR_BULK" replies sent
    uint32_t unknown;    // bytes that were not a command
} uart_fw_stats;

typedef struct {
    pid_t pid;
    int   stats;   // read end of the counters pipe, -1 when closed
} uart_fw;

// Create a pty, fork the firmware onto its master, and return the slave's
// path in `path` for the driver to open.  Returns 0, or -1 with nothing forked.
int uart_fw_spawn(uart_fw *fw, char *path, size_t path_size, uart_fw_mode mode);

// Reap the child (it exits when the last slave descriptor closes) and, if
// `out` is not NULL, fill it with the counters.  Returns the child's exit
// status, or -1 if it had to be killed or never ran.
int uart_fw_stop(uart_fw *fw, uart_fw_stats *out);

#ifdef __cplusplus
}
#endif

#endif // UART_FW_SIM_H
