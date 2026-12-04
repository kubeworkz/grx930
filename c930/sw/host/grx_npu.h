// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Gridworkz
// -----------------------------------------------------------------------------
// grx_npu.h -- route A's host-side driver for the C930 NPU.
//
// This is the scaffold grxcp's backend binds to (route A,
// doc/grx930_route_a_driver_scope.md D1-D5): a transport seam, the CSR
// layer, the queue-full guard and the completion rule
//
//     QUEUE_STAT.occupancy == 0 && STATUS.BUSY == 0
//
// which is the only correct test for a batch -- neither half is sufficient
// alone (sw/c930_npu_driver.h says why, and that is the register-level half
// of the same contract).
//
// The transport seam is here so the same driver runs over two very different
// carriers:
//
//   grx_dpi   in-process, against sim/npu_dpi_shim.c      (A1, A9 in CI)
//   grx_uart  POSIX termios, the G3 'U'/'D' framing      (U1-U6)
//
// A transport that has a register window implements read32/write32; one that
// does not returns GRX_E_UNSUPPORTED.  The UART firmware is command-based
// and has no register command, so over UART the CSR layer is the device
// descriptor page at 0x9C00 (G3) and the completion page at 0x9E00 (G4):
// enumerate() then leaves caps_valid = 0 rather than guessing a geometry.
// The MMIO/UIO transport is phase A2 and is deliberately not in this tree.
// -----------------------------------------------------------------------------

#ifndef GRX_NPU_H
#define GRX_NPU_H

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

// The 64 KB DDR model the descriptor must agree with (word 7).
#define GRX_NPU_DDR_WINDOW 65536u

// The GEMM command's fixed buffers (sw/firmware/uart_gemm_test.c).  A command
// carrier runs 'G' on exactly these and cannot be told others; a
// register-window carrier takes whatever grx_npu_gemm says.
#define GRX_GEMM_A_ADDR 0x9000u
#define GRX_GEMM_B_ADDR 0x9400u
#define GRX_GEMM_C_ADDR 0x9800u

// ---- Status ----------------------------------------------------------------

typedef enum {
    GRX_OK = 0,
    GRX_E_ARG,          // malformed request, refused before any bus traffic
    GRX_E_ABSENT,       // nothing answered at all
    GRX_E_TIMEOUT,      // something answered, too slowly
    GRX_E_BUS,          // the carrier reported an error
    GRX_E_PROTO,        // answered, but not the protocol we speak
    GRX_E_RANGE,        // outside the DDR window, unaligned, or overlapping
    GRX_E_CRC,          // a bulk chunk failed its CRC
    GRX_E_CHUNK,        // length outside 1..GRX_BULK_CHUNK
    GRX_E_FULL,         // START would be silently dropped
    GRX_E_DEVICE,       // STATUS.ERROR: the device refused the command
    GRX_E_UNSUPPORTED,  // this carrier cannot do it (A2 territory)
    GRX_E_NOMEM
} grx_status;

const char *grx_status_name(grx_status st);

// ---- Transport seam --------------------------------------------------------

typedef struct grx_transport grx_transport;

struct grx_transport {
    const char *name;

    grx_status (*open)(grx_transport *t, const char *path);
    void       (*close)(grx_transport *t);

    // Register window, full byte address (NPU0_BASE + offset).
    grx_status (*read32)(grx_transport *t, uint32_t addr, uint32_t *out);
    grx_status (*write32)(grx_transport *t, uint32_t addr, uint32_t val);

    // Bulk DDR, 1..GRX_BULK_CHUNK bytes per call (G3).
    grx_status (*upload)(grx_transport *t, uint32_t addr,
                         const void *buf, uint32_t len);
    grx_status (*download)(grx_transport *t, uint32_t addr,
                           void *buf, uint32_t len);

    // Command carriers, G4's 'G'.  They run on the firmware's own fixed
    // buffers, and they return only after the device has completed, so there
    // is no host-side FIFO to guard and nothing left to wait for.
    //   gemm  one GEMM; the streamed C is consumed to keep the framing,
    //         because the firmware has also written it into C's DDR
    //   drain nothing is outstanding, so it returns at once
    // 'Q' (a batch of identical GEMMs) has no hook: the driver has no
    // caller that batches, and a hook nothing calls is dead API.  I3 writes
    // that frame by hand instead, as U2-U4 write theirs.
    // A register-window carrier leaves both NULL and uses the CSR path.
    grx_status (*gemm)(grx_transport *t, uint32_t prec, uint32_t m,
                       uint32_t n, uint32_t k);
    grx_status (*drain)(grx_transport *t, uint32_t timeout_ms);

    // Optional: advance a model by `cycles` (the DPI shim needs it; a real
    // carrier leaves it NULL, because the device advances itself).
    grx_status (*advance)(grx_transport *t, uint32_t cycles);

    void *ctx;
};

// ---- What the device says about itself -------------------------------------
//
// CAPS* are the four read-only PTA words (c930_npu_driver.h); they describe
// the tile, not the SoC's buffer sizes.  A transport with no register window
// leaves caps_valid = 0.

