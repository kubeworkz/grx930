// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Gridworkz
// -----------------------------------------------------------------------------
// test_a6_error.c -- acceptance test A6 from
// doc/grx930_route_a_driver_scope.md, against the DPI model.
//
//   A6  Error path: STATUS.ERROR set by the device surfaces as a failed
//       command with the error code, and the next START succeeds.
//
// The driver pre-checks every range (A5), so submit() cannot produce a
// device ERROR; the fault is injected at the register level instead, as a
// board with a bad firmware image would.  The device itself refuses a base
// past its 64 KB DDR (a stricter window than that is the driver's, A5): a
// raw CTRL.START with such a base latches STATUS.ERROR with nothing
// queued, and drain() reports it as GRX_E_DEVICE.  The next submit()
// clears ERROR, as the RTL's CTRL write does, and completes normally.
// -----------------------------------------------------------------------------

#include <stdio.h>
#include <string.h>

#include "grx_npu.h"
#include "grx_dpi.h"
#include "grx_bulk.h"        // GRX_BULK_START, GRX_BULK_END
#include "npu_dpi_shim.h"    // NPU_CSR_STATUS, NPU_STATUS_ERROR

#define A_BASE   0x8000u
#define B_BASE   0x8400u
#define C_FAIL   0x8C00u
#define C_GOOD   0x8C10u
#define POISON   0xA5A5A5A5u

// A 2x2 INT8 GEMM needs 4 B for A and 16 B for C, so these are past the
// device's 64 KB DDR from either end.
#define A_OVER   0xFFFEu
#define C_OVER   0xFFF8u

static int pass, fail;

static void check(const char *what, int cond)
{
    if (cond) { printf("  [PASS] %s\n", what); pass++; }
    else      { printf("  [FAIL] %s\n", what); fail++; }
}

static void check_status(const char *what, grx_status got, grx_status want)
{
    if (got == want) {
        printf("  [PASS] %s\n", what);
        pass++;
    } else {
        printf("  [FAIL] %s (got %s, want %s)\n", what,
               grx_status_name(got), grx_status_name(want));
        fail++;
    }
}

static void fill(uint32_t addr, uint32_t bytes, uint32_t word)
{
    uint32_t i;

    for (i = 0; i + 4u <= bytes; i += 4u)
        npu_dpi_mem_write(addr + i, word, 0xFu);
}

static uint32_t read_word(uint32_t addr)
{
    uint32_t v = 0;
    int i;

    for (i = 0; i < 4; i++)
        v |= (uint32_t)npu_dpi_mem_read(addr + (uint32_t)i) << (8 * i);
    return v;
}

static int region_is(uint32_t addr, uint32_t words, uint32_t want)
{
    uint32_t i;

    for (i = 0; i < words; i++)
        if (read_word(addr + 4u * i) != want)
            return 0;
    return 1;
}

static uint32_t queue_stat(grx_npu *n)
{
    uint32_t v = 0;

    (void)grx_npu_read_csr(n, 0x38u, &v);
    return v;
}

static void write_descriptor(void)
{
    uint32_t w[GRX_DESC_WORDS];
    int i;

    memset(w, 0, sizeof w);
    w[GRX_DESC_W_MAGIC]     = GRX_DESC_MAGIC;
    w[GRX_DESC_W_VERSION]   = GRX_DESC_VERSION;
    w[GRX_DESC_W_PROTO]     = GRX_BULK_PROTO_VERSION;
    w[GRX_DESC_W_MAX_M]     = 8u;
    w[GRX_DESC_W_MAX_N]     = 12u;
    w[GRX_DESC_W_MAX_K]     = 16u;
    w[GRX_DESC_W_QUEUE]     = NPU_CMD_QUEUE_DEPTH;
    w[GRX_DESC_W_DDR]       = GRX_NPU_DDR_WINDOW;
    w[GRX_DESC_W_CHUNK]     = GRX_BULK_CHUNK;
    w[GRX_DESC_W_START]     = GRX_BULK_START;
    w[GRX_DESC_W_END]       = GRX_BULK_END;
    w[GRX_DESC_W_COMP]      = GRX_COMP_ADDR;
    w[GRX_DESC_W_COMPVER]   = GRX_COMP_VERSION;
    w[GRX_DESC_W_FLAGS]     = GRX_DESC_FLAG_IRQ | GRX_DESC_FLAG_COMP_PAGE |
                              GRX_DESC_FLAG_TILE_LIMITS;
    w[GRX_DESC_W_A]         = 0x9000u;
    w[GRX_DESC_W_B]         = 0x9400u;
    w[GRX_DESC_W_C]         = 0x9800u;

    for (i = 0; i < (int)GRX_DESC_WORDS; i++)
        npu_dpi_mem_write(GRX_DESC_ADDR + 4u * (uint32_t)i, w[i], 0xFu);
}

