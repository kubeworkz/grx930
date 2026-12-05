// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Gridworkz
/**
 * GRX930 UART GEMM Test Firmware
 *
 * Extends the UART echo protocol with an NPU GEMM command.  The host
 * preloads the A and B matrices into DDR (via the testbench preload port at
 * the fixed addresses below), then sends:
 *
 *   'G' prec M N K
 *
 *   prec : precision byte (0 = INT8, see c930_npu_csr.sv PREC)
 *   M    : output rows,     1..8
 *   N    : output cols,     1..12
 *   K    : reduction length,1..16
 *
 * The firmware programs the NPU CSRs, waits for completion, and replies with
 * C = A x B as M*N little-endian INT32 elements followed by an 'A' ACK:
 *
 *   C[0..M*N*4-1] 'A'
 *
 * A is M*K bytes row-major, B is K*N bytes row-major, C is M*N INT32
 * row-major -- the exact layout the NPU DMA expects (c930_npu_core.sv).
 *
 * Fixed DDR buffer addresses (must match the host preload):
 *   A -> 0x9000, B -> 0x9400, C -> 0x9800
 * These live well above the sim firmware (about 2 KB at 0x0; link_sim.ld puts
 * the stack top at 0xF000) and below the 64 KB DDR model.
 *
 * 'Q' prec M N K_lo K_hi count queues `count` identical GEMMs back to back, all
 * on one set of buffers sized for the PTA sweep's shape, then replies 'A' once
 * the batch is done.  It is the feed measurement's command (grxcp
 * pta_program_plan.md, F0) and needs the NPU built at that shape; the host
 * reads C back through the DDR backdoor.  `count` is 1..255 and M/N/K are
 * within GEMM_MAX_M/N/K: a batch this build cannot take is refused before
 * the FIFO with a bare 'E', as handle_gemm refuses its dims, so nothing is
 * dispatched and seq, STATUS and C are unchanged.
 *   A -> 0x8000 (16 KB), B -> 0xC000, C -> 0xC800
 *
 * Bulk DDR access (G3), so a host can place A/B and read C without a
 * backdoor.  Both commands are two-phase, so a rejected header never leaves
 * an unread payload behind:
 *
 *   'U' addr[4] len[4]        -> 'K' | 'E' code
 *       payload[len] crc[2]   -> 'A' | 'E' code
 *
 *   'D' addr[4] len[4]        -> 'K' | 'E' code
 *       payload[len] crc[2] 'A'
 *
 *   addr and len are little-endian; crc is CRC-16/CCITT-FALSE over addr, len
 *   and payload (sw/firmware/grx_bulk.h).  len is 1..256, the address is in
 *   the 0x8000-0xEFFF window, and 'U' refuses the two read-only pages at
 *   0x9C00 (device descriptor) and 0x9E00 (completion page).  An upload writes
 *   nothing unless its CRC matches.  The full specification is
 *   doc/G3_bulk_ddr_upload.md.
 *
 * Completion (G4).  NPU0's o_irq is APLIC source 1.  The handler claims and
 * completes it and publishes a sequence number and a STATUS snapshot into the
 * completion page at 0x9E00; the command path appends the counters before it
 * ACKs.  Nothing here polls STATUS.DONE for completion.  A host reads the page
 * with 'D' (no interrupt line reaches it over UART -- see
 * doc/G4_completion_contract.md).
 *
 * Device descriptor (G3/G4).  At 0x9C00, read with 'D'.  Words 3..5 are this
 * build's MAX_M/MAX_N/MAX_K, so a host takes its limits from the device
 * instead of assuming one SoC's synthesis parameters.
 *
 * Build (sim, Verilator SoC -- core boots at PC=0):
 *   make TARGET=uart_gemm_test ASM_SRCS=start_sim.S \
 *        LDFLAGS="-T link_sim.ld -nostdlib -nostartfiles -static -Wl,--gc-sections"
 */

#include <stdint.h>
#include <stddef.h>

#include "grx_bulk.h"

// ============================================================================
// UART (c930_uart.sv, AXI4-Lite slave at 0x4000_1000)
// ============================================================================
#define UART_BASE       0x40001000ULL

#define UART_TX_REG     (*(volatile uint32_t*)(UART_BASE + 0x00))  // W: TX data
#define UART_RX_REG     (*(volatile uint32_t*)(UART_BASE + 0x04))  // R: RX data
#define UART_STATUS_REG (*(volatile uint32_t*)(UART_BASE + 0x08))  // R: status
#define UART_CTRL_REG   (*(volatile uint32_t*)(UART_BASE + 0x0C))  // R/W: baud divisor

