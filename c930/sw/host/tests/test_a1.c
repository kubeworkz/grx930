// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Gridworkz
// -----------------------------------------------------------------------------
// test_a1.c -- acceptance test A1 from doc/grx930_route_a_driver_scope.md.
//
//   A1  Enumerate: device found, PTA_ID magic and caps read; a dead or
//       absent bus fails in < 2 s with a distinct error, never a hang.
//
// It runs against sim/npu_dpi_shim.c, which is A9's carrier ("A1-A8 run
// against npu_dpi_shim in CI").  The shim zeroes DDR at init, so this test
// writes the G3 descriptor page at 0x9C00 first -- exactly what the
// firmware does at boot, and what the driver then reads with 'D'.
//
// What is NOT tested here: the UART carrier (U1-U6), the queue-full guard
// (A4) and the batch completion rule (A3).  Those are the next tests; A1 is
// enumeration only.
// -----------------------------------------------------------------------------

#include <stdio.h>
#include <string.h>

// The shim header aliases NPU_REG_* itself, so the register map header
// (sw/c930_npu_driver.h) is deliberately not included here: two copies
// of the same names are a compile error, and this test needs none of it.
#include "grx_npu.h"
#include "grx_dpi.h"
#include "grx_bulk.h"       // GRX_DESC_*, GRX_BULK_*
#include "npu_dpi_shim.h"    // NPU_PTA_ID_MAGIC, the model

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

// The descriptor the firmware writes at boot.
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
    w[GRX_DESC_W_QUEUE]     = 4u;   // NPU_QUEUE_DEPTH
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

// ---- A bus that says nothing, or answers with a fault -----------------------

typedef struct {
    grx_transport base;
    grx_status fail;
} fake_bus;

static grx_status fake_open(grx_transport *t, const char *path)
{
    (void)t;
    (void)path;
    return GRX_OK;
}

static void fake_close(grx_transport *t)
{
    (void)t;
}

static grx_status fake_read32(grx_transport *t, uint32_t addr, uint32_t *out)
{
    fake_bus *f = (fake_bus *)t;

    (void)addr;
    if (out)
        *out = 0;
    return f->fail;
}

static grx_status fake_upload(grx_transport *t, uint32_t addr,
                              const void *buf, uint32_t len)
{
    (void)t;
    (void)addr;
    (void)buf;
    (void)len;
    return GRX_E_UNSUPPORTED;
}

static grx_status fake_download(grx_transport *t, uint32_t addr,
                                void *buf, uint32_t len)
{
    (void)t;
    (void)addr;
    (void)buf;
    (void)len;
    return GRX_E_UNSUPPORTED;
}

static void fake_init(fake_bus *f, const char *name, grx_status fail)
{
    memset(f, 0, sizeof *f);
    f->base.name = name;
    f->base.open = fake_open;
    f->base.close = fake_close;
    f->base.read32 = fake_read32;
    f->base.upload = fake_upload;
    f->base.download = fake_download;
    f->fail = fail;
}

// ---- A1 --------------------------------------------------------------------

