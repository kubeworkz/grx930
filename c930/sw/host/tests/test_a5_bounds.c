// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Gridworkz
// -----------------------------------------------------------------------------
// test_a5_bounds.c -- acceptance test A5 from
// doc/grx930_route_a_driver_scope.md, against the DPI model.
//
//   A5  Bounds: oversized (>64 KB), unaligned (base[1:0] != 0) and
//       overlapping buffers are rejected before any DMA.
//
// Every refusal is checked three ways: the status, the destination C
// (still the poison this test wrote), and the command registers (no base
// reached the device, so nothing was half-programmed).  The poison is what
// proves "before any DMA": only a command that ran writes C, and every
// refusal therefore leaves C untouched.  A legal GEMM after the refusals
// shows the device is not wedged.
// -----------------------------------------------------------------------------

#include <stdio.h>
#include <string.h>

#include "grx_npu.h"
#include "grx_dpi.h"
#include "grx_bulk.h"        // GRX_BULK_START, GRX_BULK_END, GRX_COMP_ADDR
#include "npu_dpi_shim.h"    // the register model and its DDR

#define A_BASE   0x8000u
#define B_BASE   0x8400u
#define C_BASE   0x8800u
#define A_M      8u
#define B_N      12u
#define B_K      16u
#define C_WORDS  (A_M * B_N)
#define POISON   0xA5A5A5A5u
#define UPLOAD   0x8C00u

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

static uint32_t csr(grx_npu *n, uint32_t off)
{
    uint32_t v = 0;

    (void)grx_npu_read_csr(n, off, &v);
    return v;
}

static uint32_t queue_stat(grx_npu *n)
{
    uint32_t v = 0;

    (void)grx_npu_read_csr(n, 0x38u, &v);
    return v;
}

static void base_gemm(grx_npu_gemm *g)
{
    memset(g, 0, sizeof *g);
    g->m = A_M;
    g->n = B_N;
    g->k = B_K;
    g->a_base = A_BASE;
    g->b_base = B_BASE;
    g->c_base = C_BASE;
    g->prec = 0u;   // NPU_PREC_INT8
}

// One refused submission, with the three checks every case shares.
static void refuse(grx_npu *n, const char *name, const grx_npu_gemm *g)
{
    char msg[160];
    grx_status st = grx_npu_submit(n, g);

    snprintf(msg, sizeof msg, "%s: refused", name);
    check_status(msg, st, GRX_E_RANGE);

    snprintf(msg, sizeof msg, "%s: no ERROR was latched", name);
    check(msg, grx_npu_error(n) == 0);

    snprintf(msg, sizeof msg, "%s: nothing was queued", name);
    check(msg, (queue_stat(n) & 0x1Fu) == 0u);

    snprintf(msg, sizeof msg, "%s: no base register was written", name);
    check(msg, csr(n, 0x14u) == 0u && csr(n, 0x18u) == 0u &&
                csr(n, 0x1Cu) == 0u);

    snprintf(msg, sizeof msg, "%s: C is still the poison", name);
    check(msg, region_is(C_BASE, C_WORDS, POISON));
}

static void refuse_upload(grx_npu *n, const char *name, uint32_t addr,
                          uint32_t len, grx_status want)
{
    char msg[160];
    uint8_t byte = (uint8_t)npu_dpi_mem_read(addr);
    grx_status st = grx_npu_upload(n, addr, &byte, len);

    snprintf(msg, sizeof msg, "%s: refused", name);
    check_status(msg, st, want);

    snprintf(msg, sizeof msg, "%s: no ERROR was latched", name);
    check(msg, grx_npu_error(n) == 0);

    snprintf(msg, sizeof msg, "%s: nothing was queued", name);
    check(msg, (queue_stat(n) & 0x1Fu) == 0u);

    snprintf(msg, sizeof msg, "%s: the first byte is unmodified", name);
    check(msg, npu_dpi_mem_read(addr) == (int)byte);
}