#define UART_TX_FULL    (1 << 0)  // TX FIFO full
#define UART_RX_EMPTY   (1 << 1)  // RX FIFO empty
#define UART_TX_DONE    (1 << 2)  // TX shift register done

#define UART_DIV_115200 53        // 100 MHz -> ~115740 baud

// ============================================================================
// NPU0 CSR (c930_npu_csr.sv at 0x4000_0000, via MMIO bridge)
// ============================================================================
#define NPU0_BASE       0x40000000ULL
#define NPU_CTRL        (*(volatile uint32_t*)(NPU0_BASE + 0x00))  // W: [0] START
#define NPU_STATUS      (*(volatile uint32_t*)(NPU0_BASE + 0x04))  // R: [0] BUSY [1] DONE [2] ERROR
#define NPU_DIM_M       (*(volatile uint32_t*)(NPU0_BASE + 0x08))
#define NPU_DIM_N       (*(volatile uint32_t*)(NPU0_BASE + 0x0c))
#define NPU_DIM_K       (*(volatile uint32_t*)(NPU0_BASE + 0x10))
#define NPU_A_BASE      (*(volatile uint32_t*)(NPU0_BASE + 0x14))
#define NPU_B_BASE      (*(volatile uint32_t*)(NPU0_BASE + 0x18))
#define NPU_C_BASE      (*(volatile uint32_t*)(NPU0_BASE + 0x1c))
#define NPU_PREC        (*(volatile uint32_t*)(NPU0_BASE + 0x20))
#define NPU_CYCLE       (*(volatile uint32_t*)(NPU0_BASE + 0x24))  // R: free-running cycles
#define NPU_OP_COUNT    (*(volatile uint32_t*)(NPU0_BASE + 0x2c))  // R: MAC operations
#define NPU_STALL_COUNT (*(volatile uint32_t*)(NPU0_BASE + 0x30))  // R: stall cycles
#define NPU_QUEUE_STAT  (*(volatile uint32_t*)(NPU0_BASE + 0x38))  // R: [3:0] occupancy [4] full

#define NPU_QUEUE_OCC   0x0F
#define NPU_QUEUE_FULL  0x10

#define NPU_STATUS_BUSY 0x1
#define NPU_STATUS_DONE 0x2
#define NPU_STATUS_ERROR 0x4

#define NPU_CTRL_START  0x1

// ---- GEMM buffer addresses in DDR (host preloads A and B here) ----
#define GEMM_A_ADDR     0x9000
#define GEMM_B_ADDR     0x9400
#define GEMM_C_ADDR     0x9800

// ---- Hardware limits (c930_soc_top.sv defaults) ----
// Override at compile time for a SoC built with other MAX_M/N/K (the F0 feed
// build is MAX_M=64).  These are published in the descriptor (words 3..5) and
// are the values every host must take its limits from -- hardcoding one SoC's
// numbers in a driver is wrong by construction.
#ifndef GEMM_MAX_M
#define GEMM_MAX_M      8
#endif
#ifndef GEMM_MAX_N
#define GEMM_MAX_N      12
#endif
#ifndef GEMM_MAX_K
#define GEMM_MAX_K      16
#endif

// ---- 'Q' (feed measurement) buffers, sized for M=64 N=8 K=256 ----
#define F0_A_ADDR       0x8000
#define F0_B_ADDR       0xC000
#define F0_C_ADDR       0xC800

// ============================================================================
// UART driver
// ============================================================================
void uart_init(void) {
    UART_CTRL_REG = UART_DIV_115200;
}

void uart_write_char(uint8_t c) {
    while (UART_STATUS_REG & UART_TX_FULL);
    UART_TX_REG = c;
}

uint8_t uart_read_char(void) {
    while (UART_STATUS_REG & UART_RX_EMPTY);
    return (uint8_t)(UART_RX_REG & 0xFF);
}

int uart_rx_available(void) {
    return !(UART_STATUS_REG & UART_RX_EMPTY);
}

void uart_write_string(const char* str) {
    while (*str) {
        uart_write_char(*str++);
    }
}

void uart_write_hex8(uint8_t val) {
    const char hex[] = "0123456789ABCDEF";
    uart_write_char(hex[(val >> 4) & 0x0F]);
    uart_write_char(hex[val & 0x0F]);
}

