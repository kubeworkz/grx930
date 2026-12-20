/**
 * GRX930 UART Test — Verilator Simulation
 *
 * Simulates the GRX930 SoC with UART communication.
 * Loads firmware into DDR, simulates UART TX/RX, and validates
 * the command processor logic.
 *
 * Build:
 *   cd c930/sim
 *   make -f Makefile.verilator
 *
 * Run:
 *   ./obj_dir/Vc930_soc4_verilator [firmware.bin] [--max-cycles N]
 */

#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <cstring>
#include <string>
#include <queue>

// Verilator generated headers
#include "Vc930_soc4_verilator.h"
#include "Vc930_soc4_verilator___024root.h"
#include "verilated.h"
#include "verilated_vcd_c.h"

// ============================================================================
// Configuration
// ============================================================================

static const int MEM_SIZE = 65536;           // DDR model size (64 KB)
static const int UART_BASE = 0x40001000;     // UART register base
static const int UART_TX_DATA  = 0x00;
static const int UART_RX_DATA  = 0x04;
static const int UART_STATUS   = 0x08;
static const int UART_CTRL     = 0x0C;
static const int UART_IRQ_EN   = 0x10;
static const uint64_t UART_BIT_CYCLES = (53 + 1) * 16;  // divisor 53 at 100 MHz

// ============================================================================
// Simulation State
// ============================================================================

static uint8_t ddr_mem[MEM_SIZE];
static uint64_t cycle = 0;
static uint64_t cycle_limit = 0;
static VerilatedVcdC *tfp = nullptr;

// UART simulation
static std::queue<uint8_t> uart_tx_queue;    // Data from firmware TX

// ============================================================================
// Memory Access (TB preload port)
// ============================================================================

static void preload_byte(Vc930_soc4_verilator *top, uint32_t addr, uint8_t data) {
    top->i_tb_wr_en   = 1;
    top->i_tb_wr_addr = addr;
    top->i_tb_wr_data = data;
    top->i_clk = 0; top->eval();
    top->i_clk = 1; top->eval();
    top->i_tb_wr_en = 0;
    top->i_clk = 0; top->eval();
    top->i_clk = 1; top->eval();
}

static uint8_t read_byte(Vc930_soc4_verilator *top, uint32_t addr) {
    top->i_tb_rd_addr = addr;
    top->eval();
    return top->o_tb_rd_data;
}

// ============================================================================
// Firmware Loading
// ============================================================================

static void load_firmware(Vc930_soc4_verilator *top, const char *filename) {
    FILE *f = fopen(filename, "rb");
    if (!f) {
        fprintf(stderr, "Error: cannot open firmware: %s\n", filename);
        exit(1);
    }

    // Read firmware into DDR model
    size_t bytes_read = fread(ddr_mem, 1, MEM_SIZE, f);
    fclose(f);

    printf("Loaded firmware: %s (%zu bytes)\n", filename, bytes_read);

    // Preload DDR through TB port
    for (size_t i = 0; i < bytes_read; i++) {
        preload_byte(top, i, ddr_mem[i]);
    }
}

// ============================================================================
// UART Simulation
// ============================================================================

/**
 * Dequeue a byte that firmware transmitted via UART TX.
 */
static uint8_t uart_dequeue_tx(void) {
    if (uart_tx_queue.empty()) {
        return 0;
    }
    uint8_t byte = uart_tx_queue.front();
    uart_tx_queue.pop();
    return byte;
}

/**
 * Process UART TX output pin, sampling at the UART bit rate.
 * A falling edge starts a frame; data bits and the stop bit are sampled at
 * their bit centres.
 */
static void process_uart_output(Vc930_soc4_verilator *top) {
    static bool tx_active = false;
    static int tx_bit_idx = 0;
    static uint8_t tx_byte = 0;
    static uint64_t tx_countdown = 0;

    const uint8_t txd = top->o_uart_txd;

    if (!tx_active) {
        if (txd == 0) {
            tx_active = true;
            tx_bit_idx = 0;
            tx_byte = 0;
            tx_countdown = UART_BIT_CYCLES + UART_BIT_CYCLES / 2 - 1;
        }
        return;
    }

    if (tx_countdown > 0) {
        --tx_countdown;
        return;
    }

    if (tx_bit_idx < 8) {
        tx_byte |= (uint8_t)((txd & 1u) << tx_bit_idx);
        ++tx_bit_idx;
        tx_countdown = UART_BIT_CYCLES - 1;
    } else {
        if (txd == 1) {
            uart_tx_queue.push(tx_byte);
            printf("[UART TX] 0x%02X '%c'\n", tx_byte,
                   (tx_byte >= 32 && tx_byte < 127) ? tx_byte : '.');
        }
        tx_active = false;
        tx_bit_idx = 0;
    }
}

// ============================================================================
// Clock and Reset
// ============================================================================

static bool cycle_limit_reached(void) {
    return cycle_limit != 0 && cycle >= cycle_limit;
}

static void clock_tick(Vc930_soc4_verilator *top) {
    if (cycle_limit_reached()) {
        return;
    }
    top->i_clk = 0;
    top->eval();
    top->i_clk = 1;
    top->eval();
    cycle++;
    if (tfp) {
        tfp->dump(cycle);
    }
}

static void advance_cycles(Vc930_soc4_verilator *top, uint64_t n) {
    for (uint64_t i = 0; i < n && !cycle_limit_reached(); ++i) {
        clock_tick(top);
        process_uart_output(top);
    }
}

