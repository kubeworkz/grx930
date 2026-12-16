# GRX930 RISC-V 64 Firmware

Three things live here, and only two of them are built:

| What | Source | Built by | What it does |
|------|--------|----------|--------------|
| Boot image | `../test_chip_boot.S` | `../build_test_chip_fw.sh` → `../test_chip_boot.hex`, then `c930/asic_gf180mcu/tools/gen_bootrom.py` (`make fw` / `make rom` there) → `grx930_test_chip_rom.sv` | Prints `"GRX930 OK"`, stores and reads back a magic at `0x400`, then spins. No command loop: it has neither `'G'` nor `'Q'`. |
| GEMM test firmware | `uart_gemm_test.c` | `make TARGET=uart_gemm_test` | `'G'` one GEMM and streams C back; `'Q'` a batch of identical GEMMs on the F0 buffers. `sw/host/tests/uart_fw_sim.c` mirrors it. |
| Template, not built | `main.c` | Nothing: no file in `c930` references `firmware_main`. | A Vortex-style command processor with no `'Q'`. |

## Overview

`main.c` is an unbuilt template. Nothing in this tree builds it, it is not the chip's boot image, and it has no `'Q'`, so its protocol is not this chip's. Read it as a starting point only.

The template's command processor would handle:
- Register reads/writes (DCR interface)
- Memory access (host ↔ device DMA)
- Kernel execution (load and run RISC-V ELF binaries)
- Profiling counters (PMU)

## Building

### Prerequisites

- RISC-V 64-bit toolchain (e.g., `riscv64-unknown-elf-gcc`)
- Make

### Build Commands

```bash
# Build the template (TARGET ?= main), which nothing runs
make

# Build the GEMM test firmware, which the UART tests drive
make TARGET=uart_gemm_test

# Build the boot image (Assembler, not C)
../build_test_chip_fw.sh

# Generate disassembly for debugging
make disasm

# Print section sizes
make info

# Clean
make clean
```

## Files

| File | Description |
|------|-------------|
| `main.c` | An unbuilt template (Vortex-style command processor). Nothing builds it and it has no `'Q'`. |
| `uart_gemm_test.c` | The GEMM commands: `'G'` one GEMM, `'Q'` a batch on the F0 buffers. |
| `../test_chip_boot.S` | The boot image: prints `"GRX930 OK"`, SRAM store/load, spins. No commands. |
| `start.S` | RISC-V 64 startup assembly (stack setup, BSS clear, data copy) |
| `linker.ld` | Linker script defining memory regions |
| `Makefile` | Build system |

## Communication Protocol

The template `main.c` would speak this protocol over UART (or other transport). It is not built and it is not the boot image's protocol, so treat this table as the template's: the boot image has no commands, and the GEMM test firmware's `'G'`/`'Q'` are documented in `uart_gemm_test.c` and `sw/host/README.md`.

### Host → Firmware Commands

| Command | Format | Description |
|---------|--------|-------------|
| `W` | `addr[4B] + value[4B]` | Register write |
| `R` | `addr[4B]` | Register read |
| `M` | `addr[4B] + len[4B] + data[len]` | Memory write |
| `N` | `addr[4B] + len[4B]` | Memory read |
| `G` | (none) | Go — start kernel |
| `H` | (none) | Halt — stop kernel |
| `S` | (none) | Status query |

### Firmware → Host Responses

| Response | Format | Description |
|----------|--------|-------------|
| ACK | `A` | Command acknowledged |
| Read data | `value[4B] + A` | Register/memory read response |
| Status | `status[4B] + A` | Kernel status (1=running, 0=done) |
| Error | `E` | Unknown command |

## Memory Map

This is the template's map, not the test chip's: `main.c` defines the DRAM
base and size, and `linker.ld` lays the ROM/RAM/KERNEL regions out here.
`linker.ld` is not the default link: `make` uses `link_sim.ld` (from `0x0`)
unless you pass `LINKER_SCRIPT=linker.ld`.

| Region | Address | Size | Description |
|--------|---------|------|-------------|
| Firmware | `0x80000000` | 256 KB | Code + read-only data |
| RAM | `0x80040000` | 256 KB | Stack, heap, BSS |
| Kernel | `0x81000000` | 16 MB | User kernel load area |
| DRAM | `0x80000000` | 256 MB | Main memory (overlaps firmware) |

The chip has none of them. Per `grx930_test_chip.sv`, it resets to
`0x0001_0000`, in a 1 KB boot ROM (`0x0001_0000`–`0x0001_03FF`), runs in
2 KB of SRAM (`0x0000_0000`–`0x0000_07FF`; higher addresses alias),
and its UART is at `0x4000_1000`–`0x4000_100F`.

## Integration with Vortex Runtime

The firmware is designed to work with the `libvortex-rv64chip.so` backend driver:

```bash
# On host
VORTEX_DRIVER=rv64chip \
RV64CHIP_TRANSPORT=uart \
RV64CHIP_DEVICE=/dev/ttyUSB0 \
./sgemm_tcu_wg_dxa -m 64 -n 64 -k 16
```

## TODO

- [ ] Implement ELF loader (parse headers, load segments)
- [ ] Add TCU/DXA initialization
- [ ] Add interrupt handling
- [ ] Add multi-core support
- [ ] Add cache configuration
- [ ] Add memory protection (MMU/MPU)

## Customization

### UART Registers

The snippet below is what `main.c` already has for the test chip's UART
(`0x4000_1000`); update these to match your hardware:

```c
#define UART_BASE           0x40001000ULL
#define UART_TX_REG         (*(volatile uint32_t*)(UART_BASE + 0x00))
#define UART_RX_REG         (*(volatile uint32_t*)(UART_BASE + 0x04))
#define UART_STATUS_REG     (*(volatile uint32_t*)(UART_BASE + 0x08))
```

### Memory Map

Update the memory map in `main.c` and `linker.ld` to match your chip's memory layout.

### Command Processor

The command processor in `main.c` is simplified. Replace the DCR register file with your actual command processor hardware interface.
