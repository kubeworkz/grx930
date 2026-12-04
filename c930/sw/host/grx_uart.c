// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Gridworkz
// -----------------------------------------------------------------------------
// grx_uart.c -- the G3 bulk protocol over a POSIX tty.
//
// Every command is two-phase: the host sends the header and waits for 'K'
// before sending a payload, so a refused header never leaves an unread
// payload in the receiver -- the desync a one-phase framing has, where the
// payload bytes are then parsed as the next command.
//
//   'U' addr[4] len[4]        -> 'K' | error
//       payload[len] crc[2]   -> 'A' | error
//
//   'D' addr[4] len[4]        -> 'K' | error
//       payload[len] crc[2] 'A'
//
// An error reply is the eleven bytes "ERR_BULK" + two hex digits + 'E'; the
// code maps to 1 range, 2 CRC, 3 chunk size.  All integers are
// little-endian, and the CRC is CRC-16/CCITT-FALSE over addr, len and the
// payload (sw/firmware/grx_bulk.h is the normative copy).
//
// U1-U6 run against a firmware simulated in a child process on a pty
// (tests/uart_fw_sim.c).  A pty has no baud rate, so they test the
// framing and the CRC and say nothing about wire timing: A8 still needs a
// board.  This carrier has no register window.
//
// The GEMM command path is G4's 'G' and 'Q': submit runs the firmware's
// command on its fixed A/B/C buffers, and completes before it answers, so
// nothing here reads a CSR and nothing is left outstanding to drain.
// -----------------------------------------------------------------------------

#define _POSIX_C_SOURCE 200809L

#include "grx_uart.h"
#include "grx_bulk.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdlib.h>
#include <string.h>
#include <termios.h>
#include <unistd.h>

typedef struct {
    grx_transport base;
    uint32_t baud;
    uint32_t timeout_ms;
    int fd;
    // What the last traced 'G' drained, for grx_uart_last_c().
    int      trace_c;
    uint16_t last_c_crc;
    uint32_t last_c_len;
    int      last_c_valid;
} grx_uart;

static speed_t baud_speed(uint32_t baud)
{
    switch (baud) {
        case 115200u: return B115200;
        case 230400u: return B230400;
        case 460800u: return B460800;
        case 921600u: return B921600;
        default:      return 0;
    }
}

// 0 on timeout, 1 ready, -1 on a poll error.
static int wait_fd(int fd, short events, uint32_t deadline)
{
    for (;;) {
        struct pollfd p;
        uint32_t now = grx_npu_now_ms();
        int ms, r;

        if ((int32_t)(now - deadline) >= 0)
            return 0;

        p.fd = fd;
        p.events = events;
        p.revents = 0;
        ms = (int)(deadline - now);
        if (ms < 1)
            ms = 1;

        r = poll(&p, 1, ms);
        if (r > 0)
            return 1;
        if (r < 0 && errno != EINTR)
            return -1;
    }
}

static grx_status read_exact(grx_uart *u, uint8_t *buf, size_t len,
                             uint32_t deadline)
{
    size_t got = 0;

    while (got < len) {
        ssize_t n = read(u->fd, buf + got, len - got);

        if (n > 0) {
            got += (size_t)n;
            continue;
        }
        if (n < 0 && errno == EINTR)
            continue;
        if (n == 0 || (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK))) {
            int w = wait_fd(u->fd, POLLIN, deadline);

            if (w == 0)
                return GRX_E_TIMEOUT;
            if (w < 0)
                return GRX_E_BUS;
            continue;
        }
        return GRX_E_BUS;
    }
    return GRX_OK;
}

static grx_status write_exact(grx_uart *u, const uint8_t *buf, size_t len,
                              uint32_t deadline)
{
    size_t put = 0;

    while (put < len) {
        ssize_t n = write(u->fd, buf + put, len - put);

        if (n > 0) {
            put += (size_t)n;
            continue;
        }
        if (n < 0 && errno == EINTR)
            continue;
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            int w = wait_fd(u->fd, POLLOUT, deadline);

            if (w == 0)
                return GRX_E_TIMEOUT;
            if (w < 0)
                return GRX_E_BUS;
            continue;
        }
        return GRX_E_BUS;
    }
    return GRX_OK;
}