// ============================================================================
// G4 - completion IRQ contract
// ----------------------------------------------------------------------------
// NPU0's o_irq is APLIC source 1 (rising edge, priority 3).  The handler
// claims and completes the source and publishes seq and STATUS into the
// completion page.  The command path appends the counters and only then ACKs,
// so a host that has the ACK has a whole record.  STATUS.DONE is *not* the
// completion signal: it is a latch cleared only by the next START, so it
// cannot identify which command finished (c930_npu_csr.sv header).
// ============================================================================
#define APLIC_BASE        0x40004000ULL
#define APLIC_PRIO_1      (*(volatile uint32_t *)(APLIC_BASE + 0x00))
#define APLIC_ENABLE_M    (*(volatile uint32_t *)(APLIC_BASE + 0x0C))
#define APLIC_THRESHOLD   (*(volatile uint32_t *)(APLIC_BASE + 0x10))
#define APLIC_CLAIM       (*(volatile uint32_t *)(APLIC_BASE + 0x14))
#define APLIC_SOURCECFG_1 (*(volatile uint32_t *)(APLIC_BASE + 0x18))

static volatile uint32_t *const comp_page =
    (volatile uint32_t *)(uintptr_t)GRX_COMP_ADDR;

// Compiled as one asm blob: a C epilogue would land after the mret and the
// interrupted context's ret would re-enter it (sw/npu_test.c, trap test).
__attribute__((noinline, aligned(4), used))
static void npu_irq_handler(void)
{
    asm volatile(
        "addi sp, sp, -32\n\t"
        "sd   ra, 24(sp)\n\t"
        "sd   t0, 16(sp)\n\t"
        "sd   t1,  8(sp)\n\t"
        "sd   t2,  0(sp)\n\t"
        "li   t0, 0x40004000\n\t"
        "lw   t1, 0x14(t0)\n\t"      /* claim the highest-priority source */
        "sw   t1, 0x14(t0)\n\t"      /* complete it */
        "li   t2, 1\n\t"
        "bne  t1, t2, 9f\n\t"        /* source 1 is NPU0 completion */
        "li   t0, 0x9E00\n\t"
        "lw   t1, 8(t0)\n\t"         /* seq */
        "addi t1, t1, 1\n\t"
        "sw   t1, 8(t0)\n\t"
        "li   t2, 0x40000000\n\t"
        "lw   t1, 4(t2)\n\t"         /* STATUS snapshot */
        "li   t2, 0x9E00\n\t"
        "sw   t1, 12(t2)\n\t"
        "j    8f\n\t"
        "9:\n\t"
        "li   t0, 0x9E00\n\t"
        "lw   t1, 36(t0)\n\t"        /* spurious claims */
        "addi t1, t1, 1\n\t"
        "sw   t1, 36(t0)\n\t"
        "8:\n\t"
        "ld   t2,  0(sp)\n\t"
        "ld   t1,  8(sp)\n\t"
        "ld   t0, 16(sp)\n\t"
        "ld   ra, 24(sp)\n\t"
        "addi sp, sp, 32\n\t"
        ".word 0x30200073\n\t"       /* mret */
        ::: "memory");
}

static void npu_irq_init(void)
{
    // The CSRs are written as raw encodings: the firmware is built for
    // rv64imac, whose -march string has no Zicsr.
    register unsigned long long t0 asm("t0");

    APLIC_PRIO_1      = 3;
    APLIC_SOURCECFG_1 = 2;      // rising edge: o_irq is a one-cycle pulse
    APLIC_THRESHOLD   = 0;
    APLIC_ENABLE_M    = 0x2;    // source 1 (NPU0) only; UART stays polled

    t0 = (unsigned long long)(uintptr_t)npu_irq_handler;
    asm volatile(".word 0x30529073" :: "r"(t0));   // csrrw x0, mtvec, t0
    t0 = 0x800ULL;                                  // mie.MEIE
    asm volatile(".word 0x3042A073" :: "r"(t0));   // csrrs x0, mie, t0
    t0 = 0x8ULL;                                    // mstatus.MIE
    asm volatile(".word 0x3002A073" :: "r"(t0));   // csrrs x0, mstatus, t0
    // Slip buffer: this core can capture mepc a couple of instructions ahead
    // of the MIE write (sw/npu_test.c and sw/gen_aplic_test.py both do this).
    asm volatile("nop; nop; nop; nop" ::: "memory");
}