// A raw CTRL.START at the register level, as a bad firmware image leaves
// the registers.  The device, not the driver, decides about the range.
static void raw_start(grx_npu *n, uint32_t m, uint32_t nn, uint32_t k,
                      uint32_t a, uint32_t b, uint32_t c)
{
    (void)grx_npu_write_csr(n, 0x08u, m);
    (void)grx_npu_write_csr(n, 0x0Cu, nn);
    (void)grx_npu_write_csr(n, 0x10u, k);
    (void)grx_npu_write_csr(n, 0x14u, a);
    (void)grx_npu_write_csr(n, 0x18u, b);
    (void)grx_npu_write_csr(n, 0x1Cu, c);
    (void)grx_npu_write_csr(n, 0x20u, 0u);
    (void)grx_npu_write_csr(n, 0x00u, 0x1u);
}

static void error_case(grx_npu *n, const char *name, uint32_t a, uint32_t b,
                       uint32_t c)
{
    char msg[160];

    raw_start(n, 2u, 2u, 2u, a, b, c);

    snprintf(msg, sizeof msg, "%s: the device latched STATUS.ERROR", name);
    check(msg, (grx_npu_status_bits(n) & NPU_STATUS_ERROR) != 0u);
    check(msg, grx_npu_error(n) == 1);

    snprintf(msg, sizeof msg, "%s: nothing ran, so DONE is clear", name);
    check(msg, (grx_npu_status_bits(n) & NPU_STATUS_DONE) == 0u);

    snprintf(msg, sizeof msg, "%s: no command was queued", name);
    check(msg, (queue_stat(n) & 0x1Fu) == 0u);

    snprintf(msg, sizeof msg, "%s: C is still the poison", name);
    check(msg, region_is(C_FAIL, 4u, POISON));

    snprintf(msg, sizeof msg, "%s: drain reports GRX_E_DEVICE", name);
    check_status(msg, grx_npu_drain(n, 2000u), GRX_E_DEVICE);
}

int main(void)
{
    grx_transport *t = grx_dpi_transport();
    grx_npu *n = NULL;
    grx_npu_gemm g;
    grx_status st;

    printf("=== A6: STATUS.ERROR, and the next START ===\n");

    st = grx_npu_open(&n, t, NULL);
    check_status("open the DPI model", st, GRX_OK);
    if (!n) {
        printf("\n=== RESULT: %d passed, %d failed ===\n", pass, fail);
        return 1;
    }

    write_descriptor();
    check_status("enumerate", grx_npu_enumerate(n, 2000u), GRX_OK);

    fill(C_FAIL, 4u * 4u, POISON);
    fill(A_BASE, 4u, 0x01010101u);
    fill(B_BASE, 4u, 0x01010101u);

    // Addresses past the device's DDR: the device refuses them, though the
    // driver would have screened them before any write (that is A5).
    printf("\n=== a fault from the device ===\n");
    error_case(n, "A past the device's DDR", A_OVER, B_BASE, C_FAIL);

    // ERROR is sticky until the next START, and the next raw START still
    // refuses a bad C.
    error_case(n, "C past the device's DDR", A_BASE, B_BASE, C_OVER);

    // A legal submit clears ERROR and completes.
    printf("\n=== the next START succeeds ===\n");
    memset(&g, 0, sizeof g);
    g.m = 2u;
    g.n = 2u;
    g.k = 2u;
    g.a_base = A_BASE;
    g.b_base = B_BASE;
    g.c_base = C_GOOD;
    g.prec = 0u;   // NPU_PREC_INT8

    check_status("a legal GEMM is accepted", grx_npu_submit(n, &g), GRX_OK);
    check("the START cleared STATUS.ERROR", grx_npu_error(n) == 0);
    check_status("and it completes", grx_npu_drain(n, 20000u), GRX_OK);
    check("its C is 2 everywhere (k = 2)", region_is(C_GOOD, 4u, 2u));
    check("the failed C is still the poison", region_is(C_FAIL, 4u, POISON));
    check("and the queue is empty", (queue_stat(n) & 0x1Fu) == 0u);

    grx_npu_close(n);

    printf("\n=== RESULT: %d passed, %d failed ===\n", pass, fail);
    return fail ? 1 : 0;
}