static int hex_digit(uint8_t c)
{
    if (c >= '0' && c <= '9')
        return (int)(c - '0');
    if (c >= 'A' && c <= 'F')
        return (int)(c - 'A' + 10);
    if (c >= 'a' && c <= 'f')
        return (int)(c - 'a' + 10);
    return -1;
}

// The leading 'E' of "ERR_BULK" has already been consumed.  Ten bytes
// remain: "RR_BULK", two hex digits, then the terminator 'E'.
static grx_status error_reply(grx_uart *u, uint32_t deadline)
{
    uint8_t rest[10];
    grx_status st = read_exact(u, rest, sizeof rest, deadline);
    int hi, lo, code;

    if (st != GRX_OK)
        return st;
    if (memcmp(rest, "RR_BULK", 7) != 0)
        return GRX_E_PROTO;

    hi = hex_digit(rest[7]);
    lo = hex_digit(rest[8]);
    if (hi < 0 || lo < 0)
        return GRX_E_PROTO;
    code = hi * 16 + lo;

    switch (code) {
        case GRX_BULK_ERR_RANGE: return GRX_E_RANGE;
        case GRX_BULK_ERR_CRC:   return GRX_E_CRC;
        case GRX_BULK_ERR_CHUNK: return GRX_E_CHUNK;
        default:                 return GRX_E_DEVICE;
    }
}

// The command path's errors.  The leading 'E' has been read, and what is
// left depends on the code: a refused GEMM is "RR_DIM" + 'E', while a bulk
// reply is "RR_BULK" + two hex digits + 'E'.
static grx_status command_error(grx_uart *u, uint32_t deadline)
{
    uint8_t head[6];
    uint8_t tail[4];   // 'K', two hex digits, 'E'
    grx_status st;
    int hi, lo, code;

    if ((st = read_exact(u, head, sizeof head, deadline)) != GRX_OK)
        return st;

    if (memcmp(head, "RR_DIM", sizeof head) == 0) {
        uint8_t end;

        if ((st = read_exact(u, &end, 1, deadline)) != GRX_OK)
            return st;
        return (end == 'E') ? GRX_E_ARG : GRX_E_PROTO;
    }
    if (memcmp(head, "RR_BUL", sizeof head) != 0)
        return GRX_E_PROTO;

    if ((st = read_exact(u, tail, sizeof tail, deadline)) != GRX_OK)
        return st;
    if (tail[0] != 'K' || tail[3] != 'E')
        return GRX_E_PROTO;

    hi = hex_digit(tail[1]);
    lo = hex_digit(tail[2]);
    if (hi < 0 || lo < 0)
        return GRX_E_PROTO;
    code = hi * 16 + lo;

    switch (code) {
        case GRX_BULK_ERR_RANGE: return GRX_E_RANGE;
        case GRX_BULK_ERR_CRC:   return GRX_E_CRC;
        case GRX_BULK_ERR_CHUNK: return GRX_E_CHUNK;
        default:                 return GRX_E_DEVICE;
    }
}

static grx_status send_header(grx_uart *u, uint8_t cmd, uint32_t addr,
                               uint32_t len, uint32_t deadline)
{
    uint8_t hdr[9];
    uint8_t reply;
    grx_status st;
    int i;

    hdr[0] = cmd;
    for (i = 0; i < 4; i++)
        hdr[1 + i] = (uint8_t)(addr >> (8 * i));
    for (i = 0; i < 4; i++)
        hdr[5 + i] = (uint8_t)(len >> (8 * i));

    if ((st = write_exact(u, hdr, sizeof hdr, deadline)) != GRX_OK)
        return st;
    if ((st = read_exact(u, &reply, 1, deadline)) != GRX_OK)
        return st;

    if (reply == 'K')
        return GRX_OK;
    if (reply == 'E')
        return error_reply(u, deadline);
    return GRX_E_PROTO;
}

// ---- The seam --------------------------------------------------------------