static void completion_page_init(void)
{
    for (uint32_t i = 0; i < GRX_COMP_WORDS; i++) comp_page[i] = 0;
    comp_page[GRX_COMP_W_MAGIC]   = GRX_COMP_MAGIC;
    comp_page[GRX_COMP_W_VERSION] = GRX_COMP_VERSION;
}

static uint32_t completion_seq(void)
{
    return comp_page[GRX_COMP_W_SEQ];
}

// Wait for `count` completions since `start`, which the caller samples BEFORE
// it issues START: a short GEMM can finish while the START store is still in
// flight, and sampling afterwards would wait for a completion that already
// happened.  A refused START never completes, so ERROR with an empty queue and
// an idle engine ends the wait instead of hanging it.
static int wait_completions(uint32_t start, uint32_t count)
{
    while ((uint32_t)(completion_seq() - start) < count) {
        if ((NPU_STATUS & NPU_STATUS_ERROR) &&
            !(NPU_QUEUE_STAT & NPU_QUEUE_OCC) &&
            !(NPU_STATUS & NPU_STATUS_BUSY))
            return -1;
    }
    return 0;
}

// The counter half of the record; the ISR wrote seq and STATUS.
static void publish_completion(void)
{
    comp_page[GRX_COMP_W_OPS]   = NPU_OP_COUNT;
    comp_page[GRX_COMP_W_CYCLE] = NPU_CYCLE;
    comp_page[GRX_COMP_W_STALL] = NPU_STALL_COUNT;
    comp_page[GRX_COMP_W_QUEUE] = NPU_QUEUE_STAT;
    comp_page[GRX_COMP_W_IRQ]   = completion_seq();
}

static void publish_descriptor(void)
{
    volatile uint32_t *d = (volatile uint32_t *)(uintptr_t)GRX_DESC_ADDR;
    d[GRX_DESC_W_MAGIC]    = GRX_DESC_MAGIC;
    d[GRX_DESC_W_VERSION]  = GRX_DESC_VERSION;
    d[GRX_DESC_W_PROTO]    = GRX_BULK_PROTO_VERSION;
    d[GRX_DESC_W_MAX_M]    = GEMM_MAX_M;
    d[GRX_DESC_W_MAX_N]    = GEMM_MAX_N;
    d[GRX_DESC_W_MAX_K]    = GEMM_MAX_K;
    d[GRX_DESC_W_QUEUE]    = 4;            // QUEUE_MAX at 0x3C
    d[GRX_DESC_W_DDR]      = 65536;
    d[GRX_DESC_W_CHUNK]    = GRX_BULK_CHUNK;
    d[GRX_DESC_W_START]    = GRX_BULK_START;
    d[GRX_DESC_W_END]      = GRX_BULK_END;
    d[GRX_DESC_W_COMP]     = GRX_COMP_ADDR;
    d[GRX_DESC_W_COMPVER]  = GRX_COMP_VERSION;
    d[GRX_DESC_W_FLAGS]    = GRX_DESC_FLAG_IRQ | GRX_DESC_FLAG_COMP_PAGE |
                             GRX_DESC_FLAG_TILE_LIMITS;
    d[GRX_DESC_W_A]        = GEMM_A_ADDR;
    d[GRX_DESC_W_B]        = GEMM_B_ADDR;
    d[GRX_DESC_W_C]        = GEMM_C_ADDR;
    for (uint32_t i = 17; i < GRX_DESC_WORDS; i++) d[i] = 0;
}

// ============================================================================
// G3 - bulk DDR access
// ============================================================================
static uint8_t bulk_stage[GRX_BULK_CHUNK];

static uint32_t read_u32_le(void)
{
    uint32_t v = 0;
    for (int i = 0; i < 4; i++) v |= (uint32_t)uart_read_char() << (8 * i);
    return v;
}

static uint16_t read_u16_le(void)
{
    uint16_t v = (uint16_t)uart_read_char();
    v |= (uint16_t)((uint16_t)uart_read_char() << 8);
    return v;
}

static void bulk_error(uint8_t code)
{
    uart_write_string("ERR_BULK");
    uart_write_hex8(code);
    uart_write_char('E');
}

