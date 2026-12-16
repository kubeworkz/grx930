// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Gridworkz
// -----------------------------------------------------------------------------
// uart_fw_sim.c -- the simulated firmware behind tests/test_u1_uart.c.
//
// The child owns the pty master and runs the command loop; the parent is the
// driver, on the slave.  Everything the firmware decides is decided with the
// same header the firmware includes: grx_bulk_readable/writable for the
// window, grx_crc16_frame for the CRC, GRX_BULK_ERR_* for the codes.  A test
// that passes here is a statement about the wire protocol, not about this
// file's private idea of it.
//
// Reads poll first, so the child does not depend on VMIN: the parent sets the
// tty's termios too, and a blocking read with VMIN=0 would otherwise return 0
// on an empty queue and look like a hang-up.
// -----------------------------------------------------------------------------

#define _XOPEN_SOURCE 700

#include "uart_fw_sim.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

#include "grx_bulk.h"

#define FW_DDR_SIZE 65536u

// The build the descriptor reports (sw/firmware/uart_gemm_test.c: GEMM_MAX_*).
#define FW_MAX_M 8u
#define FW_MAX_N 12u
#define FW_MAX_K 16u

// The 'Q' feed buffers (sw/firmware/uart_gemm_test.c).  The GEMM command's
// fixed A/B/C bases are in uart_fw_sim.h, so U5 checks the descriptor
// against the same values this file computes on.
#define FW_F0_A   0x8000u
#define FW_F0_B   0xC000u
#define FW_F0_C   0xC800u

// STATUS bits (c930_npu_csr.sv).  DONE is a latch, ERROR sticks until the
// next START, which is why the page's word 3 is a snapshot, not a poll.
#define FW_STATUS_DONE  0x2u
#define FW_STATUS_ERROR 0x4u

static uint32_t fw_ddr[FW_DDR_SIZE / 4u];
static uart_fw_stats fw_stats;
static uint32_t fw_seq, fw_ops, fw_irq, fw_status;

static uint8_t *ddr(void)
{
    return (uint8_t *)(void *)fw_ddr;
}

// ---- Blocking byte I/O, poll-based -----------------------------------------

static int rd(int fd, void *buf, size_t len)
{
    uint8_t *p = (uint8_t *)buf;
    size_t got = 0;

    while (got < len) {
        struct pollfd pfd;
        int r = 0;

        pfd.fd = fd;
        pfd.events = POLLIN;
        pfd.revents = 0;

        do {
            r = poll(&pfd, 1, -1);
        } while (r < 0 && errno == EINTR);

        if (r <= 0)
            return 0;

        ssize_t n = read(fd, p + got, len - got);
        if (n > 0) {
            got += (size_t)n;
            continue;
        }
        if (n < 0 && errno == EINTR)
            continue;
        return 0;   // 0 or EIO: the host closed its end
    }
    return 1;
}

static int wr(int fd, const void *buf, size_t len)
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
        return 0;
    }
    return 1;
}

static int rd_u32(int fd, uint32_t *v)
{
    uint8_t b[4];
    int i;

    if (!rd(fd, b, sizeof b))
        return 0;
    *v = 0;
    for (i = 0; i < 4; i++)
        *v |= (uint32_t)b[i] << (8 * i);
    return 1;
}

static int rd_u16(int fd, uint16_t *v)
{
    uint8_t b[2];

    if (!rd(fd, b, sizeof b))
        return 0;
    *v = (uint16_t)(b[0] | ((uint16_t)b[1] << 8));
    return 1;
}

static int wr_u16(int fd, uint16_t v)
{
    uint8_t b[2];

    b[0] = (uint8_t)(v & 0xFFu);
    b[1] = (uint8_t)(v >> 8);
    return wr(fd, b, sizeof b);
}

// ---- The firmware's replies ------------------------------------------------