int main(void)
{
    grx_transport *t = grx_dpi_transport();
    grx_npu *n = NULL;
    grx_npu_gemm g;
    grx_status st;
    uint32_t w[GRX_DESC_WORDS];
    int i;

    printf("=== A5: bounds are refused before any DMA ===\n");

    st = grx_npu_open(&n, t, NULL);
    check_status("open the DPI model", st, GRX_OK);
    if (!n) {
        printf("\n=== RESULT: %d passed, %d failed ===\n", pass, fail);
        return 1;
    }

    // The firmware's descriptor page, as A1 reads it.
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

    check_status("enumerate", grx_npu_enumerate(n, 2000u), GRX_OK);
    if (!grx_npu_descriptor(n)) {
        printf("\n=== RESULT: %d passed, %d failed ===\n", pass, fail);
        grx_npu_close(n);
        return 1;
    }

    fill(A_BASE, A_M * B_K, POISON);
    fill(B_BASE, B_K * B_N, POISON);
    fill(C_BASE, C_WORDS * 4u, POISON);
    fill(UPLOAD, 16u, POISON);

    printf("\n=== alignment ===\n");
    base_gemm(&g);
    g.a_base = A_BASE + 1u;
    refuse(n, "unaligned A", &g);

    base_gemm(&g);
    g.b_base = B_BASE + 2u;
    refuse(n, "unaligned B", &g);

    base_gemm(&g);
    g.c_base = C_BASE + 3u;
    refuse(n, "unaligned C", &g);

    printf("\n=== the window ===\n");
    base_gemm(&g);
    g.a_base = GRX_BULK_START - 4u;
    refuse(n, "A below the window", &g);

    base_gemm(&g);
    g.a_base = GRX_BULK_END;
    refuse(n, "A at the window's end", &g);

    base_gemm(&g);
    g.a_base = GRX_BULK_END - 4u;
    refuse(n, "A straddling the window's end", &g);

    base_gemm(&g);
    g.b_base = GRX_BULK_END - 4u;
    refuse(n, "B straddling the window's end", &g);

    printf("\n=== overlap ===\n");
    base_gemm(&g);
    g.b_base = A_BASE + 0x40u;
    refuse(n, "B inside A", &g);

    base_gemm(&g);
    g.c_base = A_BASE + 0x40u;
    refuse(n, "C inside A", &g);

    base_gemm(&g);
    g.c_base = B_BASE + 0x40u;
    refuse(n, "C inside B", &g);

    printf("\n=== bulk: oversized, read-only and empty ===\n");
    refuse_upload(n, "an upload past the window", UPLOAD, 0x7001u,
                  GRX_E_RANGE);
    refuse_upload(n, "an upload over 64 KB", GRX_BULK_START, 0x10001u,
                  GRX_E_RANGE);
    refuse_upload(n, "an upload to the completion page", GRX_COMP_ADDR, 16u,
                  GRX_E_RANGE);
    refuse_upload(n, "an empty upload", UPLOAD, 0u, GRX_E_CHUNK);

    // Nothing above reached the device, so a legal GEMM must still work.
    printf("\n=== the device is not wedged ===\n");
    fill(A_BASE, A_M * B_K, 0x01010101u);
    fill(B_BASE, B_K * B_N, 0x01010101u);
    base_gemm(&g);
    check_status("a legal GEMM is accepted", grx_npu_submit(n, &g), GRX_OK);
    check_status("and completes", grx_npu_drain(n, 20000u), GRX_OK);
    check("its C is 16 everywhere (k = 16)",
          region_is(C_BASE, C_WORDS, 16u));
    check("and the queue is empty",
          (queue_stat(n) & 0x1Fu) == 0u);

    grx_npu_close(n);

    printf("\n=== RESULT: %d passed, %d failed ===\n", pass, fail);
    return fail ? 1 : 0;
}
