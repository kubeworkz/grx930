// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Gridworkz
// -----------------------------------------------------------------------------
// test_a7_recovery.c -- A7's no-reset half from
// doc/grx930_route_a_driver_scope.md, against the DPI model.
//
//   A7  Reset/recovery: transport drop mid-command, module/unload reload,
//       and buffer leak check: no allocated block survives a failed run.
//
// The wedged-device reset half is NOT here: G1 is open (there is no reset
// register in the CSR map), so unwedging the device still needs a board
// power cycle.  What is testable without a reset register is the carrier
// dropping mid-command and a close/reopen:
//
//   1. the carrier fails on the fourth register write, so submit() reports
//      GRX_E_BUS with no START written;
//   2. the carrier fails on the first drain poll, so a command that
//      started is never reported complete;
//   3. after either failure, close() and reopen must leave no DDR block
//      behind.  The whole writable window (0x8000..0x9C00) allocates in
//      one piece, which it cannot do if any block from the failed run
//      survived, and the same A/B/C spans come back afterwards.
//
// The driver is userspace, so the scope's module unload/reload is the
// close/reopen here; there is no kernel module on this path.
// -----------------------------------------------------------------------------

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ---- Allocation counter ---------------------------------------------------
//
// The test links with -Wl,--wrap=malloc,--wrap=calloc,--wrap=free, so every
// allocation this binary makes (the handle, and the shim's GEMM buffers)
// goes through these.  A block that is not freed leaves `live` above the
// baseline, which a freshly zeroed reopened handle cannot hide.
static long live;

void *__real_malloc(size_t size);
void *__real_calloc(size_t count, size_t size);
void __real_free(void *p);

void *__wrap_malloc(size_t size)
{
    void *p = __real_malloc(size);

    if (p)
        live++;
    return p;
}

void *__wrap_calloc(size_t count, size_t size)
{
    void *p = __real_calloc(count, size);

    if (p)
        live++;
    return p;
}

void __wrap_free(void *p)
{
    if (p)
        live--;
    __real_free(p);
}

#include "grx_npu.h"
#include "grx_dpi.h"
#include "grx_bulk.h"        // GRX_BULK_START, GRX_BULK_RO_LO
#include "npu_dpi_shim.h"    // npu_dpi_mem_write/read

#define POISON 0xA5A5A5A5u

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

// open() resets the model's DDR, so the firmware's descriptor page has to
// be written again before every enumerate().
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

// ---- A carrier that drops on a chosen operation -----------------------------
//
// Writes and reads fail once their counter reaches zero; -1 is unlimited.
// open/close still delegate, so a close is not itself a failure.

typedef struct {
    grx_transport  base;
    grx_transport *inner;
    int            writes_left;
    int            reads_left;
} drop_bus;

static grx_status drop_open(grx_transport *t, const char *path)
{
    drop_bus *d = (drop_bus *)t;

    return d->inner->open ? d->inner->open(d->inner, path) : GRX_OK;
}

static void drop_close(grx_transport *t)
{
    drop_bus *d = (drop_bus *)t;

    if (d->inner->close)
        d->inner->close(d->inner);
}

static grx_status drop_read32(grx_transport *t, uint32_t addr, uint32_t *out)
{
    drop_bus *d = (drop_bus *)t;

    if (d->reads_left == 0)
        return GRX_E_BUS;
    if (d->reads_left > 0)
        d->reads_left--;
    return d->inner->read32(d->inner, addr, out);
}

static grx_status drop_write32(grx_transport *t, uint32_t addr, uint32_t val)
{
    drop_bus *d = (drop_bus *)t;

    if (d->writes_left == 0)
        return GRX_E_BUS;
    if (d->writes_left > 0)
        d->writes_left--;
    return d->inner->write32(d->inner, addr, val);
}

static grx_status drop_upload(grx_transport *t, uint32_t addr,
                              const void *buf, uint32_t len)
{
    drop_bus *d = (drop_bus *)t;

    return d->inner->upload(d->inner, addr, buf, len);
}

static grx_status drop_download(grx_transport *t, uint32_t addr,
                                void *buf, uint32_t len)
{
    drop_bus *d = (drop_bus *)t;

    return d->inner->download(d->inner, addr, buf, len);
}

