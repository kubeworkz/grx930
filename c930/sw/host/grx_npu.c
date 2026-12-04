// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Gridworkz
// -----------------------------------------------------------------------------
// grx_npu.c -- the CSR layer, the queue-full guard and the completion rule.
//
// The two rules this file exists to keep are the ones the register-level
// driver (sw/c930_npu_driver.h) states and the RTL enforces:
//
//   1. START is a one-cycle pulse whose FIFO push needs space in the same
//      cycle.  Against a full FIFO it is SILENTLY DROPPED, never deferred,
//      so submit() pre-checks QUEUE_STAT.full and the occupancy.  There is
//      no error bit to find afterwards: the command is simply gone.
//
//   2. For a batch, completion is occupancy == 0 && !BUSY.  DONE is a
//      latch cleared only by the next START and says a GEMM completed, not
//      which one, and BUSY drops in the dispatch bubble between queued
//      commands, so neither half is sufficient alone.
//
// A borrowed buffer (an A/B/C range that overlaps another, is unaligned, or
// leaves the window) is refused here, before any DMA.
// -----------------------------------------------------------------------------

#define _POSIX_C_SOURCE 200809L

#include "grx_npu.h"

#include "c930_npu_driver.h"   // -I c930/sw
#include "grx_bulk.h"          // -I c930/sw/firmware

#include <stdlib.h>
#include <string.h>
#include <time.h>

struct grx_npu {
    grx_transport *t;
    grx_npu_desc  desc;
    grx_npu_caps  caps;
    int           desc_valid;
    int           caps_valid;
    uint32_t      queue_depth;
};

uint32_t grx_npu_now_ms(void)
{
    struct timespec ts;

    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0)
        return 0;
    return (uint32_t)((uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u);
}

static int expired(uint32_t deadline)
{
    return (int32_t)(grx_npu_now_ms() - deadline) >= 0;
}

// ---- Lifecycle -------------------------------------------------------------

grx_status grx_npu_open(grx_npu **out, grx_transport *t, const char *path)
{
    grx_npu *n;
    grx_status st;

    if (!out || !t)
        return GRX_E_ARG;

    n = (grx_npu *)calloc(1, sizeof *n);
    if (!n)
        return GRX_E_NOMEM;

    n->t = t;
    n->queue_depth = NPU_QUEUE_DEPTH;

    st = t->open ? t->open(t, path) : GRX_OK;
    if (st != GRX_OK) {
        free(n);
        return st;
    }

    *out = n;
    return GRX_OK;
}

void grx_npu_close(grx_npu *n)
{
    if (!n)
        return;
    if (n->t->close)
        n->t->close(n->t);
    free(n);
}

grx_transport *grx_npu_transport(grx_npu *n)
{
    return n ? n->t : NULL;
}

const grx_npu_desc *grx_npu_descriptor(const grx_npu *n)
{
    return (n && n->desc_valid) ? &n->desc : NULL;
}

const grx_npu_caps *grx_npu_get_caps(const grx_npu *n)
{
    return (n && n->caps_valid) ? &n->caps : NULL;
}

// ---- CSR layer -------------------------------------------------------------

grx_status grx_npu_read_csr(grx_npu *n, uint32_t off, uint32_t *out)
{
    if (!n || !out || (off & 3u) || off > 0x1FCu)
        return GRX_E_ARG;
    return n->t->read32(n->t, NPU0_BASE + off, out);
}

grx_status grx_npu_write_csr(grx_npu *n, uint32_t off, uint32_t val)
{
    if (!n || (off & 3u) || off > 0x1FCu)
        return GRX_E_ARG;
    return n->t->write32(n->t, NPU0_BASE + off, val);
}

int grx_npu_queue_occupancy(grx_npu *n)
{
    uint32_t qs;

    if (!n)
        return -1;
    if (grx_npu_read_csr(n, 0x38u, &qs) != GRX_OK)
        return -1;
    return (int)(qs & NPU_QUEUE_OCC_MASK);
}

int grx_npu_queue_room(grx_npu *n)
{
    int occ = grx_npu_queue_occupancy(n);
    int room;

    if (occ < 0)
        return -1;
    room = (int)n->queue_depth - occ;
    return room < 0 ? 0 : room;
}

uint32_t grx_npu_status_bits(grx_npu *n)
{
    uint32_t st = 0;

    if (!n || grx_npu_read_csr(n, 0x04u, &st) != GRX_OK)
        return 0;
    return st;
}

int grx_npu_error(grx_npu *n)
{
    return (grx_npu_status_bits(n) & NPU_STATUS_ERROR) ? 1 : 0;
}

// ---- A1: enumerate ---------------------------------------------------------