static grx_status uart_open(grx_transport *t, const char *path)
{
    grx_uart *u = (grx_uart *)t;
    struct termios tio;
    speed_t sp;
    int fd;

    if (!path)
        return GRX_E_ARG;
    sp = baud_speed(u->baud);
    if (!sp)
        return GRX_E_ARG;
    if (u->fd >= 0)
        return GRX_OK;

    fd = open(path, O_RDWR | O_NOCTTY | O_NONBLOCK);
    if (fd < 0)
        return (errno == ENOENT || errno == ENODEV) ? GRX_E_ABSENT : GRX_E_BUS;

    if (tcgetattr(fd, &tio) != 0) {
        (void)close(fd);
        return GRX_E_BUS;
    }

    // Raw 8N1, no flow control, no echo -- spelled out rather than
    // cfmakeraw(), which is not declared under _POSIX_C_SOURCE.
    tio.c_iflag &= ~(IGNBRK | BRKINT | PARMRK | ISTRIP | INLCR |
                     IGNCR | ICRNL | IXON);
    tio.c_oflag &= ~OPOST;
    tio.c_lflag &= ~(ECHO | ECHONL | ICANON | ISIG | IEXTEN);
    tio.c_cflag &= ~(CSIZE | PARENB | CSTOPB);
#ifdef CRTSCTS
    tio.c_cflag &= ~CRTSCTS;   // not visible under _POSIX_C_SOURCE
#endif
    tio.c_cflag |= CS8 | CLOCAL | CREAD;
    tio.c_cc[VMIN] = 0;
    tio.c_cc[VTIME] = 0;

    if (cfsetispeed(&tio, sp) != 0 || cfsetospeed(&tio, sp) != 0 ||
        tcsetattr(fd, TCSANOW, &tio) != 0) {
        (void)close(fd);
        return GRX_E_BUS;
    }
    (void)tcflush(fd, TCIOFLUSH);

    u->fd = fd;
    return GRX_OK;
}

static void uart_close(grx_transport *t)
{
    grx_uart *u = (grx_uart *)t;

    if (u->fd >= 0) {
        (void)close(u->fd);
        u->fd = -1;
    }
}

// No register command exists in this firmware.  Saying so is the honest
// answer; a driver that guessed a register map over UART would be wrong.
static grx_status uart_read32(grx_transport *t, uint32_t addr, uint32_t *out)
{
    (void)t;
    (void)addr;
    if (out)
        *out = 0;
    return GRX_E_UNSUPPORTED;
}

static grx_status uart_write32(grx_transport *t, uint32_t addr, uint32_t val)
{
    (void)t;
    (void)addr;
    (void)val;
    return GRX_E_UNSUPPORTED;
}

static grx_status uart_upload(grx_transport *t, uint32_t addr,
                              const void *buf, uint32_t len)
{
    grx_uart *u = (grx_uart *)t;
    const uint8_t *p = (const uint8_t *)buf;
    uint32_t deadline = grx_npu_now_ms() + u->timeout_ms;
    uint16_t crc;
    uint8_t tail[2], reply;
    grx_status st;

    if (!p || len == 0u || len > GRX_BULK_CHUNK)
        return GRX_E_CHUNK;
    if (!grx_bulk_writable(addr, len))
        return GRX_E_RANGE;

    if ((st = send_header(u, 'U', addr, len, deadline)) != GRX_OK)
        return st;

    crc = grx_crc16_frame(addr, len, p);
    tail[0] = (uint8_t)(crc & 0xFFu);
    tail[1] = (uint8_t)(crc >> 8);

    if ((st = write_exact(u, p, len, deadline)) != GRX_OK)
        return st;
    if ((st = write_exact(u, tail, sizeof tail, deadline)) != GRX_OK)
        return st;
    if ((st = read_exact(u, &reply, 1, deadline)) != GRX_OK)
        return st;

    // A CRC refusal leaves DDR untouched (the firmware stages the whole
    // chunk), so the chunk is safe to retry from its header.
    if (reply == 'A')
        return GRX_OK;
    if (reply == 'E')
        return error_reply(u, deadline);
    return GRX_E_PROTO;
}