static grx_status drop_advance(grx_transport *t, uint32_t cycles)
{
    drop_bus *d = (drop_bus *)t;

    return d->inner->advance ? d->inner->advance(d->inner, cycles)
                             : GRX_OK;
}

static void drop_init(drop_bus *d, grx_transport *inner)
{
    memset(d, 0, sizeof *d);
    d->base.name     = "drop";
    d->base.open     = drop_open;
    d->base.close    = drop_close;
    d->base.read32   = drop_read32;
    d->base.write32  = drop_write32;
    d->base.upload   = drop_upload;
    d->base.download = drop_download;
    d->base.advance  = drop_advance;
    d->inner = inner;
    d->writes_left = -1;
    d->reads_left  = -1;
}

// Allocate A, B and C for a 2x2x2 INT8 GEMM, and fill them for one.
static grx_status place(grx_npu *n, uint32_t *a, uint32_t *b, uint32_t *c,
                        uint32_t *good_c)
{
    grx_status st;

    if ((st = grx_npu_alloc(n, 4u, 4u, a)) != GRX_OK)
        return st;
    if ((st = grx_npu_alloc(n, 4u, 4u, b)) != GRX_OK)
        return st;
    if ((st = grx_npu_alloc(n, 16u, 4u, c)) != GRX_OK)
        return st;

    fill(*a, 4u, 0x01010101u);
    fill(*b, 4u, 0x01010101u);
    fill(*c, 16u, POISON);
    *good_c = *c;
    return GRX_OK;
}

// The counter has to see the handle, or the check below means nothing.
static void count_case(const char *where, long baseline, long expect)
{
    char msg[160];

    snprintf(msg, sizeof msg, "%s: %ld outstanding (want %ld)", where,
             live, expect);
    check(msg, live == baseline + expect);
}