static void fw_error(int fd, uint8_t code)
{
    char msg[16];
    int n;

    fw_stats.refusals++;
    n = snprintf(msg, sizeof msg, "ERR_BULK%02XE", (unsigned)code);
    if (n > 0)
        (void)wr(fd, msg, (size_t)(n > 11 ? 11 : n));
}

// The firmware's default branch is "ERR_UNKNOWN_CMD" + hex + 'E'.
static void fw_unknown(int fd, uint8_t cmd)
{
    char msg[32];
    int n;

    fw_stats.unknown++;
    n = snprintf(msg, sizeof msg, "ERR_UNKNOWN_CMD%02XE", (unsigned)cmd);
    if (n > 0)
        (void)wr(fd, msg, (size_t)n);
}

// ---- The descriptor page ---------------------------------------------------

static void fw_descriptor(void)
{
    // The descriptor lives at GRX_DESC_ADDR in DDR, not at byte 0: word
    // indices are offsets into that page.
    uint32_t *d = fw_ddr + GRX_DESC_ADDR / 4u;

    d[GRX_DESC_W_MAGIC]    = GRX_DESC_MAGIC;
    d[GRX_DESC_W_VERSION]  = GRX_DESC_VERSION;
    d[GRX_DESC_W_PROTO]    = GRX_BULK_PROTO_VERSION;
    d[GRX_DESC_W_MAX_M]    = FW_MAX_M;
    d[GRX_DESC_W_MAX_N]    = FW_MAX_N;
    d[GRX_DESC_W_MAX_K]    = FW_MAX_K;
    d[GRX_DESC_W_QUEUE]    = 4u;              // QUEUE_MAX at 0x3C
    d[GRX_DESC_W_DDR]      = FW_DDR_SIZE;
    d[GRX_DESC_W_CHUNK]    = GRX_BULK_CHUNK;
    d[GRX_DESC_W_START]    = GRX_BULK_START;
    d[GRX_DESC_W_END]      = GRX_BULK_END;
    d[GRX_DESC_W_COMP]     = GRX_COMP_ADDR;
    d[GRX_DESC_W_COMPVER]  = GRX_COMP_VERSION;
    d[GRX_DESC_W_FLAGS]    = GRX_DESC_FLAG_IRQ | GRX_DESC_FLAG_COMP_PAGE |
                              GRX_DESC_FLAG_TILE_LIMITS;
    d[GRX_DESC_W_A]        = FW_GEMM_A;
    d[GRX_DESC_W_B]        = FW_GEMM_B;
    d[GRX_DESC_W_C]        = FW_GEMM_C;
}

// ---- Completion page (G4) --------------------------------------------------

static void fw_publish(void)
{
    uint32_t *p = fw_ddr + GRX_COMP_ADDR / 4u;

    p[GRX_COMP_W_MAGIC]   = GRX_COMP_MAGIC;
    p[GRX_COMP_W_VERSION] = GRX_COMP_VERSION;
    p[GRX_COMP_W_SEQ]     = fw_seq;
    p[GRX_COMP_W_STATUS]  = fw_status;
    p[GRX_COMP_W_OPS]     = fw_ops;
    p[GRX_COMP_W_CYCLE]   = fw_irq * 4u;
    p[GRX_COMP_W_STALL]   = 0u;
    p[GRX_COMP_W_QUEUE]   = 0u;
    p[GRX_COMP_W_IRQ]     = fw_irq;
    p[GRX_COMP_W_SPUR]    = 0u;
}

// One completed command appends its counters before the ACK, so a host that
// has the ACK has a whole record (G4).
static void fw_complete(uint32_t m, uint32_t n, uint32_t k, uint32_t count)
{
    fw_seq += count;
    fw_ops += m * n * k * count;
    fw_irq += count;
    fw_status = FW_STATUS_DONE;
    fw_publish();
}