// 'U' addr[4] len[4] -> 'K' -> payload[len] crc[2] -> 'A' | 'E'.
// Nothing is written to DDR unless the CRC matches, so a corrupted chunk leaves
// the previous contents in place.
void handle_upload(void)
{
    uint32_t addr = read_u32_le();
    uint32_t len  = read_u32_le();

    if (len == 0 || len > GRX_BULK_CHUNK) { bulk_error(GRX_BULK_ERR_CHUNK); return; }
    if (!grx_bulk_writable(addr, len))    { bulk_error(GRX_BULK_ERR_RANGE); return; }
    uart_write_char('K');

    for (uint32_t i = 0; i < len; i++)
        bulk_stage[i] = uart_read_char();
    uint16_t sent = read_u16_le();
    if (sent != grx_crc16_frame(addr, len, bulk_stage)) {
        bulk_error(GRX_BULK_ERR_CRC);
        return;
    }

    for (uint32_t i = 0; i < len; i++)
        *(volatile uint8_t *)(uintptr_t)(addr + i) = bulk_stage[i];
    uart_write_char('A');
}

// 'D' addr[4] len[4] -> 'K' -> payload[len] crc[2] 'A' | 'E'.
void handle_download(void)
{
    uint32_t addr = read_u32_le();
    uint32_t len  = read_u32_le();

    if (len == 0 || len > GRX_BULK_CHUNK) { bulk_error(GRX_BULK_ERR_CHUNK); return; }
    if (!grx_bulk_readable(addr, len))    { bulk_error(GRX_BULK_ERR_RANGE); return; }
    uart_write_char('K');

    uint16_t crc = GRX_CRC16_INIT;
    for (int i = 0; i < 4; i++) crc = grx_crc16_update(crc, (uint8_t)(addr >> (8 * i)));
    for (int i = 0; i < 4; i++) crc = grx_crc16_update(crc, (uint8_t)(len  >> (8 * i)));
    for (uint32_t i = 0; i < len; i++) {
        uint8_t b = *(volatile uint8_t *)(uintptr_t)(addr + i);
        crc = grx_crc16_update(crc, b);
        uart_write_char(b);
    }
    uart_write_char((uint8_t)(crc & 0xFF));
    uart_write_char((uint8_t)(crc >> 8));
    uart_write_char('A');
}

// ============================================================================
// NPU GEMM
// ============================================================================

// Queue `count` identical GEMMs on the F0 buffers back to back, wait for the
// whole batch, then ACK 'A' ('E' if the engine flagged an error).  K takes two
// bytes, because 256 does not fit one.  Completion follows c930_npu_csr.sv's
// batch contract -- queue occupancy 0 AND BUSY 0 -- since DONE-then-BUSY
// polling can end inside a dispatch bubble.
void handle_queue(void) {
    uint8_t  prec  = uart_read_char();
    uint8_t  m     = uart_read_char();
    uint8_t  n     = uart_read_char();
    uint8_t  k_lo  = uart_read_char();
    uint8_t  k_hi  = uart_read_char();
    uint8_t  count = uart_read_char();
    uint32_t k     = (uint32_t)k_lo | ((uint32_t)k_hi << 8);

    // A batch this build cannot take is refused here, before the FIFO, with
    // the bare 'E' the engine sends.  count 0 would otherwise ACK 'A' for
    // zero commands, which a host cannot tell from a completed batch, and a
    // dimension past the descriptor's limits is a shape no 'G' accepts either
    // (handle_gemm refuses those with ERR_DIM).  Nothing dispatches, so seq,
    // STATUS and C are as they were.
    if (count == 0 ||
        m < 1 || m > GEMM_MAX_M ||
        n < 1 || n > GEMM_MAX_N ||
        k < 1 || k > GEMM_MAX_K) {
        uart_write_char('E');
        return;
    }

    uint32_t seq0 = completion_seq();
    for (uint8_t i = 0; i < count; i++) {
        // A START against a full FIFO is silently dropped.
        while (NPU_QUEUE_STAT & NPU_QUEUE_FULL);
        NPU_DIM_M  = m;
        NPU_DIM_N  = n;
        NPU_DIM_K  = k;
        NPU_A_BASE = F0_A_ADDR;
        NPU_B_BASE = F0_B_ADDR;
        NPU_C_BASE = F0_C_ADDR;
        NPU_PREC   = prec;
        NPU_CTRL   = NPU_CTRL_START;
    }
    int rc = wait_completions(seq0, count);
    publish_completion();
    uart_write_char(rc == 0 ? 'A' : 'E');
}