int main(void)
{
    grx_transport *dpi = grx_dpi_transport();
    drop_bus d;
    grx_npu *n = NULL;
    grx_npu_gemm g;
    grx_status st;
    uint32_t a = 0, b = 0, c = 0, a2 = 0, b2 = 0, c2 = 0;
    long baseline = live;

    printf("=== A7: transport drop, close and reopen (no reset) ===\n");

    // ---- 1: the carrier fails mid-submission -------------------------
    printf("\n=== the carrier fails on the fourth register write ===\n");

    drop_init(&d, dpi);
    d.writes_left = 3;

    st = grx_npu_open(&n, &d.base, NULL);
    check_status("open over the carrier", st, GRX_OK);
    if (!n) {
        printf("\n=== RESULT: %d passed, %d failed ===\n", pass, fail);
        return 1;
    }
    check("the counter sees the handle allocation", live == baseline + 1);

    write_descriptor();
    check_status("enumerate", grx_npu_enumerate(n, 2000u), GRX_OK);
    check_status("place A, B and C", place(n, &a, &b, &c, &c2), GRX_OK);

    memset(&g, 0, sizeof g);
    g.m = 2u;
    g.n = 2u;
    g.k = 2u;
    g.a_base = a;
    g.b_base = b;
    g.c_base = c;
    g.prec = 0u;   // NPU_PREC_INT8

    check_status("the broken submit is GRX_E_BUS", grx_npu_submit(n, &g),
                 GRX_E_BUS);
    check("no START was written, so C is still the poison",
          region_is(c, 4u, POISON));
    check("no ERROR was latched", grx_npu_error(n) == 0);
    check("and nothing was queued", (queue_stat(n) & 0x1Fu) == 0u);
    check("only m/n/k reached the device: A_BASE is still zero",
          grx_npu_read_csr(n, 0x14u, &a2) == GRX_OK && a2 == 0u);

    // A leak in close() would leave the handle allocated, so this is the
    // real check: the counter, not a freshly zeroed reopened handle.
    count_case("before close", baseline, 1);
    grx_npu_close(n);
    n = NULL;
    count_case("after close", baseline, 0);

    // Reopen with a healthy carrier: the failed run's blocks must be gone.
    st = grx_npu_open(&n, dpi, NULL);
    check_status("reopen after the drop", st, GRX_OK);
    if (!n) {
        printf("\n=== RESULT: %d passed, %d failed ===\n", pass, fail);
        return 1;
    }
    check("the reopened handle is counted too", live == baseline + 1);
    write_descriptor();
    check_status("enumerate after the reopen", grx_npu_enumerate(n, 2000u),
                 GRX_OK);

    check_status("the same A/B/C spans come back", place(n, &a2, &b2, &c2,
                                                        &c),
                 GRX_OK);
    check("and they are the addresses of the failed run",
          a2 == a && b2 == b && c2 == c);

    check_status("a legal submit is accepted", grx_npu_submit(n, &g), GRX_OK);
    check_status("and completes", grx_npu_drain(n, 20000u), GRX_OK);
    check("its C is 2 everywhere (k = 2)", region_is(c2, 4u, 2u));

    check_status("free A", grx_npu_free(n, a2), GRX_OK);
    check_status("a double free is refused", grx_npu_free(n, a2), GRX_E_ARG);
    check_status("an unknown block is refused",
                 grx_npu_free(n, GRX_BULK_START + 0x400u), GRX_E_ARG);
    check_status("zero bytes is refused", grx_npu_alloc(n, 0u, 4u, &a2),
                 GRX_E_ARG);
    check_status("a non-power-of-two alignment is refused",
                 grx_npu_alloc(n, 4u, 3u, &a2), GRX_E_ARG);

    grx_npu_close(n);
    n = NULL;
    count_case("after the reopened close", baseline, 0);

    // ---- 2: the carrier fails mid-command ----------------------------
    printf("\n=== the carrier fails on the first drain poll ===\n");

    drop_init(&d, dpi);
    st = grx_npu_open(&n, &d.base, NULL);
    check_status("open over the carrier", st, GRX_OK);
    if (!n) {
        printf("\n=== RESULT: %d passed, %d failed ===\n", pass, fail);
        return 1;
    }
    write_descriptor();
    check_status("enumerate", grx_npu_enumerate(n, 2000u), GRX_OK);
    check_status("place A, B and C", place(n, &a, &b, &c, &c2), GRX_OK);
    check_status("the command is accepted", grx_npu_submit(n, &g), GRX_OK);
    count_case("after the GEMM buffers were freed", baseline, 1);

    d.reads_left = 0;   // from here the carrier answers nothing
    check_status("the drain reports the drop, not a completion",
                 grx_npu_drain(n, 2000u), GRX_E_BUS);
    check("the model is still running and never said DONE",
          (npu_dpi_csr_read(NPU_CSR_STATUS) & NPU_STATUS_DONE) == 0u &&
          (npu_dpi_csr_read(NPU_CSR_STATUS) & NPU_STATUS_BUSY) != 0u);

    count_case("after the failed drain", baseline, 1);
    grx_npu_close(n);
    n = NULL;
    count_case("after that close", baseline, 0);

    st = grx_npu_open(&n, dpi, NULL);
    check_status("reopen after the drain drop", st, GRX_OK);
    if (!n) {
        printf("\n=== RESULT: %d passed, %d failed ===\n", pass, fail);
        return 1;
    }
    write_descriptor();
    check_status("enumerate after the reopen", grx_npu_enumerate(n, 2000u),
                 GRX_OK);

    check_status("the same A/B/C spans come back", place(n, &a2, &b2, &c2,
                                                        &c),
                 GRX_OK);
    check("and they are the addresses of the failed run",
          a2 == a && b2 == b && c2 == c);

    check_status("a legal submit is accepted", grx_npu_submit(n, &g), GRX_OK);
    check_status("and completes", grx_npu_drain(n, 20000u), GRX_OK);
    check("its C is 2 everywhere (k = 2)", region_is(c2, 4u, 2u));
    check("and the queue ends empty", (queue_stat(n) & 0x1Fu) == 0u);

    grx_npu_free(n, a2);
    grx_npu_free(n, b2);
    grx_npu_free(n, c2);
    grx_npu_close(n);
    count_case("after the last close", baseline, 0);

    printf("\n=== RESULT: %d passed, %d failed ===\n", pass, fail);
    return fail ? 1 : 0;
}
