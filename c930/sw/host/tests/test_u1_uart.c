// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Gridworkz
// -----------------------------------------------------------------------------
// test_u1_uart.c -- U1-U6 from doc/G3_bulk_ddr_upload.md, against a simulated
// firmware on the far end of a pty.
//
//   U1  round trip      256 bytes up, then down, byte-identical, CRCs equal
//   U2  CRC refusal     one flipped payload bit -> code 2, DDR unchanged
//   U3  range refusal   0x7F00, 0x9C00, 0xF000 and a straddle -> code 1
//   U4  chunk limit     len 257 -> code 3, the next command still correct
//   U5  descriptor      'D' of 0x9C00 -> GRD1, v1, the built MAX_*,
//                        and one 'G' via submit whose streamed C equals
//                        the C that download returns from DDR
//   U6  large image     16 KB in 64 chunks, back identical, at 115200/921600
//
// The carrier under test is the real grx_uart.c.  The peer is
// tests/uart_fw_sim.c, which decides everything with sw/firmware/grx_bulk.h --
// the same header the firmware compiles -- so a pass is a statement about the
// wire protocol rather than about a host-side imitation of it.  The frames
// cross a tty line discipline, which is where framing bugs actually show.
//
// Each refusal is tested twice.  Raw frames (written on a second descriptor
// of the same pty) put a frame on the wire that the driver would refuse to
// build, so the firmware's own code 1/2/3 is what answers; then a legal frame
// follows immediately, which only works if the two-phase rule held (a refusal
// is sent before the payload, so no payload is left to be read as a command).
// A one-shot fault in the simulator answers a frame the driver did build, so
// the carrier's mapping of each code to GRX_E_* is exercised too.
//
// What this cannot show:
//   * Timing.  A pty has no baud rate, so a wall-clock number here says
//     nothing about 115200 or 921600 on a wire; U6's timing half (the A8
//     baseline) still needs the board.
//   * The boot banner.  The simulator stays quiet; the driver's open()
//     drains whatever is already there with a flush, so a banner that arrived
//     after the host opened the port would be a protocol error that this
//     suite does not cover.
//   * The GEMM command path.  The UART firmware's 'G'/'Q' commands are not
//     modelled because the carrier has no way to issue them: submit() over
//     UART is GRX_E_UNSUPPORTED, which U5 asserts rather than hides.
// -----------------------------------------------------------------------------

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "c930_npu_driver.h"
#include "grx_bulk.h"
#include "grx_npu.h"
#include "grx_uart.h"
#include "uart_fw_sim.h"

#define RAW_TIMEOUT_MS 1500u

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

// ---- A driver on the pty slave, plus a raw descriptor for hostile frames ----

typedef struct {
    grx_transport *t;
    grx_npu *n;
    int raw;
} wire;

static int link_open(wire *l, const char *path, uint32_t baud)
{
    grx_status st;

    memset(l, 0, sizeof *l);
    l->raw = -1;

    st = grx_uart_create(baud, &l->t);
    if (st != GRX_OK)
        return 0;

    grx_uart_set_timeout(l->t, 1500u);

    st = grx_npu_open(&l->n, l->t, path);
    if (st != GRX_OK) {
        grx_uart_destroy(l->t);
        l->t = NULL;
        return 0;
    }

    // The same pty, read and written by the test itself.  The tty's termios
    // is shared by every descriptor, so these bytes are framed exactly as the
    // carrier's are -- only the caller is different.
    l->raw = open(path, O_RDWR | O_NOCTTY | O_NONBLOCK);
    if (l->raw < 0) {
        grx_npu_close(l->n);
        grx_uart_destroy(l->t);
        l->n = NULL;
        l->t = NULL;
        return 0;
    }
    return 1;
}

static void link_close(wire *l)
{
    if (l->raw >= 0)
        (void)close(l->raw);
    if (l->n)
        grx_npu_close(l->n);
    if (l->t)
        grx_uart_destroy(l->t);
    l->raw = -1;
    l->n = NULL;
    l->t = NULL;
}

// ---- Raw frame I/O ---------------------------------------------------------

