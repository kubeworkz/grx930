// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Gridworkz
// -----------------------------------------------------------------------------
// test_a3_batch.c -- acceptance tests A3 and A4 from
// doc/grx930_route_a_driver_scope.md, against the DPI model.
//
//   A3  Batch completion: eight commands through submit(), and the driver
//       must not report the batch done early.  The trap is exercised, not
//       assumed: the model is stepped one cycle at a time to the first
//       completion, where DONE is set and BUSY is clear while four commands
//       are still queued -- exactly the state a DONE-then-BUSY poll accepts.
//
//   A4  Queue full: submitting past the depth returns a defined error and
//       nothing is lost, and the queue drains correctly afterwards.  The
//       silent drop the guard exists for is shown separately, as a fault
//       injection: START written RAW against a full FIFO raises no error
//       bit, takes no slot, and the command never runs.
//
// A batch of eight does not fit a four-deep FIFO, so it goes in two waves.
// Five outstanding (one running, four queued) is full, and that is what A4
// checks; the rest are submitted after the first drain.  Nothing is timed in
// wall-clock terms: the model advances only when the test or the driver asks,
// which is what makes the cycle-exact look at the bubble possible at all.
//
// Also here: the timeout path (a drain with no budget while a command runs,
// and at the bubble) and a carrier that refuses register writes, which must
// surface as GRX_E_PROTO and not as a full queue.
// -----------------------------------------------------------------------------

#include <stdio.h>
#include <string.h>

#include "grx_npu.h"
#include "grx_dpi.h"
#include "grx_bulk.h"        // GRX_DESC_*, GRX_BULK_*
#include "npu_dpi_shim.h"    // NPU_CSR_*, NPU_PTA_ID_MAGIC, the model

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

// ---- DDR helpers -----------------------------------------------------------
//
// All-ones operands everywhere, so a command of reduction length k has k in
// every element of C and a wrong queue entry shows up as the wrong number.

#define A_BASE     0x8000u
#define B_BASE     0x8400u
#define C_SLOW     0x8800u   // command 1: 8 x 12 results, 384 B
#define C_W1_2     0x8C00u   // commands 2..5
#define C_W1_3     0x8D00u
#define C_W1_4     0x8E00u
#define C_W1_5     0x8F00u
#define C_RAW      0x9000u   // the raw START that must be dropped
#define C_W2_1     0x9300u   // command 6, and 7..8 in the second wave
#define C_W2_2     0x9400u
#define C_W2_3     0x9500u
#define C_REFUSED  0xA000u   // the submission the guard must refuse
#define C_TIMEOUT  0xB000u

#define POISON 0xA5A5A5A5u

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

static uint32_t csr(grx_npu *n, uint32_t off)
{
    uint32_t v = 0;

    (void)grx_npu_read_csr(n, off, &v);
    return v;
}

// The descriptor the firmware writes at boot (the page A1 reads).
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

static grx_status submit(grx_npu *n, uint32_t m, uint32_t nn, uint32_t k,
                         uint32_t c_base)
{
    grx_npu_gemm g;

    memset(&g, 0, sizeof g);
    g.m = m;
    g.n = nn;
    g.k = k;
    g.a_base = A_BASE;
    g.b_base = B_BASE;
    g.c_base = c_base;
    g.prec = 0u;   // NPU_PREC_INT8 in sw/c930_npu_driver.h and in the shim
    return grx_npu_submit(n, &g);
}

// ---- A carrier that refuses register writes --------------------------------
// Reads and bulk still reach the model, so enumeration succeeds; the write
// that would submit is answered with a protocol error.

typedef struct {
    grx_transport base;
} proto_bus;

static grx_status proto_open(grx_transport *t, const char *path)
{
    (void)t;
    (void)path;
    return GRX_OK;
}

static void proto_close(grx_transport *t)
{
    (void)t;
}

static grx_status proto_read32(grx_transport *t, uint32_t addr, uint32_t *out)
{
    (void)t;
    if (!out)
        return GRX_E_ARG;
    *out = npu_dpi_csr_read(addr);
    return GRX_OK;
}

static grx_status proto_write32(grx_transport *t, uint32_t addr, uint32_t val)
{
    (void)t;
    (void)addr;
    (void)val;
    return GRX_E_PROTO;
}

static grx_status proto_upload(grx_transport *t, uint32_t addr,
                               const void *buf, uint32_t len)
{
    const uint8_t *p = (const uint8_t *)buf;
    uint32_t i;

    (void)t;
    for (i = 0; i < len; i++)
        npu_dpi_mem_write(addr + i, (uint32_t)p[i], 1u << ((addr + i) & 3u));
    return GRX_OK;
}

static grx_status proto_download(grx_transport *t, uint32_t addr,
                                 void *buf, uint32_t len)
{
    uint8_t *p = (uint8_t *)buf;
    uint32_t i;

    (void)t;
    for (i = 0; i < len; i++)
        p[i] = (uint8_t)npu_dpi_mem_read(addr + i);
    return GRX_OK;
}

