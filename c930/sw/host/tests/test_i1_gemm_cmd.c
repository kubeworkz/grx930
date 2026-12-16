// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Gridworkz
// -----------------------------------------------------------------------------
// test_i1_gemm_cmd.c -- G4's command path over the UART carrier.
//
//   I2  one completion  one 'G' via submit; seq +1, DONE not ERROR, counters
//                       non-zero, and C is A x B
//   I3  batch           a raw 'Q' count=8; seq +8, QUEUE_STAT == 0, C is A x B
//                       (a start zeroes kt_reg and acc[], so each GEMM writes
//                       over the last), and a 'Q' with M=9, K=17 or count=0
//                       is refused before the FIFO: a bare 'E' with seq,
//                       STATUS and C unchanged
//   I4  refusal         a 'G' with M=0 (raw: "ERR_DIM" + 'E'); seq and
//                       STATUS untouched, next 'G' completes
//   I5  failure         a raw 'G' the engine cannot run: a bare 'E', seq
//                       unchanged, STATUS.ERROR published, C untouched
//
// The peer is tests/uart_fw_sim.c, which answers 'G' and 'Q' as
// sw/firmware/uart_gemm_test.c does -- it programs the fixed A/B/C buffers,
// computes C = A x B, streams C then ACKs, and appends the completion page
// before the ACK.  The driver is the real grx_uart.c on the slave side of a
// pty, so the commands and C cross a tty line discipline.
//
// I3 writes the 'Q' frame itself, as U2-U4 write theirs: no driver path
// batches identical GEMMs, so the seam has no batch hook and 'Q' has no
// caller in the driver.
//
// I4 is only unambiguous with M*N == 0: the firmware's refusal is the bare
// text "ERR_DIM" + 'E', which a host with M*N > 0 cannot tell from the C
// bytes.  That cannot happen with a truthful descriptor, whose limits are the
// firmware's own, and the driver refuses such a frame before the wire.
// -----------------------------------------------------------------------------

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "c930_npu_driver.h"
#include "grx_bulk.h"
#include "grx_npu.h"
#include "grx_uart.h"
#include "uart_fw_sim.h"

// 'Q' runs on the F0 feed buffers, not on 'G's (sw/firmware/uart_gemm_test.c).
#define F0_A_ADDR 0x8000u
#define F0_B_ADDR 0xC000u
#define F0_C_ADDR 0xC800u

#define STATUS_DONE  0x2u
#define STATUS_ERROR 0x4u

static int checks;
static int failures;

static void check(const char *what, int ok)
{
    checks++;
    if (!ok)
        failures++;
    printf("  [%s] %s\n", ok ? "PASS" : "FAIL", what);
}

static void check_status(const char *what, grx_status got, grx_status want)
{
    int ok = (got == want);

    if (!ok)
        printf("       got %s, wanted %s\n",
               grx_status_name(got), grx_status_name(want));
    check(what, ok);
}

typedef struct {
    char path[128];
    grx_transport *t;
    grx_npu *n;
    int raw;   // the test's own descriptor, for frames it writes by hand
    uart_fw fw;
} model;

static int model_start(model *m, uart_fw_mode mode)
{
    memset(m, 0, sizeof *m);
    m->raw = -1;

    if (uart_fw_spawn(&m->fw, m->path, sizeof m->path, mode) != 0) {
        check("the pty firmware simulator starts", 0);
        return 0;
    }
    if (grx_uart_create(115200u, &m->t) != GRX_OK) {
        check("the UART carrier is created", 0);
        (void)uart_fw_stop(&m->fw, NULL);
        return 0;
    }
    grx_uart_set_timeout(m->t, 1500u);

    if (grx_npu_open(&m->n, m->t, m->path) != GRX_OK) {
        check("the driver opens the pty", 0);
        grx_uart_destroy(m->t);
        (void)uart_fw_stop(&m->fw, NULL);
        return 0;
    }

    m->raw = open(m->path, O_RDWR | O_NOCTTY | O_NONBLOCK);
    if (m->raw < 0) {
        check("the test's own descriptor opens", 0);
        grx_npu_close(m->n);
        grx_uart_destroy(m->t);
        (void)uart_fw_stop(&m->fw, NULL);
        return 0;
    }
    return 1;
}

static void model_stop(model *m)
{
    if (m->raw >= 0)
        (void)close(m->raw);
    grx_npu_close(m->n);
    grx_uart_destroy(m->t);
    (void)uart_fw_stop(&m->fw, NULL);
}