static int raw_write_all(int fd, const void *buf, size_t len)
{
    const uint8_t *p = (const uint8_t *)buf;
    size_t put = 0;
    uint32_t deadline = grx_npu_now_ms() + RAW_TIMEOUT_MS;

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
            int left = (int)(deadline - grx_npu_now_ms());
            int r;

            if (left <= 0)
                return 0;
            pfd.fd = fd;
            pfd.events = POLLOUT;
            pfd.revents = 0;
            r = poll(&pfd, 1, left);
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

static int raw_read_all(int fd, void *buf, size_t len)
{
    uint8_t *p = (uint8_t *)buf;
    size_t got = 0;
    uint32_t deadline = grx_npu_now_ms() + RAW_TIMEOUT_MS;

    while (got < len) {
        struct pollfd pfd;
        int left = (int)(deadline - grx_npu_now_ms());
        int r;

        if (left <= 0)
            return 0;
        pfd.fd = fd;
        pfd.events = POLLIN;
        pfd.revents = 0;
        r = poll(&pfd, 1, left);
        if (r < 0 && errno == EINTR)
            continue;
        if (r <= 0)
            return 0;

        ssize_t n = read(fd, p + got, len - got);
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

static int raw_expect(int fd, const char *want, size_t len)
{
    uint8_t buf[16];

    if (len > sizeof buf)
        return 0;
    if (!raw_read_all(fd, buf, len))
        return 0;
    return memcmp(buf, want, len) == 0;
}

static int raw_expect_error(int fd, uint8_t code)
{
    char want[16];
    int n;

    n = snprintf(want, sizeof want, "ERR_BULK%02XE", (unsigned)code);
    if (n != 11)
        return 0;
    return raw_expect(fd, want, 11u);
}

static void raw_header(int fd, char cmd, uint32_t addr, uint32_t len)
{
    uint8_t h[9];
    int i;

    h[0] = (uint8_t)cmd;
    for (i = 0; i < 4; i++)
        h[1 + i] = (uint8_t)(addr >> (8 * i));
    for (i = 0; i < 4; i++)
        h[5 + i] = (uint8_t)(len >> (8 * i));

    (void)raw_write_all(fd, h, sizeof h);
}

static void raw_crc(int fd, uint16_t crc)
{
    uint8_t b[2];

    b[0] = (uint8_t)(crc & 0xFFu);
    b[1] = (uint8_t)(crc >> 8);
    (void)raw_write_all(fd, b, sizeof b);
}

// A complete, legal upload frame, written by hand.  Used to show that the
// link still reads the next header correctly after a refusal.
static int raw_upload(int fd, uint32_t addr, const uint8_t *payload,
                      uint32_t len)
{
    raw_header(fd, 'U', addr, len);
    if (!raw_expect(fd, "K", 1))
        return 0;
    if (!raw_write_all(fd, payload, len))
        return 0;
    raw_crc(fd, grx_crc16_frame(addr, len, payload));
    return raw_expect(fd, "A", 1);
}

// ---- A firmware plus a driver -------------------------------------------------

typedef struct {
    char path[128];
    wire l;
    uart_fw fw;
} model;

static int model_start(model *m, uart_fw_mode mode, uint32_t baud)
{
    memset(m, 0, sizeof *m);
    m->l.raw = -1;

    if (uart_fw_spawn(&m->fw, m->path, sizeof m->path, mode) != 0) {
        check("the pty firmware simulator starts", 0);
        return 0;
    }
    if (!link_open(&m->l, m->path, baud)) {
        check("the carrier opens the pty", 0);
        (void)uart_fw_stop(&m->fw, NULL);
        return 0;
    }
    return 1;
}

// Close the driver first: the child exits when the last slave descriptor is
// gone, and only then does it hand its counters back.
static int model_stop_stats(model *m, uart_fw_stats *stats)
{
    link_close(&m->l);
    return uart_fw_stop(&m->fw, stats) >= 0;
}

static void model_stop(model *m, uart_fw_stats *stats)
{
    (void)model_stop_stats(m, stats);
}

// ---- U1 --------------------------------------------------------------------

static void test_u1(void)
{
    model m;
    uint8_t out[256], back[256];
    int i;

    printf("\n=== U1: round trip ===\n");
    if (!model_start(&m, UART_FW_NORMAL, 115200u))
        return;

    for (i = 0; i < 256; i++)
        out[i] = (uint8_t)(i * 7 + 3);
    memset(back, 0, sizeof back);

    check_status("U1: a 256-byte chunk uploads",
                 grx_npu_upload(m.l.n, 0x8000u, out, sizeof out), GRX_OK);
    check_status("U1: and downloads again",
                 grx_npu_download(m.l.n, 0x8000u, back, sizeof back), GRX_OK);
    check("U1: the bytes are identical", memcmp(out, back, sizeof out) == 0);
    check("U1: the two CRCs are equal",
          grx_crc16_frame(0x8000u, 256u, out) ==
          grx_crc16_frame(0x8000u, 256u, back));

    model_stop(&m, NULL);
}

// ---- U2 --------------------------------------------------------------------

static void test_u2(void)
{
    model m;
    uint8_t old[64], fresh[64], on_the_wire[64], back[64];
    uint16_t crc;
    int i;

    printf("\n=== U2: a CRC refusal ===\n");
    if (!model_start(&m, UART_FW_NORMAL, 115200u))
        return;

    for (i = 0; i < 64; i++) {
        old[i] = 0x5A;
        fresh[i] = (uint8_t)(0xC0 + i);
    }
    check_status("U2: the old bytes are in DDR",
                 grx_npu_upload(m.l.n, 0x8200u, old, sizeof old), GRX_OK);

    // A legal header, then a payload with one bit flipped.  The CRC sent is
    // the CRC of the payload as it left the host, so the firmware's copy is
    // the one that differs -- exactly what a noisy wire produces.
    memcpy(on_the_wire, fresh, sizeof on_the_wire);
    crc = grx_crc16_frame(0x8200u, 64u, on_the_wire);
    on_the_wire[17] ^= 0x01u;

    raw_header(m.l.raw, 'U', 0x8200u, 64u);
    check("U2: the header is acknowledged", raw_expect(m.l.raw, "K", 1));
    check("U2: the payload is accepted for checking",
          raw_write_all(m.l.raw, on_the_wire, sizeof on_the_wire));
    raw_crc(m.l.raw, crc);
    check("U2: one flipped bit is refused with code 2",
          raw_expect_error(m.l.raw, GRX_BULK_ERR_CRC));

    memset(back, 0, sizeof back);
    check_status("U2: DDR still reads after the refusal",
                 grx_npu_download(m.l.n, 0x8200u, back, sizeof back), GRX_OK);
    check("U2: and still holds the old bytes",
          memcmp(back, old, sizeof old) == 0);

    model_stop(&m, NULL);

    // The same refusal in answer to a frame the carrier built: this is the
    // carrier's own code-2 branch, and the retry is what the driver's
    // "refused at the payload, so re-send from the header" rule promises.
    if (!model_start(&m, UART_FW_FAULT_CRC, 115200u))
        return;

    check_status("U2: a code-2 answer surfaces as GRX_E_CRC",
                 grx_npu_upload(m.l.n, 0x8400u, fresh, 32u), GRX_E_CRC);
    check_status("U2: the same chunk then goes through",
                 grx_npu_upload(m.l.n, 0x8400u, fresh, 32u), GRX_OK);
    memset(back, 0, sizeof back);
    check_status("U2: and reads back",
                 grx_npu_download(m.l.n, 0x8400u, back, 32u), GRX_OK);
    check("U2: with the bytes that were sent", memcmp(back, fresh, 32u) == 0);

    model_stop(&m, NULL);
}

// ---- U3 --------------------------------------------------------------------

static void test_u3(void)
{
    model m;
    static const struct {
        char cmd;
        uint32_t addr;
        uint32_t len;
    } refused[] = {
        { 'U', 0x7F00u, 4u },    // below the window
        { 'U', 0x9C00u, 4u },    // the descriptor page is read-only
        { 'U', 0xF000u, 4u },    // the end of DDR
        { 'U', 0x9BF0u, 32u },   // straddles the descriptor page
        { 'D', 0x7F00u, 4u },    // and the read path agrees
    };
    const uint8_t four[4] = { 1, 2, 3, 4 };
    uint8_t back[4];
    char label[96];
    unsigned i;
    int ok;

    printf("\n=== U3: a range refusal ===\n");
    if (!model_start(&m, UART_FW_NORMAL, 115200u))
        return;

    for (i = 0; i < sizeof refused / sizeof refused[0]; i++) {
        raw_header(m.l.raw, refused[i].cmd, refused[i].addr, refused[i].len);
        snprintf(label, sizeof label, "U3: %c 0x%04X len %u is refused with code 1",
                 refused[i].cmd, (unsigned)refused[i].addr,
                 (unsigned)refused[i].len);
        check(label, raw_expect_error(m.l.raw, GRX_BULK_ERR_RANGE));
    }

    // No payload followed a refusal, so the next header cannot be mistaken
    // for one -- and here it is received, stored and read back through the
    // driver, which is the whole point of the two-phase rule.
    check("U3: a legal frame after the refusals still uploads",
          raw_upload(m.l.raw, 0x8000u, four, sizeof four));
    memset(back, 0, sizeof back);
    ok = (grx_npu_download(m.l.n, 0x8000u, back, sizeof back) == GRX_OK) &&
         (memcmp(back, four, sizeof four) == 0);
    check("U3: and the driver reads what the raw frame wrote", ok);

    // The driver refuses the same addresses before a byte is sent.  If it
    // sent a header anyway, the firmware would answer and the next command
    // would read the stale reply.
    check_status("U3: 0x7F00 is refused locally",
                 grx_npu_upload(m.l.n, 0x7F00u, four, sizeof four), GRX_E_RANGE);
    check_status("U3: 0x9C00 is refused locally",
                 grx_npu_upload(m.l.n, 0x9C00u, four, sizeof four), GRX_E_RANGE);
    check_status("U3: 0xF000 is refused locally",
                 grx_npu_upload(m.l.n, 0xF000u, four, sizeof four), GRX_E_RANGE);
    check_status("U3: and 0x7F00 is refused on the read path",
                 grx_npu_download(m.l.n, 0x7F00u, back, sizeof back), GRX_E_RANGE);

    check_status("U3: the link still works after local refusals",
                 grx_npu_upload(m.l.n, 0x8800u, four, sizeof four), GRX_OK);
    memset(back, 0, sizeof back);
    ok = (grx_npu_download(m.l.n, 0x8800u, back, sizeof back) == GRX_OK) &&
         (memcmp(back, four, sizeof four) == 0);
    check("U3: and that chunk reads back", ok);

    model_stop(&m, NULL);

    // A code-1 answer to a frame the carrier considered legal: a firmware
    // built with a narrower window than the host expected.
    if (!model_start(&m, UART_FW_FAULT_RANGE, 115200u))
        return;
    check_status("U3: a code-1 answer surfaces as GRX_E_RANGE",
                 grx_npu_upload(m.l.n, 0x8A00u, four, sizeof four), GRX_E_RANGE);
    check_status("U3: and the next upload succeeds",
                 grx_npu_upload(m.l.n, 0x8A00u, four, sizeof four), GRX_OK);
    model_stop(&m, NULL);
}

// ---- U4 --------------------------------------------------------------------

static void test_u4(void)
{
    model m;
    uint8_t big[257], back[257];
    const uint8_t four[4] = { 9, 8, 7, 6 };
    grx_transport *t;
    int i;

    printf("\n=== U4: the chunk limit ===\n");
    if (!model_start(&m, UART_FW_NORMAL, 115200u))
        return;

    // len = 257 is refused at the header, before 'K', so the payload the
    // host would have sent next is never expected by the firmware.
    raw_header(m.l.raw, 'U', 0x8000u, 257u);
    check("U4: len 257 is refused with code 3",
          raw_expect_error(m.l.raw, GRX_BULK_ERR_CHUNK));

    check("U4: the next command is interpreted correctly",
          raw_upload(m.l.raw, 0x8100u, four, sizeof four));

    raw_header(m.l.raw, 'D', 0x8000u, 0u);
    check("U4: len 0 is refused with code 3",
          raw_expect_error(m.l.raw, GRX_BULK_ERR_CHUNK));

    for (i = 0; i < (int)sizeof big; i++)
        big[i] = (uint8_t)(i ^ 0x35);

    // The carrier enforces the same rule before the wire, and the driver's
    // own API is chunk-agnostic: it splits anything into 256-byte frames.
    t = grx_npu_transport(m.l.n);
    check_status("U4: the carrier refuses len 0",
                 t->upload(t, 0x8000u, big, 0u), GRX_E_CHUNK);
    check_status("U4: the carrier refuses len 257",
                 t->upload(t, 0x8000u, big, 257u), GRX_E_CHUNK);
    check_status("U4: len 257 at the driver API is split into chunks",
                 grx_npu_upload(m.l.n, 0x8200u, big, sizeof big), GRX_OK);
    check_status("U4: a full 257 bytes of payload still uploads",
                 grx_npu_upload(m.l.n, 0x8300u, big, sizeof big), GRX_OK);
    memset(back, 0, sizeof back);
    check_status("U4: and reads back",
                 grx_npu_download(m.l.n, 0x8300u, back, sizeof back), GRX_OK);
    check("U4: byte-identical across the split",
          memcmp(big, back, sizeof big) == 0);

    model_stop(&m, NULL);

    if (!model_start(&m, UART_FW_FAULT_CHUNK, 115200u))
        return;
    check_status("U4: a code-3 answer surfaces as GRX_E_CHUNK",
                 grx_npu_upload(m.l.n, 0x8000u, four, sizeof four), GRX_E_CHUNK);
    check_status("U4: and the next upload succeeds",
                 grx_npu_upload(m.l.n, 0x8000u, four, sizeof four), GRX_OK);
    model_stop(&m, NULL);
}

// ---- U5 --------------------------------------------------------------------

static void test_u5(void)
{
    model m;
    const grx_npu_desc *d;
    grx_npu_gemm g;
    uint8_t raw[64];
    uint32_t v = 0;
    int ok;

    printf("\n=== U5: the descriptor ===\n");
    if (!model_start(&m, UART_FW_NORMAL, 115200u))
        return;

    check_status("U5: enumerate finds the device over UART",
                 grx_npu_enumerate(m.l.n, 2000u), GRX_OK);

    d = grx_npu_descriptor(m.l.n);
    ok = (d != NULL);
    check("U5: the descriptor was read", ok);
    if (!ok) {
        model_stop(&m, NULL);
        return;
    }

    check("U5: magic is GRD1", d->words[GRX_DESC_W_MAGIC] == GRX_DESC_MAGIC);
    check("U5: version is 1", d->version == GRX_DESC_VERSION);
    check("U5: protocol is 2", d->proto == GRX_BULK_PROTO_VERSION);
    check("U5: MAX_M/N/K are the ones the firmware was built with (8/12/16)",
          d->max_m == 8u && d->max_n == 12u && d->max_k == 16u);
    check("U5: queue depth is 4", d->queue_depth == 4u);
    check("U5: DDR window is 64 KB", d->ddr_window == GRX_NPU_DDR_WINDOW);
    check("U5: chunk is 256", d->chunk == GRX_BULK_CHUNK);
    check("U5: the window is 0x8000-0xF000",
          d->bulk_start == GRX_BULK_START && d->bulk_end == GRX_BULK_END);
    check("U5: the completion page is 0x9E00, version 1",
          d->comp_page == GRX_COMP_ADDR && d->comp_version == GRX_COMP_VERSION);
    check("U5: A/B/C are the firmware's fixed buffers",
          d->words[GRX_DESC_W_A] == FW_GEMM_A &&
          d->words[GRX_DESC_W_B] == FW_GEMM_B &&
          d->words[GRX_DESC_W_C] == FW_GEMM_C);
    check("U5: the tile limits are flagged as real",
          (d->flags & GRX_DESC_FLAG_TILE_LIMITS) != 0u);

    // The same 80 bytes are what a raw 'D' of 0x9C00 returns, and the magic
    // is the little-endian spelling of "GRD1" on the wire.
    memset(raw, 0, sizeof raw);
    check_status("U5: the page itself reads with 'D'",
                 grx_npu_download(m.l.n, GRX_DESC_ADDR, raw, 64u), GRX_OK);
    check("U5: and starts with the GRD1 magic, little-endian",
          raw[0] == '1' && raw[1] == 'D' && raw[2] == 'R' && raw[3] == 'G');

    // No register window on this carrier, so there is no CAPS to report and
    // no CSR to read.  That is the state of the UART path, not a property
    // of this firmware.
    check("U5: no caps without a register window",
          grx_npu_get_caps(m.l.n) == NULL);
    check_status("U5: a CSR read is unsupported over UART",
                 grx_npu_read_csr(m.l.n, 0x04u, &v), GRX_E_UNSUPPORTED);

    // The command path is wired (G4's 'G'): submit runs the firmware's GEMM
    // on the fixed A/B/C buffers and returns when it has completed, so this
    // is a round trip through the pty in both directions, not an error.
    {
        const uint32_t gm = 2u, gn = 2u, gk = 3u;
        const uint8_t a[2 * 3] = { 1, 2, 3, 4, 5, 6 };
        const uint8_t b[3 * 2] = { 7, 8, 9, 10, 11, 12 };
        int32_t want[4], got[4];
        uint32_t page[GRX_COMP_WORDS];
        uint32_t seq0;
        uint32_t r, c, i;

        for (r = 0; r < gm; r++) {
            for (c = 0; c < gn; c++) {
                want[r * gn + c] = 0;
                for (i = 0; i < gk; i++)
                    want[r * gn + c] += a[r * gk + i] * b[i * gn + c];
            }
        }

        check_status("U5: the completion page reads",
                     grx_npu_download(m.l.n, GRX_COMP_ADDR, page,
                                      (uint32_t)sizeof page), GRX_OK);
        seq0 = page[GRX_COMP_W_SEQ];

        memset(&g, 0, sizeof g);
        g.m = gm;
        g.n = gn;
        g.k = gk;
        g.a_base = GRX_GEMM_A_ADDR;
        g.b_base = GRX_GEMM_B_ADDR;
        g.c_base = GRX_GEMM_C_ADDR;
        g.prec = NPU_PREC_INT8;

        check_status("U5: A is preloaded",
                     grx_npu_upload(m.l.n, GRX_GEMM_A_ADDR, a, sizeof a), GRX_OK);
        check_status("U5: B is preloaded",
                     grx_npu_upload(m.l.n, GRX_GEMM_B_ADDR, b, sizeof b), GRX_OK);

        // The drained-C CRC is a diagnostic: off by default, so a normal
        // submit pays no per-byte CRC, and turned on only for this check.
        {
            uint32_t len = 0;

            check("U5: the drained-C CRC is off by default",
                  grx_uart_last_c(m.l.t, &len) == 0 && len == 0u);
            grx_uart_trace_c(m.l.t, 1);
        }

        check_status("U5: submit runs 'G' and completes",
                     grx_npu_submit(m.l.n, &g), GRX_OK);

        check_status("U5: the page reads after the command",
                     grx_npu_download(m.l.n, GRX_COMP_ADDR, page,
                                      (uint32_t)sizeof page), GRX_OK);
        check("U5: seq advanced by one", page[GRX_COMP_W_SEQ] == seq0 + 1u);
        check("U5: STATUS says DONE and not ERROR",
              (page[GRX_COMP_W_STATUS] & 0x2u) != 0u &&
              (page[GRX_COMP_W_STATUS] & 0x4u) == 0u);
        check("U5: the counters counted the MACs",
              page[GRX_COMP_W_OPS] == gm * gn * gk);

        memset(got, 0, sizeof got);
        check_status("U5: C reads back",
                     grx_npu_download(m.l.n, GRX_GEMM_C_ADDR, got,
                                      (uint32_t)sizeof got), GRX_OK);
        check("U5: C is A x B", memcmp(want, got, sizeof want) == 0);

        // submit drains the C 'G' streams and returns before the caller can
        // look at it, so the carrier records a CRC-16 of those bytes (no
        // extra wire traffic) and this compares it with the C in DDR.
        {
            uint32_t len = 0;
            uint16_t wire = grx_uart_last_c(m.l.t, &len);

            check("U5: the streamed C is the C in DDR",
                  len == (uint32_t)sizeof got &&
                  wire == grx_crc16((const uint8_t *)(const void *)got,
                                    (uint32_t)sizeof got));
        }

        // With tracing off again, the same command records nothing: the
        // per-byte CRC is paid only when a check asks for it.
        grx_uart_trace_c(m.l.t, 0);
        check_status("U5: a submit with tracing off still completes",
                     grx_npu_submit(m.l.n, &g), GRX_OK);
        {
            uint32_t len = 99u;

            check("U5: and records no drained-C CRC",
                  grx_uart_last_c(m.l.t, &len) == 0 && len == 0u);
        }

        // The command path completes before it answers, so nothing is left
        // outstanding and a drain is a no-op rather than a CSR poll.  A zero
        // budget is OK for the same reason -- A3 is where a zero budget on a
        // running batch is a timeout, and this must not be that.
        check_status("U5: a drain after the command is a no-op",
                     grx_npu_drain(m.l.n, 1000u), GRX_OK);
        check_status("U5: and with no budget, because nothing is outstanding",
                     grx_npu_drain(m.l.n, 0u), GRX_OK);
    }

    model_stop(&m, NULL);
}

// ---- U6 --------------------------------------------------------------------

static void u6_at(uint32_t baud)
{
    const uint32_t len = 16u * 1024u;
    model m;
    uart_fw_stats stats;
    uint8_t *out, *back;
    uint32_t i;
    int ok;

    printf("\n=== U6: a 16 KB image at %u baud ===\n", (unsigned)baud);
    if (!model_start(&m, UART_FW_NORMAL, baud))
        return;

    out = (uint8_t *)malloc(len);
    back = (uint8_t *)malloc(len);
    if (!out || !back) {
        check("U6: the image buffers are allocated", 0);
        free(out);
        free(back);
        model_stop(&m, NULL);
        return;
    }

    for (i = 0; i < len; i++)
        out[i] = (uint8_t)((i * 31u + 7u) & 0xFFu);
    memset(back, 0, len);

    check_status("U6: 16 KB uploads (64 chunks of 256 by the carrier)",
                 grx_npu_upload(m.l.n, 0xA000u, out, len), GRX_OK);
    check_status("U6: and downloads again",
                 grx_npu_download(m.l.n, 0xA000u, back, len), GRX_OK);
    check("U6: the image is byte-identical", memcmp(out, back, len) == 0);
    check("U6: the whole-image CRCs are equal",
          grx_crc16(out, len) == grx_crc16(back, len));

    ok = model_stop_stats(&m, &stats);
    check("U6: the firmware exited cleanly", ok);
    if (ok) {
        check("U6: the firmware saw exactly 64 upload commands",
              stats.uploads == 64u);
        check("U6: and exactly 64 download commands",
              stats.downloads == 64u);
        check("U6: with nothing refused or misread",
              stats.refusals == 0u && stats.unknown == 0u);
    }

    free(out);
    free(back);
}

// ---- main ------------------------------------------------------------------

int main(void)
{
    // A closed pty raises SIGPIPE on some paths; the carrier reports EIO and
    // this test reports the status, it should not die on a signal.
    (void)signal(SIGPIPE, SIG_IGN);

    printf("U1-U6: the UART carrier, against a simulated firmware on a pty\n");

    test_u1();
    test_u2();
    test_u3();
    test_u4();
    test_u5();

    // The production rate, and the one the bringup runs at.  On a pty these
    // differ only in the termios word: neither says anything about how long
    // 16 KB takes on a wire.
    u6_at(115200u);
    u6_at(921600u);

    printf("\n%d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