// C = A x B, int8 row-major into the DDR model: A is M*K at a_addr, B is
// K*N at b_addr and C is M*N int32 at c_addr, the layout the NPU DMA
// expects (c930_npu_core.sv).  Returns 0 if a buffer leaves DDR, which is
// what the hardware would fault on.
static int gemm_compute(uint32_t m, uint32_t n, uint32_t k,
                         uint32_t a_addr, uint32_t b_addr, uint32_t c_addr)
{
    const uint8_t *mem = ddr();
    int32_t *out = (int32_t *)(void *)(fw_ddr + c_addr / 4u);
    uint32_t r, c;

    if (a_addr < GRX_BULK_START || (uint64_t)a_addr + (uint64_t)m * k > FW_DDR_SIZE)
        return 0;
    if (b_addr < GRX_BULK_START || (uint64_t)b_addr + (uint64_t)k * n > FW_DDR_SIZE)
        return 0;
    if (c_addr < GRX_BULK_START || (uint64_t)c_addr + (uint64_t)m * n * 4u > FW_DDR_SIZE)
        return 0;

    for (r = 0; r < m; r++) {
        for (c = 0; c < n; c++) {
            int32_t acc = 0;
            uint32_t i;

            for (i = 0; i < k; i++)
                acc += (int32_t)(int8_t)mem[a_addr + r * k + i] *
                       (int32_t)(int8_t)mem[b_addr + i * n + c];
            out[r * n + c] = acc;
        }
    }
    return 1;
}

// ---- The command loop ------------------------------------------------------