// Raw frame I/O on the test's own descriptor, for 'Q'.
static int raw_write(int fd, const void *buf, size_t len)
{
    const uint8_t *p = (const uint8_t *)buf;
    size_t put = 0;

    while (put < len) {
        ssize_t n = write(fd, p + put, len - put);

        if (n > 0) {
            put += (size_t)n;
            continue;
        }
        if (n < 0 && errno == EINTR)
            continue;
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            struct pollfd pfd;
            int r;

            pfd.fd = fd;
            pfd.events = POLLOUT;
            pfd.revents = 0;
            r = poll(&pfd, 1, 1500);
            if (r < 0 && errno == EINTR)
                continue;
            if (r <= 0)
                return 0;
            continue;
        }
        return 0;
    }
    return 1;
}

static int raw_read(int fd, void *buf, size_t len)
{
    uint8_t *p = (uint8_t *)buf;
    size_t got = 0;

    while (got < len) {
        struct pollfd pfd;
        int r;
        ssize_t n;

        pfd.fd = fd;
        pfd.events = POLLIN;
        pfd.revents = 0;
        r = poll(&pfd, 1, 1500);
        if (r < 0 && errno == EINTR)
            continue;
        if (r <= 0)
            return 0;

        n = read(fd, p + got, len - got);
        if (n > 0) {
            got += (size_t)n;
            continue;
        }
        if (n < 0 && (errno == EINTR || errno == EAGAIN))
            continue;
        return 0;
    }
    return 1;
}

// A = 2x3, B = 3x2, so C = 2x2 and the MAC count is 12.
static const uint8_t a[6] = { 1, 2, 3, 4, 5, 6 };
static const uint8_t b[6] = { 7, 8, 9, 10, 11, 12 };

static void reference(int32_t c[4])
{
    uint32_t r, col, i;

    for (r = 0; r < 2u; r++) {
        for (col = 0; col < 2u; col++) {
            c[r * 2u + col] = 0;
            for (i = 0; i < 3u; i++)
                c[r * 2u + col] += a[r * 3u + i] * b[i * 2u + col];
        }
    }
}

static int page_read(grx_npu *n, uint32_t page[GRX_COMP_WORDS])
{
    return grx_npu_download(n, GRX_COMP_ADDR, page,
                            (uint32_t)sizeof(uint32_t) * GRX_COMP_WORDS) == GRX_OK;
}

// A 'Q' the carrier must refuse: a bare 'E' before any dispatch, so the page's
// seq and STATUS and the batch's C are all as they were.
static void refuse_q(model *m, uint8_t mm, uint8_t nn, uint16_t k,
                     uint8_t count, const char *what, const int32_t *want)
{
    uint32_t page[GRX_COMP_WORDS], seq0, status0;
    int32_t got[4];
    uint8_t cmd[7], reply;
    char label[128];

    check("I3: the page reads before a refusal", page_read(m->n, page));
    seq0    = page[GRX_COMP_W_SEQ];
    status0 = page[GRX_COMP_W_STATUS];

    cmd[0] = 'Q';
    cmd[1] = (uint8_t)NPU_PREC_INT8;
    cmd[2] = mm;
    cmd[3] = nn;
    cmd[4] = (uint8_t)(k & 0xFFu);
    cmd[5] = (uint8_t)(k >> 8);
    cmd[6] = count;

    snprintf(label, sizeof label, "I3: %s is refused with a bare 'E'", what);
    check(label, raw_write(m->raw, cmd, sizeof cmd) &&
                 raw_read(m->raw, &reply, 1) && reply == 'E');

    check("I3: the page reads after the refusal", page_read(m->n, page));
    snprintf(label, sizeof label, "I3: %s leaves seq unchanged", what);
    check(label, page[GRX_COMP_W_SEQ] == seq0);
    snprintf(label, sizeof label, "I3: %s leaves QUEUE_STAT zero", what);
    check(label, page[GRX_COMP_W_QUEUE] == 0u);
    snprintf(label, sizeof label, "I3: %s does not latch STATUS.ERROR", what);
    check(label, page[GRX_COMP_W_STATUS] == status0);

    memset(got, 0, sizeof got);
    check_status("I3: C reads after a refusal",
                 grx_npu_download(m->n, F0_C_ADDR, got, sizeof got), GRX_OK);
    snprintf(label, sizeof label, "I3: %s leaves C untouched", what);
    check(label, memcmp(want, got, sizeof got) == 0);
}

// ---- I2, I3 and I4 on one firmware ----------------------------------------