grx_status grx_npu_enumerate(grx_npu *n, uint32_t budget_ms)
{
    uint32_t deadline;
    uint32_t id = 0, c0 = 0, c1 = 0, c2 = 0;
    uint32_t words[GRX_DESC_WORDS];
    grx_status st;

    if (!n)
        return GRX_E_ARG;

    n->caps_valid = 0;
    n->desc_valid = 0;
    deadline = grx_npu_now_ms() + budget_ms;

    // The PTA block is only reachable through a register window.  A UART
    // carrier has none, and that is a property of the carrier, not a
    // failure: the descriptor below is still worth reading.
    st = n->t->read32(n->t, PTA_REG_ID, &id);
    if (st == GRX_E_UNSUPPORTED) {
        n->caps_valid = 0;
    } else if (st != GRX_OK) {
        return st;
    } else {
        if ((st = n->t->read32(n->t, PTA_REG_CAPS0, &c0)) != GRX_OK ||
            (st = n->t->read32(n->t, PTA_REG_CAPS1, &c1)) != GRX_OK ||
            (st = n->t->read32(n->t, PTA_REG_CAPS2, &c2)) != GRX_OK)
            return st;

        st = grx_caps_decode(id, c0, c1, c2, &n->caps);
        if (st != GRX_OK)
            return st;
        n->caps_valid = 1;
    }

    if (expired(deadline))
        return GRX_E_TIMEOUT;

    // The descriptor is in DDR, so it is read with the bulk path either way.
    st = grx_npu_download(n, GRX_DESC_ADDR, words, (uint32_t)sizeof words);
    if (st != GRX_OK)
        return st;

    st = grx_desc_decode(words, &n->desc);
    if (st != GRX_OK)
        return st;

    n->desc_valid = 1;
    n->queue_depth = n->desc.queue_depth;

    return GRX_OK;
}

// ---- Buffer sizes ----------------------------------------------------------

static uint32_t prec_bits(uint32_t prec)
{
    switch (prec) {
        case NPU_PREC_INT4:  return 4;
        case NPU_PREC_INT8:  return 8;
        case NPU_PREC_INT16: return 16;
        case NPU_PREC_FP16:  return 16;
        case NPU_PREC_BF16:  return 16;
        default:             return 0;
    }
}

static uint32_t bytes_for(uint32_t elems, uint32_t bits)
{
    return (uint32_t)(((uint64_t)elems * bits + 7u) / 8u);
}

// ---- Submission -----------------------------------------------------------

static int inside(uint32_t start, uint32_t len, uint32_t lo, uint32_t hi)
{
    if (len == 0u || start < lo || start >= hi)
        return 0;
    return len <= hi - start;
}

static int overlaps(uint32_t a, uint32_t alen, uint32_t b, uint32_t blen)
{
    uint64_t a_end = (uint64_t)a + alen;
    uint64_t b_end = (uint64_t)b + blen;

    return (uint64_t)a < b_end && (uint64_t)b < a_end;
}

grx_status grx_npu_submit(grx_npu *n, const grx_npu_gemm *g)
{
    uint32_t bits, max_m, max_n, max_k, lo, hi;
    uint32_t a_bytes, b_bytes, c_bytes;
    uint32_t qs;
    grx_status st;

    if (!n || !g)
        return GRX_E_ARG;

    max_m = n->desc_valid ? n->desc.max_m : (uint32_t)NPU_MAX_M;
    max_n = n->desc_valid ? n->desc.max_n : (uint32_t)NPU_MAX_N;
    max_k = n->desc_valid ? n->desc.max_k : (uint32_t)NPU_MAX_K;
    lo    = n->desc_valid ? n->desc.bulk_start : GRX_BULK_START;
    hi    = n->desc_valid ? n->desc.bulk_end   : GRX_BULK_END;

    if (g->m == 0u || g->m > max_m ||
        g->n == 0u || g->n > max_n ||
        g->k == 0u || g->k > max_k)
        return GRX_E_ARG;

    bits = prec_bits(g->prec);
    if (bits == 0u)
        return GRX_E_ARG;

    a_bytes = bytes_for(g->m * g->k, bits);
    b_bytes = bytes_for(g->k * g->n, bits);
    c_bytes = g->m * g->n * 4u;

    // A5: alignment and window, before any DMA is asked for.
    if ((g->a_base & 3u) || (g->b_base & 3u) || (g->c_base & 3u))
        return GRX_E_RANGE;
    if (!inside(g->a_base, a_bytes, lo, hi) ||
        !inside(g->b_base, b_bytes, lo, hi) ||
        !inside(g->c_base, c_bytes, lo, hi))
        return GRX_E_RANGE;
    if (overlaps(g->a_base, a_bytes, g->b_base, b_bytes) ||
        overlaps(g->a_base, a_bytes, g->c_base, c_bytes) ||
        overlaps(g->b_base, b_bytes, g->c_base, c_bytes))
        return GRX_E_RANGE;

    // A command carrier runs the firmware's 'G' on its fixed A/B/C buffers
    // and cannot be told other bases.  It also completes before it answers,
    // so there is no host-side FIFO to guard and no START to write.
    if (n->t->gemm) {
        uint8_t *c;

        if (g->a_base != GRX_GEMM_A_ADDR || g->b_base != GRX_GEMM_B_ADDR ||
            g->c_base != GRX_GEMM_C_ADDR)
            return GRX_E_RANGE;

        c = (uint8_t *)malloc(c_bytes);
        if (!c)
            return GRX_E_NOMEM;

        st = n->t->gemm(n->t, g->prec, g->m, g->n, g->k, c);
        if (st == GRX_OK)
            st = grx_npu_upload(n, g->c_base, c, c_bytes);
        free(c);
        return st;
    }

    // The guard: START against a full FIFO is lost with no error bit.
    if ((st = grx_npu_read_csr(n, 0x38u, &qs)) != GRX_OK)
        return st;
    if (qs & NPU_QUEUE_FULL)
        return GRX_E_FULL;
    if ((qs & NPU_QUEUE_OCC_MASK) >= n->queue_depth)
        return GRX_E_FULL;

    if ((st = grx_npu_write_csr(n, 0x08u, g->m)) != GRX_OK ||
        (st = grx_npu_write_csr(n, 0x0Cu, g->n)) != GRX_OK ||
        (st = grx_npu_write_csr(n, 0x10u, g->k)) != GRX_OK ||
        (st = grx_npu_write_csr(n, 0x14u, g->a_base)) != GRX_OK ||
        (st = grx_npu_write_csr(n, 0x18u, g->b_base)) != GRX_OK ||
        (st = grx_npu_write_csr(n, 0x1Cu, g->c_base)) != GRX_OK ||
        (st = grx_npu_write_csr(n, 0x20u, g->prec)) != GRX_OK)
        return st;

    // Last: START snapshots the registers into the FIFO and clears DONE.
    return grx_npu_write_csr(n, 0x00u, NPU_CTRL_START);
}