static void fw_run(int fd, uart_fw_mode mode)
{
    int fault_used = 0;

    fw_descriptor();
    fw_publish();

    for (;;) {
        uint8_t cmd;
        uint32_t addr, len;
        uint8_t *mem = ddr();

        if (!rd(fd, &cmd, 1))
            return;

        if (cmd == 'G') {
            uint8_t prec, m, n, k;

            if (!rd(fd, &prec, 1) || !rd(fd, &m, 1) ||
                !rd(fd, &n, 1) || !rd(fd, &k, 1))
                return;
            // A dim the firmware refuses is answered with "ERR_DIM" + 'E'
            // and nothing else: handle_gemm returns before it publishes,
            // so seq, STATUS and C are as they were.
            if (m < 1u || m > FW_MAX_M || n < 1u || n > FW_MAX_N ||
                k < 1u || k > FW_MAX_K) {
                (void)wr(fd, "ERR_DIM", 7);
                (void)wr(fd, "E", 1);
                continue;
            }
            // A buffer outside DDR, or the injected one-shot, means the
            // GEMM cannot complete: latch ERROR, publish, and reply with
            // the bare 'E' that handle_gemm sends after a failed
            // completion.  The injected fault fires before the compute,
            // so C is left as it was.
            int fail = !fault_used && mode == UART_FW_FAULT_GEMM;
            if (fail)
                fault_used = 1;
            if (fail ||
                !gemm_compute(m, n, k, FW_GEMM_A, FW_GEMM_B, FW_GEMM_C)) {
                fw_status = FW_STATUS_ERROR;
                fw_publish();
                (void)wr(fd, "E", 1);
                continue;
            }

            fw_complete(m, n, k, 1u);

            // Stream C, then ACK: the host reads M*N*4 bytes and then 'A'.
            if (!wr(fd, ddr() + FW_GEMM_C, m * n * 4u))
                return;
            if (!wr(fd, "A", 1))
                return;
            continue;
        }

        if (cmd == 'Q') {
            uint8_t prec, m, n, klo, khi, count, i;
            uint32_t kk;
            int ok;

            if (!rd(fd, &prec, 1) || !rd(fd, &m, 1) || !rd(fd, &n, 1) ||
                !rd(fd, &klo, 1) || !rd(fd, &khi, 1) || !rd(fd, &count, 1))
                return;
            kk = (uint32_t)klo | ((uint32_t)khi << 8);

            // A batch this build cannot take is refused before the FIFO,
            // as sw/firmware/uart_gemm_test.c refuses it: count 0 ('A' for
            // zero commands cannot be told from a completed batch) or a
            // dimension past the descriptor's limits.  Nothing dispatches,
            // so seq, STATUS and C stay as they were -- unlike a command
            // the engine refused, which latches STATUS.ERROR.
            ok = count >= 1u &&
                 (m >= 1u && m <= FW_MAX_M && n >= 1u && n <= FW_MAX_N &&
                  kk >= 1u && kk <= FW_MAX_K);
            for (i = 0; ok && i < count; i++)
                ok = gemm_compute(m, n, kk, FW_F0_A, FW_F0_B, FW_F0_C);

            if (!ok) {
                (void)wr(fd, "E", 1);
                continue;
            }

            if (count > 0u)
                fw_complete(m, n, kk, count);
            if (!wr(fd, "A", 1))
                return;
            continue;
        }

        if (cmd != 'U' && cmd != 'D') {
            fw_unknown(fd, cmd);
            continue;
        }
        if (!rd_u32(fd, &addr) || !rd_u32(fd, &len))
            return;

        // The rules the firmware applies before it acknowledges anything.
        if (len == 0u || len > GRX_BULK_CHUNK) {
            fw_error(fd, GRX_BULK_ERR_CHUNK);
            continue;
        }
        if (cmd == 'U' ? !grx_bulk_writable(addr, len)
                       : !grx_bulk_readable(addr, len)) {
            fw_error(fd, GRX_BULK_ERR_RANGE);
            continue;
        }

        // Injected refusals: a firmware built with a narrower window or a
        // smaller chunk, which the host could not know from the wire.
        if (!fault_used && mode == UART_FW_FAULT_RANGE) {
            fault_used = 1;
            fw_error(fd, GRX_BULK_ERR_RANGE);
            continue;
        }
        if (!fault_used && mode == UART_FW_FAULT_CHUNK) {
            fault_used = 1;
            fw_error(fd, GRX_BULK_ERR_CHUNK);
            continue;
        }

        if (cmd == 'U') {
            uint8_t stage[GRX_BULK_CHUNK];
            uint16_t sent;

            if (!wr(fd, "K", 1))
                return;
            if (!rd(fd, stage, len) || !rd_u16(fd, &sent))
                return;
            if (!fault_used && mode == UART_FW_FAULT_CRC) {
                fault_used = 1;
                fw_error(fd, GRX_BULK_ERR_CRC);
                continue;
            }
            if (sent != grx_crc16_frame(addr, len, stage)) {
                fw_error(fd, GRX_BULK_ERR_CRC);
                continue;
            }
            memcpy(mem + addr, stage, len);
            fw_stats.uploads++;
            if (!wr(fd, "A", 1))
                return;
        } else {
            uint16_t crc = grx_crc16_frame(addr, len, mem + addr);

            if (!wr(fd, "K", 1))
                return;
            if (!wr(fd, mem + addr, len))
                return;
            if (!wr_u16(fd, crc))
                return;
            if (!wr(fd, "A", 1))
                return;
            fw_stats.downloads++;
        }
    }
}

// ---- Setup -----------------------------------------------------------------

static void set_raw(int fd)
{
    struct termios tio;

    if (tcgetattr(fd, &tio) != 0)
        return;

    tio.c_iflag &= ~(IGNBRK | BRKINT | PARMRK | ISTRIP | INLCR |
                     IGNCR | ICRNL | IXON);
    tio.c_oflag &= ~OPOST;
    tio.c_lflag &= ~(ECHO | ECHONL | ICANON | ISIG | IEXTEN);
    tio.c_cflag &= ~(CSIZE | PARENB | CSTOPB);
#ifdef CRTSCTS
    tio.c_cflag &= ~CRTSCTS;
#endif
    tio.c_cflag |= CS8 | CLOCAL | CREAD;
    tio.c_cc[VMIN] = 0;
    tio.c_cc[VTIME] = 0;

    (void)tcsetattr(fd, TCSANOW, &tio);
}