static grx_status uart_download(grx_transport *t, uint32_t addr,
                                void *buf, uint32_t len)
{
    grx_uart *u = (grx_uart *)t;
    uint8_t *p = (uint8_t *)buf;
    uint32_t deadline = grx_npu_now_ms() + u->timeout_ms;
    uint8_t tail[2], reply;
    uint16_t crc, wire;
    grx_status st;

    if (!p || len == 0u || len > GRX_BULK_CHUNK)
        return GRX_E_CHUNK;
    if (!grx_bulk_readable(addr, len))
        return GRX_E_RANGE;

    if ((st = send_header(u, 'D', addr, len, deadline)) != GRX_OK)
        return st;
    if ((st = read_exact(u, p, len, deadline)) != GRX_OK)
        return st;
    if ((st = read_exact(u, tail, sizeof tail, deadline)) != GRX_OK)
        return st;
    if ((st = read_exact(u, &reply, 1, deadline)) != GRX_OK)
        return st;

    if (reply == 'E')
        return error_reply(u, deadline);
    if (reply != 'A')
        return GRX_E_PROTO;

    // A download carries the CRC an upload of the same bytes would have.
    crc = grx_crc16_frame(addr, len, p);
    wire = (uint16_t)(tail[0] | ((uint16_t)tail[1] << 8));
    return (crc == wire) ? GRX_OK : GRX_E_CRC;
}

// G4's 'G': prec M N K -> C[M*N*4] then 'A', or "ERR_DIM" + 'E'.  The
// firmware runs the command on its own fixed buffers, writes C into C's DDR
// and streams it, and returns only when the GEMM has completed.  The stream
// is consumed, because the trailing 'A' has to be read for the next command
// to be framed; the caller reads C from DDR with 'D'.
static grx_status uart_gemm(grx_transport *t, uint32_t prec, uint32_t m,
                            uint32_t n, uint32_t k)
{
    grx_uart *u = (grx_uart *)t;
    uint32_t deadline = grx_npu_now_ms() + u->timeout_ms;
    uint8_t cmd[5], reply;
    uint8_t sink[GRX_BULK_CHUNK];
    uint64_t c_bytes = (uint64_t)m * (uint64_t)n * 4u;
    uint64_t done = 0;
    uint16_t crc = GRX_CRC16_INIT;
    grx_status st;

    if (prec > 0xFFu || m > 0xFFu || n > 0xFFu || k > 0xFFu)
        return GRX_E_ARG;

    u->last_c_valid = 0;

    cmd[0] = 'G';
    cmd[1] = (uint8_t)prec;
    cmd[2] = (uint8_t)m;
    cmd[3] = (uint8_t)n;
    cmd[4] = (uint8_t)k;

    if ((st = write_exact(u, cmd, sizeof cmd, deadline)) != GRX_OK)
        return st;

    // With M*N == 0 the reply carries no C, so a refusal is unambiguous.
    // With M*N > 0 the firmware's "ERR_DIM" cannot be told from C, so a
    // refusal desyncs and is a protocol error here -- it cannot happen with
    // a truthful descriptor, whose limits are the firmware's own.
    if (c_bytes == 0u) {
        if ((st = read_exact(u, &reply, 1, deadline)) != GRX_OK)
            return st;
        if (reply == 'E')
            return command_error(u, deadline);
        if (reply != 'A')
            return GRX_E_PROTO;

        if (u->trace_c) {
            u->last_c_crc = GRX_CRC16_INIT;
            u->last_c_len = 0u;
            u->last_c_valid = 1;
        }
        return GRX_OK;
    }

    while (done < c_bytes) {
        uint32_t take = (uint32_t)(c_bytes - done);
        uint32_t i;

        if (take > GRX_BULK_CHUNK)
            take = GRX_BULK_CHUNK;
        if ((st = read_exact(u, sink, take, deadline)) != GRX_OK)
            return st;
        if (u->trace_c)
            for (i = 0; i < take; i++)
                crc = grx_crc16_update(crc, sink[i]);
        done += take;
    }
    if ((st = read_exact(u, &reply, 1, deadline)) != GRX_OK)
        return st;

    // C has already arrived, so this byte cannot begin an error reply.
    if (reply != 'A')
        return GRX_E_PROTO;

    if (u->trace_c) {
        u->last_c_crc = crc;
        u->last_c_len = (uint32_t)c_bytes;
        u->last_c_valid = 1;
    }
    return GRX_OK;
}