typedef struct {
    uint32_t id;        // PTA_ID
    uint32_t rows;      // CAPS0: inputs a shot sums
    uint32_t cols;      // CAPS0: outputs a shot yields
    uint32_t din_w;     // CAPS0: operand width, bits
    uint32_t acc_w;     // CAPS0: accumulator width, bits
    uint32_t built;     // CAPS1: impairment mask this build accepts
    uint32_t banks;     // CAPS1: weight banks
    uint32_t abits;     // CAPS1: widest B_a that quantises
    uint32_t wbits;     // CAPS1: widest B_w that quantises
    uint32_t adcbits;   // CAPS1: widest B_adc
    uint32_t shot_mhz;  // CAPS2: 0 is an emulation, not a rate
    int      has_cal;   // CAPS2
    int      has_act;   // CAPS2
    uint32_t tile;      // CAPS2: PTA_TILE_*
    int      emulated;  // CAPS2: the error model, not photonics
} grx_npu_caps;

// The device descriptor page (G3): twenty words at 0x9C00.  A host cannot
// read MAX_M/N/K from the CSR map, so it takes the limits, the queue depth
// and the chunk size from here instead of assuming one SoC's parameters.

typedef struct {
    uint32_t words[20];   // as read, little-endian
    uint32_t version;
    uint32_t proto;
    uint32_t max_m, max_n, max_k;
    uint32_t queue_depth;
    uint32_t ddr_window;
    uint32_t chunk;
    uint32_t bulk_start, bulk_end;
    uint32_t comp_page;
    uint32_t comp_version;
    uint32_t flags;
    uint32_t a_base, b_base, c_base;
} grx_npu_desc;

// ---- One GEMM --------------------------------------------------------------

typedef struct {
    uint32_t m, n, k;
    uint32_t a_base, b_base, c_base;   // DDR byte addresses, 4-byte aligned
    uint32_t prec;                     // NPU_PREC_* (c930_npu_driver.h)
} grx_npu_gemm;

// ---- Device handle ---------------------------------------------------------

typedef struct grx_npu grx_npu;

grx_status grx_npu_open(grx_npu **out, grx_transport *t, const char *path);
void       grx_npu_close(grx_npu *n);
grx_transport *grx_npu_transport(grx_npu *n);

// A1: find the device and describe it.  Every read is bounded by
// `budget_ms`, and a bus that says nothing returns GRX_E_ABSENT or
// GRX_E_TIMEOUT rather than hanging.  Returns GRX_E_PROTO if the PTA magic
// or the descriptor magic is not what it must be.
grx_status grx_npu_enumerate(grx_npu *n, uint32_t budget_ms);

const grx_npu_desc *grx_npu_descriptor(const grx_npu *n);
const grx_npu_caps *grx_npu_get_caps(const grx_npu *n);

// Decoders, in grx_csr.c.  Both validate before returning and leave the
// output zeroed on a refusal.
grx_status grx_caps_decode(uint32_t id, uint32_t c0, uint32_t c1,
                            uint32_t c2, grx_npu_caps *c);
grx_status grx_desc_decode(const uint32_t *w, grx_npu_desc *d);

// CSR layer.  `off` is the offset inside NPU0's window (0x00..0x3C, and
// 0x100 upwards for the PTA block).  On a carrier without a register window
// this returns GRX_E_UNSUPPORTED.
grx_status grx_npu_read_csr(grx_npu *n, uint32_t off, uint32_t *out);
grx_status grx_npu_write_csr(grx_npu *n, uint32_t off, uint32_t val);

int      grx_npu_queue_occupancy(grx_npu *n);
int      grx_npu_queue_room(grx_npu *n);
uint32_t grx_npu_status_bits(grx_npu *n);
int      grx_npu_error(grx_npu *n);

// Program one GEMM and write START.  Refuses before any write if the shape
// exceeds the device's limits (descriptor, or the SoC defaults), if a buffer
// is unaligned, outside the window, or overlaps another, or if the queue has
// no room -- a START against a full FIFO is silently dropped by the device.
grx_status grx_npu_submit(grx_npu *n, const grx_npu_gemm *g);

// Wait for a BATCH: occupancy == 0 && !BUSY.  Returns GRX_E_DEVICE when
// the device latched ERROR with an empty queue and an idle engine, and
// GRX_E_TIMEOUT after `timeout_ms`.
//
// A command carrier has its own completion: 'G' returns only after the
// device completed, so nothing is ever outstanding there, a drain returns
// GRX_OK at once with `timeout_ms` unused, and a zero budget is GRX_OK too
// -- unlike a register-window carrier, where a zero budget on a running
// batch is GRX_E_TIMEOUT (A3).
grx_status grx_npu_drain(grx_npu *n, uint32_t timeout_ms);

// Bulk DDR, split into GRX_BULK_CHUNK chunks and window-checked first.
grx_status grx_npu_upload(grx_npu *n, uint32_t addr,
                          const void *buf, uint32_t len);
grx_status grx_npu_download(grx_npu *n, uint32_t addr,
                            void *buf, uint32_t len);

uint32_t grx_npu_now_ms(void);

#ifdef __cplusplus
}
#endif

#endif // GRX_NPU_H