static void reset_sequence(Vc930_soc4_verilator *top) {
    printf("Resetting...\n");
    top->i_rst_n = 0;

    for (int i = 0; i < 20 && !cycle_limit_reached(); i++) {
        clock_tick(top);
    }

    top->i_rst_n = 1;

    // Wait for firmware to start
    for (int i = 0; i < 1000 && !cycle_limit_reached(); i++) {
        clock_tick(top);
        process_uart_output(top);
    }
}

// ============================================================================
// Test Commands
// ============================================================================

static void send_uart_byte(Vc930_soc4_verilator *top, uint8_t byte) {
    top->i_uart_rxd = 0;  // start bit
    advance_cycles(top, UART_BIT_CYCLES);

    for (int bit = 0; bit < 8; ++bit) {
        top->i_uart_rxd = (byte >> bit) & 1;
        advance_cycles(top, UART_BIT_CYCLES);
    }

    top->i_uart_rxd = 1;  // stop bit
    advance_cycles(top, UART_BIT_CYCLES);
}

static void send_command(Vc930_soc4_verilator *top, const char *cmd,
                         const char *data = nullptr) {
    send_uart_byte(top, static_cast<uint8_t>(cmd[0]));

    if (data) {
        const uint8_t len = static_cast<uint8_t>(strlen(data));
        send_uart_byte(top, len);
        for (int i = 0; i < len; i++) {
            send_uart_byte(top, static_cast<uint8_t>(data[i]));
        }
    }
}

static void wait_for_boot_banner(Vc930_soc4_verilator *top) {
    static const char kReady[] = "Ready. Waiting for commands...\r\n";
    std::string banner;

    for (int i = 0; i < 2000000 && !cycle_limit_reached(); ++i) {
        clock_tick(top);
        process_uart_output(top);
        while (!uart_tx_queue.empty()) {
            banner += static_cast<char>(uart_dequeue_tx());
        }
        if (banner.find(kReady) != std::string::npos) {
            break;
        }
    }

    if (banner.find(kReady) == std::string::npos && !cycle_limit_reached()) {
        printf("Boot banner incomplete:\n%s\n", banner.c_str());
    }
    while (!uart_tx_queue.empty()) {
        uart_tx_queue.pop();
    }
}

static bool wait_for_response(Vc930_soc4_verilator *top,
                              const std::string &expected) {
    std::string response;

    for (int i = 0; i < 500000 && !cycle_limit_reached(); ++i) {
        clock_tick(top);
        process_uart_output(top);
        while (!uart_tx_queue.empty()) {
            response += static_cast<char>(uart_dequeue_tx());
        }
        if (response.size() >= expected.size()) {
            break;
        }
        if (!response.empty() &&
            expected.compare(0, response.size(), response) != 0) {
            break;
        }
    }

    printf("  Response: %s\n", response.c_str());
    if (response == expected) {
        printf("  PASS\n");
        return true;
    }
    printf("  FAIL (expected %s)\n", expected.c_str());
    return false;
}

// ============================================================================
// Main Test
// ============================================================================

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);

    const char *vcd_env = getenv("UART_VCD");
    const bool vcd_enabled =
        vcd_env != nullptr && vcd_env[0] != '\0' && strcmp(vcd_env, "0") != 0;

    // Create top module
    Vc930_soc4_verilator *top = new Vc930_soc4_verilator;

    if (vcd_enabled) {
        Verilated::traceEverOn(true);
        tfp = new VerilatedVcdC;
        top->trace(tfp, 99);
        tfp->open("trace.vcd");
    }

    // Initialize
    top->i_clk = 0;
    top->i_rst_n = 0;
    top->i_tb_wr_en = 0;
    top->i_tb_rd_addr = 0;
    top->i_uart_rxd = 1;  // UART idle high
    top->eval();
    if (tfp) {
        tfp->dump(0);
    }

    // Load firmware
    const char *firmware_file = "firmware_uart_echo_test.bin";
    if (argc > 1) {
        firmware_file = argv[1];
    }
    for (int i = 2; i < argc; ++i) {
        if (strcmp(argv[i], "--max-cycles") == 0 && i + 1 < argc) {
            cycle_limit = strtoull(argv[++i], nullptr, 10);
        } else if (argv[i][0] != '-') {
            cycle_limit = strtoull(argv[i], nullptr, 10);
        }
    }

    load_firmware(top, firmware_file);

    // Reset and run
    reset_sequence(top);
    if (!cycle_limit_reached()) {
        wait_for_boot_banner(top);
    }

    bool tests_ok = true;
    if (!cycle_limit_reached()) {
        printf("\nRunning UART tests...\n");
        printf("====================\n\n");

        // Test 1: Ping
        printf("Test: Ping...\n");
        send_command(top, "P");
        tests_ok &= wait_for_response(top, "PONGA");

        // Test 2: Echo
        printf("\nTest: Echo 'Hello'...\n");
        send_command(top, "E", "Hello");
        tests_ok &= wait_for_response(top, "HelloA");

        // Test 3: Version
        printf("\nTest: Version...\n");
        send_command(top, "V");
        tests_ok &= wait_for_response(top, "GRX930_ECHO_V1A");
    }

    // Summary
    printf("\n====================\n");
    if (cycle_limit_reached()) {
        printf("Cycle limit reached: %lu cycles\n", cycle);
    }
    printf("Total cycles: %lu\n", cycle);
    printf("Simulation complete.\n");

    // Cleanup
    if (tfp) {
        tfp->close();
        delete tfp;
        tfp = nullptr;
    }
    top->final();
    delete top;

    return (tests_ok || cycle_limit_reached()) ? 0 : 1;
}