void grx_uart_trace_c(grx_transport *t, int on)
{
    grx_uart *u = (grx_uart *)t;

    if (!u)
        return;
    u->trace_c = on ? 1 : 0;
    if (!u->trace_c)
        u->last_c_valid = 0;
}

uint16_t grx_uart_last_c(grx_transport *t, uint32_t *len)
{
    grx_uart *u = (grx_uart *)t;

    if (len)
        *len = 0;
    if (!u || !u->last_c_valid)
        return 0;
    if (len)
        *len = u->last_c_len;
    return u->last_c_crc;
}

// G4's 'Q': prec M N K_lo K_hi count -> one 'A' when all `count` completed,
// or a bare 'E' when the engine flagged an error.  It runs on the F0 buffers
// and returns C through DDR, not on the wire.
static grx_status uart_batch(grx_transport *t, uint32_t prec, uint32_t m,
                              uint32_t n, uint32_t k, uint32_t count)
{
    grx_uart *u = (grx_uart *)t;
    uint32_t deadline = grx_npu_now_ms() + u->timeout_ms;
    uint8_t cmd[7], reply;
    grx_status st;

    if (prec > 0xFFu || m > 0xFFu || n > 0xFFu || count > 0xFFu ||
        k > 0xFFFFu)
        return GRX_E_ARG;

    cmd[0] = 'Q';
    cmd[1] = (uint8_t)prec;
    cmd[2] = (uint8_t)m;
    cmd[3] = (uint8_t)n;
    cmd[4] = (uint8_t)(k & 0xFFu);
    cmd[5] = (uint8_t)(k >> 8);
    cmd[6] = (uint8_t)count;

    if ((st = write_exact(u, cmd, sizeof cmd, deadline)) != GRX_OK)
        return st;
    if ((st = read_exact(u, &reply, 1, deadline)) != GRX_OK)
        return st;

    if (reply == 'A')
        return GRX_OK;
    // 'Q' has no error string: a bare 'E' is the engine's error.
    return (reply == 'E') ? GRX_E_DEVICE : GRX_E_PROTO;
}

// Nothing is outstanding once 'G' or 'Q' has answered, so a drain is
// satisfied the moment it is asked and there is no timeout to honour.
static grx_status uart_drain(grx_transport *t, uint32_t timeout_ms)
{
    (void)t;
    (void)timeout_ms;
    return GRX_OK;
}

grx_status grx_uart_create(uint32_t baud, grx_transport **out)
{
    grx_uart *u;

    if (!out || !baud_speed(baud))
        return GRX_E_ARG;

    u = (grx_uart *)calloc(1, sizeof *u);
    if (!u)
        return GRX_E_NOMEM;

    u->fd = -1;
    u->baud = baud;
    u->timeout_ms = 2000;

    u->base.name     = "uart";
    u->base.open     = uart_open;
    u->base.close    = uart_close;
    u->base.read32   = uart_read32;
    u->base.write32  = uart_write32;
    u->base.upload   = uart_upload;
    u->base.download = uart_download;
    u->base.gemm     = uart_gemm;
    u->base.batch    = uart_batch;
    u->base.drain    = uart_drain;
    u->base.advance  = NULL;
    u->base.ctx      = NULL;

    *out = &u->base;
    return GRX_OK;
}

void grx_uart_destroy(grx_transport *t)
{
    if (!t)
        return;
    if (t->close)
        t->close(t);
    free(t);
}

void grx_uart_set_timeout(grx_transport *t, uint32_t timeout_ms)
{
    grx_uart *u = (grx_uart *)t;

    if (u)
        u->timeout_ms = timeout_ms;
}