// ---- A3 / A4 ---------------------------------------------------------------

static void test_batch_and_full(grx_npu *n)
{
    grx_status st;
    uint32_t guard, status;

    printf("\n=== A3/A4: a full queue and a batch ===\n");

    fill(A_BASE, 8u * 16u, 0x01010101u);
    fill(B_BASE, 16u * 12u, 0x01010101u);
    fill(C_SLOW, 8u * 12u * 4u, POISON);
    fill(C_W1_2, 64u, POISON);
    fill(C_W1_3, 64u, POISON);
    fill(C_W1_4, 64u, POISON);
    fill(C_W1_5, 64u, POISON);
    fill(C_W2_1, 64u, POISON);
    fill(C_W2_2, 64u, POISON);
    fill(C_W2_3, 64u, POISON);
    fill(C_RAW, 64u, POISON);
    fill(C_REFUSED, 64u, POISON);
    fill(C_TIMEOUT, 64u, POISON);

    check("the queue starts empty",
          (queue_stat(n) & 0x1Fu) == 0u);
    check("QUEUE_MAX reads the descriptor's depth",
          csr(n, 0x3Cu) == 4u && grx_npu_descriptor(n)->queue_depth == 4u);

    // Command 1 is deliberately slow (8 x 12 x 16 = 240 model cycles), so
    // the batch is still in flight while the FIFO fills.  It dispatches
    // immediately, so the FIFO is empty again right after it.
    check_status("the slow command is accepted",
                 submit(n, 8u, 12u, 16u, C_SLOW), GRX_OK);
    check("it dispatched, leaving the FIFO empty",
          (queue_stat(n) & 0x0Fu) == 0u &&
          (grx_npu_status_bits(n) & 0x01u) != 0u);

    check_status("second command accepted", submit(n, 2u, 2u, 2u, C_W1_2), GRX_OK);
    check_status("third command accepted",  submit(n, 2u, 2u, 2u, C_W1_3), GRX_OK);
    check_status("fourth command accepted", submit(n, 2u, 2u, 2u, C_W1_4), GRX_OK);
    check_status("fifth command accepted",  submit(n, 2u, 2u, 2u, C_W1_5), GRX_OK);

    check("five outstanding fills the four-deep FIFO",
          (queue_stat(n) & 0x0Fu) == 4u && (queue_stat(n) & 0x10u) != 0u);

    // A4: the guard refuses, before it writes anything.
    st = submit(n, 2u, 2u, 2u, C_REFUSED);
    check_status("a submission past QUEUE_MAX is refused", st, GRX_E_FULL);
    check("the refusal queued nothing, raised no error and left full set",
          (queue_stat(n) & 0x0Fu) == 4u &&
          (queue_stat(n) & 0x10u) != 0u &&
          grx_npu_error(n) == 0);
    check("and it wrote no register at all (C_BASE is still the fifth's)",
          csr(n, 0x1Cu) == C_W1_5);

    // A3: step one cycle at a time to the first completion.  This lands in
    // the dispatch bubble -- DONE latched, BUSY clear, four commands queued.
    guard = 0;
    do {
        npu_dpi_run(1);
        status = npu_dpi_csr_read(NPU_CSR_STATUS);
    } while (!(status & NPU_STATUS_DONE) && ++guard < 4000u);

    check("the slow command completed", (status & NPU_STATUS_DONE) != 0u);
    check("the model is in the dispatch bubble: BUSY clear with DONE latched",
          (status & NPU_STATUS_DONE) != 0u &&
          (status & NPU_STATUS_BUSY) == 0u);
    check("four commands are still queued there, so DONE+BUSY alone would lie",
          (queue_stat(n) & 0x0Fu) == 4u);
    check_status("so a drain with no budget refuses to call it done",
                 grx_npu_drain(n, 0u), GRX_E_TIMEOUT);

    // That drain advanced the model one cycle, which dispatched command 2.
    check("the second command is now the one running",
          (grx_npu_status_bits(n) & 0x01u) != 0u &&
          (queue_stat(n) & 0x0Fu) == 3u);

    // The silent drop.  Refill the freed slot, then point the live
    // registers at a command that must never run and write START RAW.
    check_status("sixth command accepted (refills the FIFO)",
                 submit(n, 2u, 2u, 2u, C_W2_1), GRX_OK);
    check("the FIFO is full again",
          (queue_stat(n) & 0x0Fu) == 4u && (queue_stat(n) & 0x10u) != 0u);

    printf("\n=== the silent drop the guard exists for (G2) ===\n");
    (void)grx_npu_write_csr(n, 0x08u, 2u);
    (void)grx_npu_write_csr(n, 0x0Cu, 2u);
    (void)grx_npu_write_csr(n, 0x10u, 2u);
    (void)grx_npu_write_csr(n, 0x14u, A_BASE);
    (void)grx_npu_write_csr(n, 0x18u, B_BASE);
    (void)grx_npu_write_csr(n, 0x1Cu, C_RAW);
    (void)grx_npu_write_csr(n, 0x20u, 0u);

    check_status("the raw START is accepted at the register level",
                 grx_npu_write_csr(n, 0x00u, 0x1u), GRX_OK);
    check("it raised no error", grx_npu_error(n) == 0);
    check("it took no queue slot", (queue_stat(n) & 0x0Fu) == 4u);
    check("and it cleared DONE, as the RTL's CTRL write does",
          (grx_npu_status_bits(n) & 0x02u) == 0u);

    // The batch drains: commands 2 to 6.
    printf("\n=== the batch drains ===\n");
    check_status("the batch completes", grx_npu_drain(n, 20000u), GRX_OK);
    check("the queue is empty and the engine idle",
          (queue_stat(n) & 0x1Fu) == 0u &&
          (grx_npu_status_bits(n) & 0x01u) == 0u);
    check("the slow command's C is 16 everywhere (k = 16)",
          region_is(C_SLOW, 8u * 12u, 16u));
    check("the five small commands' C is 2 everywhere (k = 2)",
          region_is(C_W1_2, 4u, 2u) && region_is(C_W1_3, 4u, 2u) &&
          region_is(C_W1_4, 4u, 2u) && region_is(C_W1_5, 4u, 2u) &&
          region_is(C_W2_1, 4u, 2u));
    check("the dropped raw START never ran: its C is untouched",
          region_is(C_RAW, 4u, POISON));
    check("the refused submission never ran: its C is untouched",
          region_is(C_REFUSED, 4u, POISON));

    // A3's eight, in a second wave: the FIFO holds four.
    printf("\n=== the rest of the eight ===\n");
    check_status("seventh command accepted", submit(n, 2u, 2u, 2u, C_W2_2), GRX_OK);
    check_status("eighth command accepted",  submit(n, 2u, 2u, 2u, C_W2_3), GRX_OK);
    check_status("the second wave completes", grx_npu_drain(n, 20000u), GRX_OK);
    check("both results are 2",
          region_is(C_W2_2, 4u, 2u) && region_is(C_W2_3, 4u, 2u));

    // The timeout path, on a command outside the batch.
    printf("\n=== the timeout path ===\n");
    check_status("a command is accepted", submit(n, 4u, 4u, 4u, C_TIMEOUT), GRX_OK);
    check_status("a drain with no budget times out while it runs",
                 grx_npu_drain(n, 0u), GRX_E_TIMEOUT);
    check_status("the same drain with a budget completes",
                 grx_npu_drain(n, 20000u), GRX_OK);
    check("and its C is 4 everywhere (k = 4)", region_is(C_TIMEOUT, 16u, 4u));
    check("the queue ends empty",
          (queue_stat(n) & 0x1Fu) == 0u && grx_npu_queue_occupancy(n) == 0);
}