// ---- Completion -----------------------------------------------------------

grx_status grx_npu_drain(grx_npu *n, uint32_t timeout_ms)
{
    uint32_t deadline;

    if (!n)
        return GRX_E_ARG;

    // A command carrier has its own completion: 'G' and 'Q' return only when
    // the device has finished, so there is no register window to poll.
    if (n->t->drain)
        return n->t->drain(n->t, timeout_ms);

    deadline = grx_npu_now_ms() + timeout_ms;

    for (;;) {
        uint32_t qs = 0, st = 0;
        int occ, busy, error;
        grx_status s;

        if ((s = grx_npu_read_csr(n, 0x38u, &qs)) != GRX_OK)
            return s;
        if ((s = grx_npu_read_csr(n, 0x04u, &st)) != GRX_OK)
            return s;

        occ   = (int)(qs & NPU_QUEUE_OCC_MASK);
        busy  = (st & NPU_STATUS_BUSY) ? 1 : 0;
        error = (st & NPU_STATUS_ERROR) ? 1 : 0;

        if (occ == 0 && !busy)
            return error ? GRX_E_DEVICE : GRX_OK;

        // A model only moves when it is advanced; a real device moves by
        // itself, and its transport has no advance hook.
        if (n->t->advance)
            (void)n->t->advance(n->t, 1u);

        if (expired(deadline))
            return GRX_E_TIMEOUT;
    }
}

// ---- Bulk DDR -------------------------------------------------------------
//
// grx_bulk_writable() answers for one command's chunk, so it cannot check a
// whole image: a 16 KB upload is 64 legal chunks that no single 'U' may
// carry.  The span is checked here, once, and then split.

static int span_readable(uint32_t addr, uint32_t len)
{
    if (len == 0u || addr < GRX_BULK_START || addr >= GRX_BULK_END)
        return 0;
    return len <= GRX_BULK_END - addr;
}

static int span_writable(uint32_t addr, uint32_t len)
{
    if (!span_readable(addr, len))
        return 0;
    if (addr < GRX_BULK_RO_HI && (uint64_t)addr + len > GRX_BULK_RO_LO)
        return 0;
    return 1;
}

grx_status grx_npu_upload(grx_npu *n, uint32_t addr,
                          const void *buf, uint32_t len)
{
    const uint8_t *p = (const uint8_t *)buf;
    uint32_t done = 0;

    if (!n || (!buf && len))
        return GRX_E_ARG;
    if (len == 0u)
        return GRX_E_CHUNK;
    if (!span_writable(addr, len))
        return GRX_E_RANGE;

    while (done < len) {
        uint32_t take = len - done;
        grx_status st;

        if (take > GRX_BULK_CHUNK)
            take = GRX_BULK_CHUNK;

        st = n->t->upload(n->t, addr + done, p + done, take);
        if (st != GRX_OK)
            return st;
        done += take;
    }
    return GRX_OK;
}

grx_status grx_npu_download(grx_npu *n, uint32_t addr, void *buf, uint32_t len)
{
    uint8_t *p = (uint8_t *)buf;
    uint32_t done = 0;

    if (!n || (!buf && len))
        return GRX_E_ARG;
    if (len == 0u)
        return GRX_E_CHUNK;
    if (!span_readable(addr, len))
        return GRX_E_RANGE;

    while (done < len) {
        uint32_t take = len - done;
        grx_status st;

        if (take > GRX_BULK_CHUNK)
            take = GRX_BULK_CHUNK;

        st = n->t->download(n->t, addr + done, p + done, take);
        if (st != GRX_OK)
            return st;
        done += take;
    }
    return GRX_OK;
}