int uart_fw_spawn(uart_fw *fw, char *path, size_t path_size, uart_fw_mode mode)
{
    int master, path_pipe[2], stats_pipe[2];
    pid_t pid;
    const char *slave;
    ssize_t n;

    if (!fw || !path || path_size < 2u)
        return -1;
    fw->pid = -1;
    fw->stats = -1;

    master = posix_openpt(O_RDWR | O_NOCTTY);
    if (master < 0)
        return -1;
    if (grantpt(master) != 0 || unlockpt(master) != 0) {
        (void)close(master);
        return -1;
    }

    slave = ptsname(master);
    if (!slave || strlen(slave) + 1u > path_size) {
        (void)close(master);
        return -1;
    }

    if (pipe(path_pipe) != 0) {
        (void)close(master);
        return -1;
    }
    if (pipe(stats_pipe) != 0) {
        (void)close(path_pipe[0]);
        (void)close(path_pipe[1]);
        (void)close(master);
        return -1;
    }

    pid = fork();
    if (pid < 0) {
        (void)close(path_pipe[0]);
        (void)close(path_pipe[1]);
        (void)close(stats_pipe[0]);
        (void)close(stats_pipe[1]);
        (void)close(master);
        return -1;
    }

    if (pid == 0) {
        (void)close(path_pipe[0]);
        (void)close(stats_pipe[0]);

        set_raw(master);

        n = write(path_pipe[1], slave, strlen(slave) + 1u);
        (void)close(path_pipe[1]);
        if (n <= 0) {
            (void)close(stats_pipe[1]);
            _exit(1);
        }

        fw_run(master, mode);

        // Hand the counters back before leaving; the parent reads them after
        // reaping, and a pipe holds this much without a reader.
        n = write(stats_pipe[1], &fw_stats, sizeof fw_stats);
        (void)n;
        (void)close(stats_pipe[1]);
        (void)close(master);
        _exit(0);
    }

    (void)close(path_pipe[1]);
    (void)close(stats_pipe[1]);
    (void)close(master);   // the child holds the master; the parent is the driver

    memset(path, 0, path_size);
    n = read(path_pipe[0], path, path_size - 1u);
    (void)close(path_pipe[0]);

    if (n <= 0) {
        (void)close(stats_pipe[0]);
        (void)kill(pid, SIGKILL);
        (void)waitpid(pid, NULL, 0);
        return -1;
    }

    fw->pid = pid;
    fw->stats = stats_pipe[0];
    return 0;
}

int uart_fw_stop(uart_fw *fw, uart_fw_stats *out)
{
    int status = 0;
    int reaped = 0;
    int i;

    if (!fw)
        return -1;
    if (out)
        memset(out, 0, sizeof *out);

    if (fw->pid > 0) {
        for (i = 0; i < 200; i++) {
            pid_t r = waitpid(fw->pid, &status, WNOHANG);

            if (r == fw->pid) {
                reaped = 1;
                break;
            }
            if (r < 0 && errno != EINTR)
                break;

            struct timespec ts;
            ts.tv_sec = 0;
            ts.tv_nsec = 10 * 1000 * 1000;
            (void)nanosleep(&ts, NULL);
        }
        if (!reaped) {
            (void)kill(fw->pid, SIGKILL);
            (void)waitpid(fw->pid, &status, 0);
        }
    }

    if (fw->stats >= 0) {
        if (out) {
            uint8_t *p = (uint8_t *)out;
            size_t got = 0;

            while (got < sizeof *out) {
                ssize_t n = read(fw->stats, p + got, sizeof *out - got);

                if (n > 0) {
                    got += (size_t)n;
                    continue;
                }
                if (n < 0 && errno == EINTR)
                    continue;
                break;   // 0: the child never wrote (killed), or a short read
            }
        }
        (void)close(fw->stats);
        fw->stats = -1;
    }

    fw->pid = -1;
    return reaped ? status : -1;
}