int main(void)
{
    model m;
    int32_t want[4], got[4];
    uint32_t page[GRX_COMP_WORDS];
    uint32_t seq0, status0;
    grx_npu_gemm g;

    printf("I2-I4: the 'G'/'Q' command path over the UART carrier\n");

    reference(want);

    if (!model_start(&m, UART_FW_NORMAL))
        return 1;

    check_status("I2: enumerate over UART",
                 grx_npu_enumerate(m.n, 2000u), GRX_OK);

    check_status("I2: A is preloaded",
                 grx_npu_upload(m.n, GRX_GEMM_A_ADDR, a, sizeof a), GRX_OK);
    check_status("I2: B is preloaded",
                 grx_npu_upload(m.n, GRX_GEMM_B_ADDR, b, sizeof b), GRX_OK);

    check("I2: the completion page reads", page_read(m.n, page));
    seq0 = page[GRX_COMP_W_SEQ];

    memset(&g, 0, sizeof g);
    g.m = 2u;
    g.n = 2u;
    g.k = 3u;
    g.a_base = GRX_GEMM_A_ADDR;
    g.b_base = GRX_GEMM_B_ADDR;
    g.c_base = GRX_GEMM_C_ADDR;
    g.prec = NPU_PREC_INT8;

    check_status("I2: one 'G' completes through submit",
                 grx_npu_submit(m.n, &g), GRX_OK);

    check("I2: the page reads after it", page_read(m.n, page));
    check("I2: seq advanced by one", page[GRX_COMP_W_SEQ] == seq0 + 1u);
    check("I2: STATUS has DONE and not ERROR",
          (page[GRX_COMP_W_STATUS] & STATUS_DONE) != 0u &&
          (page[GRX_COMP_W_STATUS] & STATUS_ERROR) == 0u);
    check("I2: the counters counted the MACs",
          page[GRX_COMP_W_OPS] == 12u && page[GRX_COMP_W_IRQ] == 1u);

    memset(got, 0, sizeof got);
    check_status("I2: C reads back",
                 grx_npu_download(m.n, GRX_GEMM_C_ADDR, got, sizeof got),
                 GRX_OK);
    check("I2: C is A x B", memcmp(want, got, sizeof want) == 0);

    // ---- I3: a batch ------------------------------------------------------

    check_status("I3: A is preloaded onto the F0 buffer",
                 grx_npu_upload(m.n, F0_A_ADDR, a, sizeof a), GRX_OK);
    check_status("I3: B is preloaded onto the F0 buffer",
                 grx_npu_upload(m.n, F0_B_ADDR, b, sizeof b), GRX_OK);

    seq0 = page[GRX_COMP_W_SEQ];

    // 'Q' prec M N K_lo K_hi count -> one byte: 'A', or a bare 'E' from
    // the engine.  Written by hand because the driver never batches.
    {
        uint8_t cmd[7], reply;

        cmd[0] = 'Q';
        cmd[1] = (uint8_t)NPU_PREC_INT8;
        cmd[2] = 2u;
        cmd[3] = 2u;
        cmd[4] = 3u;    // K_lo
        cmd[5] = 0u;    // K_hi
        cmd[6] = 8u;    // count

        check("I3: the 'Q' frame is written",
              raw_write(m.raw, cmd, sizeof cmd));
        check("I3: 'Q' count=8 completes as one ACK",
              raw_read(m.raw, &reply, 1) && reply == 'A');
    }

    check("I3: the page reads after the batch", page_read(m.n, page));
    check("I3: seq advanced by eight", page[GRX_COMP_W_SEQ] == seq0 + 8u);
    check("I3: QUEUE_STAT is back to zero", page[GRX_COMP_W_QUEUE] == 0u);

    memset(got, 0, sizeof got);
    check_status("I3: C reads back from the F0 buffer",
                 grx_npu_download(m.n, F0_C_ADDR, got, sizeof got), GRX_OK);
    // Each queued GEMM writes its own C (c930_npu_core.sv S_WRITE:
    // C[m][nt] <- acc[]), so count=8 identical GEMMs leave A x B, not
    // 8 * (A x B).  A start zeroes kt_reg and acc[] (S_IDLE), and S_WLOAD
    // zeroes acc[] again at kt_reg == 0, so no command restores C and the
    // core accumulates only inside one GEMM, across K tiles (S_ACCLD).
    check("I3: C is A x B, each GEMM writing over the last",
          memcmp(want, got, sizeof want) == 0);

    // ---- A refused 'Q' must not touch the batch's C ------------------------

    // The firmware refuses these before the FIFO (uart_gemm_test.c
    // handle_queue): M or K past the descriptor's limits, and count 0.  Since
    // nothing dispatches, neither seq nor STATUS moves and C is left alone.
    refuse_q(&m, 9u, 2u, 3u, 1u, "a 'Q' with M past the limit", want);
    refuse_q(&m, 2u, 2u, 17u, 1u, "a 'Q' with K past sixteen", want);
    refuse_q(&m, 2u, 2u, 3u, 0u, "a 'Q' with count zero", want);

    // ---- I4: a refused start is not a completion --------------------------

    check("I4: the page reads before the refusal", page_read(m.n, page));
    seq0    = page[GRX_COMP_W_SEQ];
    status0 = page[GRX_COMP_W_STATUS];

    check_status("I4: a 'G' with M=0 is refused as GRX_E_ARG",
                 m.t->gemm(m.t, NPU_PREC_INT8, 0u, 2u, 3u), GRX_E_ARG);

    check("I4: the page reads after the refusal", page_read(m.n, page));
    check("I4: seq is unchanged", page[GRX_COMP_W_SEQ] == seq0);
    check("I4: STATUS is untouched, as handle_gemm leaves it",
          page[GRX_COMP_W_STATUS] == status0);

    // A raw 'G' with M=0 asserts the refusal's bytes.  The driver sends
    // the same frame (it checks only the byte widths) but drains the reply
    // without comparing it, so only this frame checks "ERR_DIM" + 'E'.
    {
        uint8_t cmd[5], reply[8];
        const uint8_t text[8] = { 'E', 'R', 'R', '_', 'D', 'I', 'M', 'E' };
        int32_t got[4];

        cmd[0] = 'G';
        cmd[1] = (uint8_t)NPU_PREC_INT8;
        cmd[2] = 0u;    // M
        cmd[3] = 2u;    // N
        cmd[4] = 3u;    // K

        check("I4: the raw 'G' frame is written",
              raw_write(m.raw, cmd, sizeof cmd));
        check("I4: a raw 'G' with M=0 gets \"ERR_DIM\" + 'E'",
              raw_read(m.raw, reply, sizeof reply) &&
              memcmp(reply, text, sizeof text) == 0);

        check("I4: the page reads after the raw 'G'", page_read(m.n, page));
        check("I4: the raw 'G' leaves seq unchanged",
              page[GRX_COMP_W_SEQ] == seq0);
        check("I4: the raw 'G' leaves STATUS untouched",
              page[GRX_COMP_W_STATUS] == status0);

        memset(got, 0, sizeof got);
        check_status("I4: C reads after the raw 'G'",
                     grx_npu_download(m.n, F0_C_ADDR, got, sizeof got),
                     GRX_OK);
        check("I4: the raw 'G' leaves C untouched",
              memcmp(want, got, sizeof got) == 0);
    }

    check_status("I4: the next valid 'G' completes",
                 grx_npu_submit(m.n, &g), GRX_OK);
    check("I4: the page reads again", page_read(m.n, page));
    check("I4: seq advanced by one", page[GRX_COMP_W_SEQ] == seq0 + 1u);
    check("I4: and STATUS is DONE without ERROR",
          (page[GRX_COMP_W_STATUS] & STATUS_DONE) != 0u &&
          (page[GRX_COMP_W_STATUS] & STATUS_ERROR) == 0u);

    model_stop(&m);

    // ---- I5: a failed GEMM -------------------------------------------------

    // A GEMM the engine cannot complete makes the firmware publish
    // STATUS.ERROR and reply with a bare 'E' (handle_gemm after a failed
    // completion).  Only a raw frame sees both, since the driver turns the
    // error into a status.  The injected fault lands before the compute, so
    // C is left as it was.
    if (!model_start(&m, UART_FW_FAULT_GEMM)) {
        printf("\n%d checks, %d failed\n", checks, failures);
        return failures ? 1 : 0;
    }

    check("I5: the page reads", page_read(m.n, page));
    seq0 = page[GRX_COMP_W_SEQ];

    {
        uint8_t cmd[5], reply;
        const int32_t zero[4] = { 0, 0, 0, 0 };
        int32_t got[4];

        cmd[0] = 'G';
        cmd[1] = (uint8_t)NPU_PREC_INT8;
        cmd[2] = 2u;    // M
        cmd[3] = 2u;    // N
        cmd[4] = 3u;    // K

        check("I5: the raw 'G' frame is written",
              raw_write(m.raw, cmd, sizeof cmd));
        check("I5: a failed GEMM replies with a bare 'E'",
              raw_read(m.raw, &reply, 1) && reply == 'E');

        check("I5: the page reads after the failure", page_read(m.n, page));
        check("I5: seq is unchanged", page[GRX_COMP_W_SEQ] == seq0);
        check("I5: STATUS.ERROR is published",
              (page[GRX_COMP_W_STATUS] & STATUS_ERROR) != 0u);

        memset(got, 0, sizeof got);
        check_status("I5: C reads after the failure",
                     grx_npu_download(m.n, GRX_GEMM_C_ADDR, got,
                                      sizeof got), GRX_OK);
        check("I5: and C is untouched", memcmp(zero, got, sizeof got) == 0);
    }

    model_stop(&m);

    printf("\n%d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