static void test_live_model(void)
{
    grx_transport *t = grx_dpi_transport();
    grx_npu *n = NULL;
    const grx_npu_caps *caps;
    const grx_npu_desc *desc;
    grx_status st;
    uint32_t t0, ms;

    printf("\n=== A1: live DPI model ===\n");

    // The transport's open() is a board reset, and resets zero the
    // model's DDR, so the firmware's descriptor page has to follow it.
    t0 = grx_npu_now_ms();
    st = grx_npu_open(&n, t, NULL);
    check_status("open the model", st, GRX_OK);
    if (!n)
        return;

    write_descriptor();      // what the firmware does at boot

    st = grx_npu_enumerate(n, 2000u);
    ms = grx_npu_now_ms() - t0;

    check_status("enumerate succeeds", st, GRX_OK);
    check("enumeration completes in < 2 s", ms < 2000u);

    caps = grx_npu_get_caps(n);
    check("PTA_ID was read", caps != NULL);
    check("PTA_ID magic",
          caps && (caps->id & 0xFFFFFF00u) == NPU_PTA_ID_MAGIC);
    check("geometry read (4 x 4, the model's own)",
          caps && caps->rows == 4u && caps->cols == 4u);
    check("no calibration engine on the digital build",
          caps && caps->has_cal == 0);
    check("no activation stage on the digital build",
          caps && caps->has_act == 0);
    check("no tile reported (PTA_CAPS2_TILE == 0)",
          caps && caps->tile == 0u);

    desc = grx_npu_descriptor(n);
    check("descriptor was read", desc != NULL);
    check("descriptor magic GRD1",
          desc && desc->words[GRX_DESC_W_MAGIC] == GRX_DESC_MAGIC);
    check("descriptor protocol is 2", desc && desc->proto == GRX_BULK_PROTO_VERSION);
    check("descriptor limits are 8 / 12 / 16",
          desc && desc->max_m == 8u && desc->max_n == 12u &&
          desc->max_k == 16u);
    check("queue depth is 4", desc && desc->queue_depth == 4u);
    check("bulk chunk is 256", desc && desc->chunk == GRX_BULK_CHUNK);
    check("bulk window is 0x8000-0xF000",
          desc && desc->bulk_start == GRX_BULK_START &&
          desc->bulk_end == GRX_BULK_END);
    check("completion page is 0x9E00", desc && desc->comp_page == GRX_COMP_ADDR);

    grx_npu_close(n);

    // A zero budget is a bound, not a hang: the driver must refuse rather
    // than block, and must say why.
    st = grx_npu_open(&n, t, NULL);
    check_status("reopen the model", st, GRX_OK);
    if (n) {
        write_descriptor();
        st = grx_npu_enumerate(n, 0u);
        check_status("a zero budget returns timeout, not a hang",
                     st, GRX_E_TIMEOUT);
        grx_npu_close(n);
    }
}

static void test_dead_bus(const char *label, grx_status fail_code,
                          grx_status want)
{
    fake_bus f;
    grx_npu *n = NULL;
    grx_status st;
    uint32_t t0, ms;

    printf("\n=== A1: %s ===\n", label);

    fake_init(&f, label, fail_code);
    t0 = grx_npu_now_ms();
    st = grx_npu_open(&n, &f.base, NULL);
    check_status("open says nothing to the bus", st, GRX_OK);
    if (!n)
        return;

    st = grx_npu_enumerate(n, 2000u);
    ms = grx_npu_now_ms() - t0;

    check_status("enumeration fails with a distinct error", st, want);
    check("it fails in < 2 s", ms < 2000u);

    grx_npu_close(n);
}

int main(void)
{
    fake_bus zero;
    grx_npu *n = NULL;
    grx_status st;

    printf("=== A1: enumerate (route A, against the DPI model) ===\n");

    test_live_model();

    test_dead_bus("timeout bus", GRX_E_TIMEOUT, GRX_E_TIMEOUT);
    test_dead_bus("faulting bus", GRX_E_BUS, GRX_E_BUS);
    test_dead_bus("absent device", GRX_E_ABSENT, GRX_E_ABSENT);

    // Answered, but not with our protocol: PTA_ID reads zero, which is not
    // the magic -- a mismatch must not look like a dead bus.
    printf("\n=== A1: wrong protocol ===\n");
    fake_init(&zero, "zero-pid", GRX_OK);
    st = grx_npu_open(&n, &zero.base, NULL);
    check_status("open succeeds", st, GRX_OK);
    if (n) {
        st = grx_npu_enumerate(n, 2000u);
        check_status("a zero PTA_ID is a protocol mismatch", st, GRX_E_PROTO);
        check("and it is not reported as absent", st != GRX_E_ABSENT);
        grx_npu_close(n);
    }

    printf("\n=== RESULT: %d passed, %d failed ===\n", pass, fail);
    return fail ? 1 : 0;
}