static void test_wrong_protocol(void)
{
    proto_bus pb;
    grx_npu *p = NULL;
    grx_status st;

    printf("\n=== a carrier with the wrong protocol ===\n");

    memset(&pb, 0, sizeof pb);
    pb.base.name = "proto-error";
    pb.base.open = proto_open;
    pb.base.close = proto_close;
    pb.base.read32 = proto_read32;
    pb.base.write32 = proto_write32;
    pb.base.upload = proto_upload;
    pb.base.download = proto_download;

    npu_dpi_init();
    st = grx_npu_open(&p, &pb.base, NULL);
    check_status("the carrier opens", st, GRX_OK);
    if (!p)
        return;

    write_descriptor();   // the model's DDR, read back through download()

    check_status("enumeration succeeds over it",
                 grx_npu_enumerate(p, 2000u), GRX_OK);
    st = submit(p, 2u, 2u, 2u, C_REFUSED);
    check_status("a register write refused by the carrier is a protocol error",
                 st, GRX_E_PROTO);
    check("and it is not reported as a full queue", st != GRX_E_FULL);

    grx_npu_close(p);
}

int main(void)
{
    grx_transport *t = grx_dpi_transport();
    grx_npu *n = NULL;
    grx_status st;

    printf("=== A3/A4: submit, the queue-full guard and the drain rule ===\n");

    // open() is a board reset and the model's DDR comes back zeroed, so the
    // firmware's descriptor page has to follow it.
    st = grx_npu_open(&n, t, NULL);
    check_status("open the DPI model", st, GRX_OK);
    if (!n) {
        printf("\n=== RESULT: %d passed, %d failed ===\n", pass, fail);
        return 1;
    }

    write_descriptor();
    check_status("enumerate", grx_npu_enumerate(n, 2000u), GRX_OK);

    if (grx_npu_descriptor(n))
        test_batch_and_full(n);

    grx_npu_close(n);

    test_wrong_protocol();

    printf("\n=== RESULT: %d passed, %d failed ===\n", pass, fail);
    return fail ? 1 : 0;
}