// Run one GEMM on preloaded A/B buffers.  Returns 0 on success, -1 on bad
// dims (replies with an error string).  On success replies with C bytes
// followed by 'A'.
void handle_gemm(void) {
    uint8_t prec = uart_read_char();
    uint8_t m    = uart_read_char();
    uint8_t n    = uart_read_char();
    uint8_t k    = uart_read_char();

    if (m < 1 || m > GEMM_MAX_M ||
        n < 1 || n > GEMM_MAX_N ||
        k < 1 || k > GEMM_MAX_K) {
        uart_write_string("ERR_DIM");
        uart_write_char('E');
        return;
    }

    // Program the CSRs.  A/B/C bases are the fixed preloaded DDR addresses.
    NPU_DIM_M  = m;
    NPU_DIM_N  = n;
    NPU_DIM_K  = k;
    NPU_A_BASE = GEMM_A_ADDR;
    NPU_B_BASE = GEMM_B_ADDR;
    NPU_C_BASE = GEMM_C_ADDR;
    NPU_PREC   = prec;

    // Sample before submission: see wait_completions().
    uint32_t seq0 = completion_seq();

    // START snapshots the CSRs into the queue and clears DONE/ERROR.
    NPU_CTRL = NPU_CTRL_START;

    // Completion is the IRQ (G4), not a DONE poll: DONE is a latch cleared only
    // by the next START, so it cannot say which command finished.
    if (wait_completions(seq0, 1) != 0) {
        publish_completion();
        uart_write_char('E');
        return;
    }
    publish_completion();

    // Stream C = M*N little-endian INT32 elements, then ACK.
    uint32_t total = (uint32_t)m * n * 4;
    uint8_t *c = (uint8_t *)(uintptr_t)GEMM_C_ADDR;
    for (uint32_t i = 0; i < total; i++) {
        uart_write_char(c[i]);
    }
    uart_write_char('A');
}

// ============================================================================
// Command processor
// ============================================================================
#define CMD_ECHO     'E'
#define CMD_GEMM     'G'
#define CMD_PING     'P'
#define CMD_QUEUE    'Q'
#define CMD_DOWNLOAD 'D'
#define CMD_UPLOAD   'U'
#define CMD_VERSION  'V'

// Echo back received data + 'A' -- same as the echo firmware, so the shared
// testbench's ECHO test holds for this firmware too.
void handle_echo(void) {
    uint8_t len = uart_read_char();
    uint8_t buf[255];
    for (uint8_t i = 0; i < len; i++) {
        buf[i] = uart_read_char();
    }
    for (uint8_t i = 0; i < len; i++) {
        uart_write_char(buf[i]);
    }
    uart_write_char('A');
}

void handle_ping(void) {
    uart_write_string("PONG");
    uart_write_char('A');
}

void handle_version(void) {
    // Keep the echo firmware's reply so the shared testbench expectations
    // hold (this firmware is a superset of the echo protocol).
    uart_write_string("GRX930_ECHO_V1");
    uart_write_char('A');
}

void process_command(void) {
    uint8_t cmd = uart_read_char();

    switch (cmd) {
        case CMD_ECHO:
            handle_echo();
            break;

        case CMD_GEMM:
            handle_gemm();
            break;

        case CMD_PING:
            handle_ping();
            break;

        case CMD_QUEUE:
            handle_queue();
            break;

        case CMD_UPLOAD:
            handle_upload();
            break;

        case CMD_DOWNLOAD:
            handle_download();
            break;

        case CMD_VERSION:
            handle_version();
            break;

        default:
            uart_write_string("ERR_UNKNOWN_CMD");
            uart_write_hex8(cmd);
            uart_write_char('E');
            break;
    }
}

// ============================================================================
// Startup
// ============================================================================
extern uint32_t _bss_start;
extern uint32_t _bss_end;

void startup_c(void) {
    // Clear BSS
    uint32_t* bss = &_bss_start;
    uint32_t* bss_end = &_bss_end;
    while (bss < bss_end) {
        *bss++ = 0;
    }

    // Initialize UART (115200 baud)
    uart_init();

    // G3/G4: the pages a host reads instead of guessing, and the IRQ that makes
    // completion an event rather than a STATUS.DONE poll.
    publish_descriptor();
    completion_page_init();
    npu_irq_init();

    // Announce boot -- same banner as the echo firmware so the shared
    // testbench's banner drain stays byte-exact.
    uart_write_string("\r\n=== GRX930 UART Echo Test ===\r\n");
    uart_write_string("Ready. Waiting for commands...\r\n");

    // Main loop
    while (1) {
        if (uart_rx_available()) {
            process_command();
        }
    }
}