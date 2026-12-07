# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Gridworkz
# C930 NPU + SoC build & simulation with Icarus Verilog.
#
# Targets:
#   make            build the C driver image and run the full SoC test (default)
#   make sw         compile sw/npu_test.c -> sw/npu_prog.hex
#   make soc        build + run the end-to-end SoC testbench (tb_c930_soc)
#   make npu        build + run the standalone NPU testbench (tb_c930_npu)
#   make npu_float  FP16/BF16 after integer GEMMs on the NPU alone (tb_npu_float_prec)
#   make npu_feed   operand-feed measurement at M=64 N=8 K=256, run twice (tb_npu_feed)
#   make ptm_c_lockstep  PTM-C against the systolic array, cycle for cycle
#   make hazard     build + run the hazard-unit flush/stall unit test
#   make uart_baud  program the UART divisor, measure the TX bit period, inject RX frames
#   make wave       simulate the SoC and print the waveform location
#   make synth      ECP5 synthesis resource/latch report (oss-cad-suite; real design)
#   make synth-fit   ECP5 synthesis + P&R Fmax (cache-shrunk fit test)
#   make check-mac-pinning  no hard-coded licensed MAC; grx930-build in sync
#   make check-doc-dates    no SKY130/N28 heading or total loses its September date
#   make clean      remove build artifacts and the VCD dump
#
#   Add PTM_C=1 to build with PTM-C in place of the systolic array (see below).

IVERILOG ?= iverilog
VVP      ?= vvp
GFLAGS   ?= -g2012 -Wall -I rtl/pta
PYTHON   ?= python

BUILD_DIR := build

# ---------------------------------------------------------------------------
# RISC-V GNU toolchain (bare-metal, downloaded under c930/toolchain/)
# ---------------------------------------------------------------------------
TC      := toolchain/xpack-riscv-none-elf-gcc-15.2.0-1/bin
GCC     := $(TC)/riscv-none-elf-gcc.exe
OBJCOPY := $(TC)/riscv-none-elf-objcopy.exe

SW_ELF := sw/npu_test.elf
SW_BIN := sw/npu_test.bin
SW_HEX := sw/npu_prog.hex

# ---------------------------------------------------------------------------
# Source lists
# ---------------------------------------------------------------------------
CORE_RTL := $(wildcard ../rv64imac/RTL/*.sv)

NPU_RTL := \
  rtl/c930_fp16_mul.sv \
  rtl/c930_bf16_mul.sv \
  rtl/c930_fp_mul.sv \
  rtl/c930_fp16_acc.sv \
  rtl/c930_cla_sub.sv \
  rtl/c930_cla_comp.sv \
  rtl/c930_fx_acc.sv \
  rtl/c930_tensor_pe.sv \
  rtl/c930_systolic_array.sv \
  rtl/c930_npu_act.sv \
  rtl/c930_npu_core.sv \
  rtl/c930_npu_csr.sv \
  rtl/c930_npu_dma.sv \
  rtl/c930_npu_top.sv

# PTM-C, phases C0 and C1 of grxcp pta_cpu_integration.md.  PTM_C=1 defines
# PTM_C, so the core instantiates rtl/pta's tile and its error model in place of
# the systolic array (doc/pta_error_model_design_note.md), and builds every
# bench into its own build directory, so the two builds never share an output.
# PTM_C_ABLATE_ROW=<r> also moves that row's de-skew one window late, which the
# NPU benches must catch.
PTM_C_RTL     := rtl/pta/c930_fp32_add.sv rtl/pta/c930_ptm_c.sv rtl/pta/c930_pta_cal.sv
NPU_RTL_ARRAY := $(NPU_RTL)
# PTM_B=1 is PTM-B, the broadside tile (grxcp pta_cpu_integration.md 4.2): the
# same arithmetic as PTM-C with BROADSIDE = 1 inside it, and the core's S_RUN a
# shot-and-wait instead of a skewed drain.  It implies PTM_C, so the PTA block,
# the calibration engine and the muxes are the ones already gated.
ifeq ($(PTM_B),1)
PTM_C     := 1
endif

ifeq ($(PTM_C),1)
NPU_RTL   := $(filter-out rtl/c930_systolic_array.sv rtl/c930_tensor_pe.sv,$(NPU_RTL)) \
             $(PTM_C_RTL) $(if $(filter 1,$(PTM_B)),rtl/pta/c930_ptm_b.sv)
BUILD_DIR := build/ptm_$(if $(filter 1,$(PTM_B)),b,c)$(if $(PTM_C_ABLATE_ROW),_ablate$(PTM_C_ABLATE_ROW))
GFLAGS    += -DPTM_C $(if $(filter 1,$(PTM_B)),-DPTM_B) $(if $(PTM_C_ABLATE_ROW),-DPTM_C_ABLATE_ROW=$(PTM_C_ABLATE_ROW))
endif

SOC_RTL := $(NPU_RTL) \
  rtl/c930_ddr.sv \
  rtl/c930_mmio_bridge.sv \
  rtl/c930_soc_top.sv

SOC_FULL_RTL := $(SOC_RTL) \
  rtl/c930_l2.sv \
  rtl/c930_axi_crossbar.sv \
  rtl/c930_axi_dma_arb.sv \
  rtl/c930_axi_cache_adapter.sv \
  rtl/c930_bootrom.sv \
  rtl/c930_uart.sv \
  rtl/c930_aplic.sv \
  rtl/c930_mmio_arb.sv

OUT_NPU    := $(BUILD_DIR)/tb_c930_npu.vvp
OUT_SOC    := $(BUILD_DIR)/tb_c930_soc.vvp
OUT_SOC_FULL := $(BUILD_DIR)/tb_c930_soc_full.vvp

.PHONY: all sw soc soc_full npu npu_float npu_feed ptm_c_lockstep refused_dispatch hazard uart_baud synth synth-fit wave clean bringup tile_test driver_test check-mac-pinning

all: sw soc

# ---------------------------------------------------------------------------
# C driver image
# ---------------------------------------------------------------------------
$(SW_ELF): sw/start.S sw/npu_test.c sw/link.ld
	$(GCC) -march=rv64ima -mabi=lp64 -Os -ffreestanding -nostdlib \
	  -fno-builtin -T sw/link.ld -Wl,--build-id=none \
	  -o $@ sw/start.S sw/npu_test.c

$(SW_BIN): $(SW_ELF)
	$(OBJCOPY) -O binary $< $@

$(SW_HEX): $(SW_BIN) sw/bin2hex.py
	$(PYTHON) sw/bin2hex.py $(SW_BIN) $(SW_HEX)

# Byte-addressed hex for DDR $readmemh (converts word hex to little-endian bytes)
DDR_BYTES_HEX := sw/npu_ddr_bytes.hex
$(DDR_BYTES_HEX): $(SW_HEX)
	$(PYTHON) -c "words=[l.strip() for l in open('$<') if l.strip()]; f=open('$@','w'); [f.write(f'{(int(w,16)>>(i*8))&0xff:02x}\n') for w in words for i in range(4)]; f.close(); print(f'Converted {len(words)} words to {len(words)*4} bytes')"

sw: $(SW_HEX) $(DDR_BYTES_HEX)

# ---------------------------------------------------------------------------
# Board bring-up firmware (Arty A7-100T + DDR3L)
# ---------------------------------------------------------------------------
BRINGUP_ELF := sw/npu_bringup.elf
BRINGUP_HEX := sw/npu_bringup.hex

$(BRINGUP_ELF): sw/start_bringup.S sw/npu_bringup.c sw/link_bringup.ld
	$(GCC) -march=rv64ima -mabi=lp64 -Os -ffreestanding -nostdlib \
	  -fno-builtin -T sw/link_bringup.ld -Wl,--build-id=none \
	  -o $@ sw/start_bringup.S sw/npu_bringup.c

$(BRINGUP_HEX): $(BRINGUP_ELF) sw/bin2hex.py
	$(OBJCOPY) -O binary $< sw/npu_bringup.bin
	$(PYTHON) sw/bin2hex.py sw/npu_bringup.bin $(BRINGUP_HEX)

bringup: $(BRINGUP_HEX)
	@echo "Firmware built: $(BRINGUP_HEX)"
	@echo "Flash via JTAG: openocd -f openocd.cfg -c 'init; halt; load_image $(BRINGUP_HEX) 0 bin; resume; exit'"
	@echo "Read results:   openocd -c 'init; halt; md32 0x9490 1; md32 0x9500 1; exit'"
	@echo "Expected: PHASE=0xFF RESULT=0xBEEF0002 (all tests passed)"

# ---------------------------------------------------------------------------
# Standalone NPU testbench
# ---------------------------------------------------------------------------
$(OUT_NPU): $(NPU_RTL) tb/tb_c930_npu.sv
	@mkdir -p $(BUILD_DIR)
	$(IVERILOG) $(GFLAGS) -o $@ $(NPU_RTL) tb/tb_c930_npu.sv

npu: $(OUT_NPU)
	$(VVP) $(OUT_NPU)

# The UART GEMM sweep's case order on c930_npu_top alone: FP16/BF16 right after
# integer GEMMs, which is where stale weights in rows outside a K tile show up.
OUT_NPU_FLOAT := $(BUILD_DIR)/tb_npu_float_prec.vvp

$(OUT_NPU_FLOAT): $(NPU_RTL) tb/tb_npu_float_prec.sv
	@mkdir -p $(BUILD_DIR)
	$(IVERILOG) $(GFLAGS) -o $@ $(NPU_RTL) tb/tb_npu_float_prec.sv

npu_float: $(OUT_NPU_FLOAT)
	$(VVP) $(OUT_NPU_FLOAT)

# The operand feed at the PTA sweep's shape (grxcp pta_program_plan.md, F0):
# four queued M=64 N=8 K=256 GEMMs, split by DMA phase.  A measurement, so the
# gate is that two runs agree byte for byte and every C checks.
OUT_NPU_FEED := $(BUILD_DIR)/tb_npu_feed.vvp

$(OUT_NPU_FEED): $(NPU_RTL) tb/tb_npu_feed.sv
	@mkdir -p $(BUILD_DIR)
	$(IVERILOG) $(GFLAGS) -o $@ $(NPU_RTL) tb/tb_npu_feed.sv

npu_feed: $(OUT_NPU_FEED)
	$(VVP) $(OUT_NPU_FEED) > $(BUILD_DIR)/npu_feed_run1.log
	$(VVP) $(OUT_NPU_FEED) > $(BUILD_DIR)/npu_feed_run2.log
	cmp $(BUILD_DIR)/npu_feed_run1.log $(BUILD_DIR)/npu_feed_run2.log
	grep -F -e "[F0]" -e "[PASS]" -e "[WM]" $(BUILD_DIR)/npu_feed_run1.log

# PTM-C against the systolic array cycle for cycle, and the float adder it
# copies against c930_fp16_acc: the unit-level half of phase C0.  Always built
# from the real array, whatever PTM_C says.  -s names the root: without it
# iverilog also simulates every module nothing instantiates -- the whole NPU
# top -- at every step.
OUT_PTM_LOCK := $(BUILD_DIR)/tb_ptm_c_lockstep.vvp

$(OUT_PTM_LOCK): $(NPU_RTL_ARRAY) $(PTM_C_RTL) tb/tb_ptm_c_lockstep.sv
	@mkdir -p $(BUILD_DIR)
	$(IVERILOG) $(GFLAGS) -s tb_ptm_c_lockstep -o $@ $(NPU_RTL_ARRAY) $(PTM_C_RTL) tb/tb_ptm_c_lockstep.sv

ptm_c_lockstep: $(OUT_PTM_LOCK)
	$(VVP) $(OUT_PTM_LOCK)

# C3(b)'s named regression (grxcp pta_cpu_integration.md section 3.2): a START
# that arrives while the PTA tile is calibrating must queue -- never dispatch
# into a tile that is unavailable, and never be dropped, which would leave
# occupancy 0 and BUSY 0 and tell a driver the batch had finished.  Three back
# to back with the occupancy checked at each step.  CAL_GUARD_ABLATE=1 drops
# calibration from the dispatch condition, and the bench must then fail.
OUT_CAL_QUEUE := $(BUILD_DIR)/tb_npu_cal_queue$(if $(CAL_GUARD_ABLATE),_ablate).vvp

$(OUT_CAL_QUEUE): rtl/c930_npu_csr.sv tb/tb_npu_cal_queue.sv
	@mkdir -p $(BUILD_DIR)
	$(IVERILOG) $(GFLAGS) $(if $(CAL_GUARD_ABLATE),-DCAL_GUARD_ABLATE) -s tb_npu_cal_queue -o $@ rtl/c930_npu_csr.sv tb/tb_npu_cal_queue.sv

cal_queue: $(OUT_CAL_QUEUE)
	$(VVP) $(OUT_CAL_QUEUE)

# A command the DMA refuses (dimensions past the limits) must not wedge the
# dispatcher, and QUEUE_STAT must read [3:0] occupancy, bit 4 full at depth 4,
# as c930_npu_driver.h has it.
OUT_REFUSED := $(BUILD_DIR)/tb_npu_refused_dispatch.vvp

$(OUT_REFUSED): rtl/c930_npu_csr.sv tb/tb_npu_refused_dispatch.sv
	@mkdir -p $(BUILD_DIR)
	$(IVERILOG) $(GFLAGS) -s tb_npu_refused_dispatch -o $@ rtl/c930_npu_csr.sv tb/tb_npu_refused_dispatch.sv

refused_dispatch: $(OUT_REFUSED)
	$(VVP) $(OUT_REFUSED)

# ---------------------------------------------------------------------------
# Hazard-unit unit test (flush deferral under stalls)
# ---------------------------------------------------------------------------
OUT_HAZARD := $(BUILD_DIR)/tb_hazard_csrflush.vvp

$(OUT_HAZARD): $(CORE_RTL) tb/tb_hazard_csrflush.sv
	@mkdir -p $(BUILD_DIR)
	$(IVERILOG) $(GFLAGS) -o $@ $(CORE_RTL) tb/tb_hazard_csrflush.sv

hazard: $(OUT_HAZARD)
	$(VVP) $(OUT_HAZARD)

# An MMIO load's data across a frozen pipeline.  The D-cache releases its stall
# when the response arrives; if an I-cache fill is holding the pipe just then the
# load waits in MEM, and on the four-core SoC the response bus can be another
# core's before the fill ends.  The D-cache has to go on presenting the load's
# own data until it leaves.  Found by `make pta_fw PTM_B=1`, where a register
# that read 0x0a80 on the bus was stored as zero (doc/dcache_mmio_read_hold.md).
OUT_DC_HOLD := $(BUILD_DIR)/tb_dcache_mmio_hold.vvp

$(OUT_DC_HOLD): $(CORE_RTL) tb/tb_dcache_mmio_hold.sv
	@mkdir -p $(BUILD_DIR)
	$(IVERILOG) $(GFLAGS) -s tb_dcache_mmio_hold -o $@ $(CORE_RTL) tb/tb_dcache_mmio_hold.sv

dcache_mmio_hold: $(OUT_DC_HOLD)
	$(VVP) $(OUT_DC_HOLD)

.PHONY: dcache_mmio_hold

# Dual-DUT equivalence gate for the (retimed) forwarding selects: the
# production unit and the pristine reference module
# (tb/riscv_core_hazard_unit_ref.sv) see identical randomized stimulus through
# real riscv_core_pipe instances; all outputs compared every cycle. Any change
# to forwarding semantics must keep this bit-exact.
OUT_HAZ_EQ := $(BUILD_DIR)/tb_hazard_equiv.vvp
$(OUT_HAZ_EQ): $(CORE_RTL) tb/riscv_core_hazard_unit_ref.sv tb/tb_hazard_equiv.sv
	@mkdir -p $(BUILD_DIR)
	$(IVERILOG) $(GFLAGS) -o $@ $(CORE_RTL) tb/riscv_core_hazard_unit_ref.sv tb/tb_hazard_equiv.sv

hazard_equiv: $(OUT_HAZ_EQ)
	$(VVP) $(OUT_HAZ_EQ)

# Dual-DUT equivalence gate for the arbiter B-channel store-and-forward skid:
# production unit vs pristine reference (tb/c930_axi_dma_arb_ref.sv) under
# strict 4-phase sequences (per-unit completeness + order/payload exactness)
# and full-random fuzz (common-prefix equivalence, overflow-window backpressure).
# Any change to the arbiter's B path must keep this exact.
OUT_ARB_EQ := $(BUILD_DIR)/tb_arb_bskid_equiv.vvp
$(OUT_ARB_EQ): $(SOC_FULL_RTL) tb/c930_axi_dma_arb_ref.sv tb/tb_arb_bskid_equiv.sv
	@mkdir -p $(BUILD_DIR)
	$(IVERILOG) $(GFLAGS) -o $@ rtl/c930_axi_dma_arb.sv tb/c930_axi_dma_arb_ref.sv tb/tb_arb_bskid_equiv.sv

arb_equiv: $(OUT_ARB_EQ)
	$(VVP) $(OUT_ARB_EQ)

# ---------------------------------------------------------------------------
# Full SoC testbench (core + NPU + DDR + MMIO)
# ---------------------------------------------------------------------------
# c930_soc_top is the full SoC (L2, crossbar, UART, ...), so this bench needs
# the same source list as soc_full.
$(OUT_SOC): $(SOC_FULL_RTL) $(CORE_RTL) tb/tb_c930_soc.sv $(SW_HEX)
	@mkdir -p $(BUILD_DIR)
	$(IVERILOG) $(GFLAGS) -o $@ $(CORE_RTL) $(SOC_FULL_RTL) tb/tb_c930_soc.sv

soc: $(OUT_SOC)
	$(VVP) $(OUT_SOC)

$(OUT_SOC_FULL): $(SOC_FULL_RTL) $(CORE_RTL) tb/tb_c930_soc_full.sv
	$(IVERILOG) $(GFLAGS) -o $@ $(CORE_RTL) $(SOC_FULL_RTL) tb/tb_c930_soc_full.sv

soc_full: $(OUT_SOC_FULL)
	$(VVP) $(OUT_SOC_FULL)

# Isolated quad-core boot/handoff test (fast, validates the 4-hart path
# without the ~10-minute full SoC suite)
QUAD_OUT := $(BUILD_DIR)/tb_quad_isolated.vvp
$(QUAD_OUT): $(SOC_FULL_RTL) $(CORE_RTL) tb/tb_quad_isolated.sv
	$(IVERILOG) $(GFLAGS) -o $@ $(CORE_RTL) $(SOC_FULL_RTL) tb/tb_quad_isolated.sv
quad: $(QUAD_OUT)
	$(VVP) $(QUAD_OUT)

# Standalone shared-L2 verification: refill/hit/write-through/readback and
# directory-based coherence invalidation (fast; the L2 is too heavy for the
# full 4-core sim in iverilog).
L2_OUT := $(BUILD_DIR)/tb_l2_coherent.vvp
$(L2_OUT): rtl/c930_l2.sv tb/tb_l2_coherent.sv
	$(IVERILOG) $(GFLAGS) -o $@ rtl/c930_l2.sv tb/tb_l2_coherent.sv
l2_coherent: $(L2_OUT)
	$(VVP) $(L2_OUT)

# Directed AR-withdrawal regression: verifies both the DMA arbiter and the
# crossbar abandon a granted-but-unaccepted AR when the master withdraws
# arvalid (the NPU prefetch abandonment deadlock).  Mutation-checked: with
# the abandonment branches removed this bench hangs in the watchdog.
ARW_OUT := $(BUILD_DIR)/tb_ar_withdraw.vvp
$(ARW_OUT): rtl/c930_axi_crossbar.sv rtl/c930_axi_dma_arb.sv tb/tb_ar_withdraw.sv
	$(IVERILOG) $(GFLAGS) -o $@ tb/tb_ar_withdraw.sv rtl/c930_axi_crossbar.sv rtl/c930_axi_dma_arb.sv
ar_withdraw: $(ARW_OUT)
	$(VVP) $(ARW_OUT)

# UART baud divisor: writes CTRL through the AXI4-Lite slave and measures the
# resulting TX bit period on o_uart_txd (16 * (divisor + 1) core clocks per
# bit), at the reset divisor and at two programmed ones.  CTRL[15:0] is the
# register a double always_ff driver used to cost the netlist -- Yosys resolved
# the conflict by dropping it, so ADDR_CTRL writes reached nothing and the baud
# rate was fixed at its reset value -- and this bench is the simulation that
# covers the path the fix restored.  Mutation-checked: with the ADDR_CTRL write
# removed every measured period stays at the reset value's 864 clocks.
#
# The same baud_tick generates the receive sample grid, so the bench then
# injects frames on i_uart_rxd at the programmed divisor (one at divisor 7,
# four sweeping the start edge across a whole tick at divisor 3) and checks
# each decodes to the driven byte and leaves the RX FIFO empty after a single
# read.  Mutation-checked: un-gating the FIFO store and write pointer from
# baud_tick makes one frame fill the FIFO and the empty-after-one-read check
# fail, and pinning the reload to the reset divisor decodes nothing.
#
# IRQ_EN[1] is covered as well: one frame raises o_irq exactly once (counted on
# rising edges), the level holds while the byte is unread and clears when
# RX_DATA is read, and with the enable clear the byte is still received with no
# interrupt.  Mutation-checked: dropping the RX term from o_irq, ignoring the
# enable, and swapping the two IRQ_EN bits are each caught.
UART_BAUD_OUT := $(BUILD_DIR)/tb_uart_baud.vvp
$(UART_BAUD_OUT): rtl/c930_uart.sv tb/tb_uart_baud.sv
	$(IVERILOG) $(GFLAGS) -o $@ rtl/c930_uart.sv tb/tb_uart_baud.sv
uart_baud: $(UART_BAUD_OUT)
	$(VVP) $(UART_BAUD_OUT)

wave: soc
	@echo "Waveform written to $(BUILD_DIR)/tb_c930_soc.vcd (open with GTKWave)"

# ---------------------------------------------------------------------------
# Licence/MAC guard
# ---------------------------------------------------------------------------
# Fails if a synth_xilinx script hard-codes a licensed MAC again, or if the
# grx930-build worktree the scheduled Vivado task builds from has drifted from
# this checkout. run_full_wsl_retry.sh runs the same guard as its pre-flight.
check-mac-pinning:
	bash synth_xilinx/check_mac_pinning.sh

# ---------------------------------------------------------------------------
# Doc dates guard
# ---------------------------------------------------------------------------
# Fails if doc/GRX930_manufacturing_plan.md or doc/GRX930_cost_estimate.md grows a
# heading or total row that names SKY130 or N28 without saying which side of the
# September 2026 decision it is on -- an unqualified label reads as a live plan.
# Reparses the two markdown files; no toolchain, no network. The hosted gates job
# in .github/workflows/build-gf180mcu.yml runs the same script.
check-doc-dates:
	$(PYTHON) scripts/check_doc_dates.py

# ---------------------------------------------------------------------------
# Vivado synthesis + implementation (Xilinx Artix-7 / Nexys Video)
# ---------------------------------------------------------------------------
vivado_synth:
	@mkdir -p build/vivado
	@bash synth_xilinx/create_and_synth.sh

# ---------------------------------------------------------------------------
# ECP5 synthesis resource/latch report for the REAL design (vendored
# oss-cad-suite). The full netlist is ~424K LUTs (dcache byte-strobe write
# muxes demote to fabric), far over the ECP5-85F fabric, so this target is
# yosys-only -- see synth-fit for a P&R/Fmax estimate.
# ---------------------------------------------------------------------------
synth:
	@bash synth/run_synth.sh

# Cache-shrunk fit test (chparam INDEX_WIDTH 7->4) + nextpnr P&R for an Fmax
# estimate of the logic fabric (core + NPU + bridge + DMA).
synth-fit:
	@bash synth/run_synth.sh fit

# ---------------------------------------------------------------------------
# Verilator cycle-accurate RTL simulation
# ---------------------------------------------------------------------------
OSS_DIR ?= toolchain/oss-cad-suite
VERILATOR := $(OSS_DIR)/bin/verilator_bin.exe
VERILATOR_FLAGS := --cc --exe -Wall -Wno-DECLFILENAME -Wno-fatal \
  -Wno-EOFNEWLINE -Wno-REDEFMACRO --threads 0 -I../rv64imac/RTL -Irtl/pta \
  --top-module c930_soc_verilator
# Use sim/c930_ddr_verilator.sv (flat 1D byte array) instead of
# synth/c930_ddr_stub.sv (2D banked array that won't init in Verilator).
VERIL_RTL := $(NPU_RTL) \
  rtl/c930_mmio_bridge.sv \
  rtl/c930_soc_top.sv \
  sim/c930_ddr_verilator.sv
VERIL_TB := sim/tb_verilator.cc
VERIL_TOP := sim/c930_soc_verilator.sv
VERIL_OUT := $(BUILD_DIR)/verilator

verilate: $(SW_HEX)
	@mkdir -p $(VERIL_OUT)
	$(VERILATOR) $(VERILATOR_FLAGS) \
	  --Mdir $(VERIL_OUT) \
	  $(VERIL_TOP) $(VERIL_TB) $(CORE_RTL) $(VERIL_RTL)

verilate-run: verilate
	$(VERIL_OUT)/Vc930_soc_verilator

# ---------------------------------------------------------------------------
# Full 4-core SoC with the shared L2 ACTIVE -- hardware-speed integration
# coherence verification (Icarus cannot simulate the L2+4-core at usable
# speed; Verilator can).  Mirrors tb_quad_isolated.sv: preload quadcore DDR
# image + operands, boot 4 harts, wait for the 0xFACEFEED magic at 0x9400.
# ---------------------------------------------------------------------------
VERIL4_TOP   := sim/c930_soc4_verilator.sv
VERIL4_TB    := sim/tb_soc4.cc
VERIL4_OUT   := $(BUILD_DIR)/verilator4
# -DPTM_C is in GFLAGS for iverilog; Verilator takes its own flags, and without
# this the core compiles its digital-array branch against a file list that has
# the array filtered out.
# PTM_B has to be defined here as well as PTM_C, or the file list carries
# c930_ptm_b.sv while the core still elaborates PTM-C -- which is what made
# section 6.2's Ts axis unreachable on the SoC until step SoC-B.
VERIL4_FLAGS := --cc --exe -Wall -Wno-DECLFILENAME -Wno-fatal   $(if $(filter 1,$(PTM_C)),-DPTM_C) $(if $(filter 1,$(PTM_B)),-DPTM_B) \
  -Wno-EOFNEWLINE -Wno-REDEFMACRO -Wno-UNUSEDSIGNAL -Wno-UNUSEDPARAM \
  -Wno-PINMISSING -Wno-UNOPTFLAT --threads 0 -I../rv64imac/RTL -Irtl/pta \
  --top-module c930_soc4_verilator

verilate-soc4: $(SW_HEX)
	@mkdir -p $(VERIL4_OUT)
	VERILATOR_ROOT=$(OSS_DIR)/share/verilator \
	$(VERILATOR) $(VERIL4_FLAGS) \
	  --Mdir $(VERIL4_OUT) \
	  $(VERIL4_TOP) $(VERIL4_TB) $(CORE_RTL) $(SOC_FULL_RTL)

# The generated C++ is a Linux ELF (built and run by WSL g++ -- the
# oss-cad-suite verilator_bin.exe only generates C++; firmware paths are
# relative, so run from the c930 dir).
verilate-soc4-run: verilate-soc4
	@bash synth_xilinx/build_soc4_verilator_wsl.sh run quad $(VERIL4_OUT)

# Test-4 firmware images for the suite harness (extracted from the SV TB so
# the Verilator suite mode and the iverilog full-SoC suite stay in lockstep).
$(BUILD_DIR)/tb4_suite_fw.stamp: tb/tb_c930_soc_full.sv sw/gen_tb4_suite_fw.py
	@python sw/gen_tb4_suite_fw.py
	@mkdir -p $(BUILD_DIR)
	@touch $@

# Full-SoC NPU firmware suite at hardware speed (L2 ACTIVE): CPU0 boots the
# Test-4 phase-1 firmware (queues 4 mixed-precision GEMMs, drains), reboots
# into the phase-2 verification firmware (reads all C back via the D-cache
# through the L2), then checks the per-GEMM error masks are zero.
verilate-soc4-suite: $(BUILD_DIR)/tb4_suite_fw.stamp
	@echo "[tb4] firmware images ready"

verilate-soc4-suite-run: verilate-soc4 verilate-soc4-suite
	@bash synth_xilinx/build_soc4_verilator_wsl.sh run suite

# Standalone NPU DPI wrapper for grxcp backend testing
NPU_DPI_RTL := $(NPU_RTL) rtl/c930_npu_top.sv
NPU_DPI_SRC := sim/c930_npu_dpi.sv sim/npu_dpi.cc sim/npu_dpi_test.cc
NPU_DPI_OUT := $(BUILD_DIR)/npu_dpi

verilate-npu: $(SW_HEX)
	@mkdir -p $(NPU_DPI_OUT)
	$(VERILATOR) $(VERILATOR_FLAGS) \
	  --top-module c930_npu_dpi \
	  --Mdir $(NPU_DPI_OUT) \
	  $(NPU_DPI_SRC) $(NPU_DPI_RTL)

# GRXCP integration reference test (boots firmware, reports NPU status)
VERIL_GRXCP_TB := sim/tb_grxcp_ref.cc
VERIL_GRXCP_OUT := $(BUILD_DIR)/grxcp_ref

verilate-grxcp: $(SW_HEX)
	@mkdir -p $(VERIL_GRXCP_OUT)
	$(VERILATOR) $(VERILATOR_FLAGS) \
	  --Mdir $(VERIL_GRXCP_OUT) \
	  $(VERIL_TOP) $(VERIL_GRXCP_TB) $(CORE_RTL) $(VERIL_RTL)

# Verilator vs Icarus timing comparison
VERIL_TIMING_TB := sim/tb_timing_compare.cc
VERIL_TIMING_OUT := $(BUILD_DIR)/timing_compare

verilate-timing: $(SW_HEX)
	@mkdir -p $(VERIL_TIMING_OUT)
	$(VERILATOR) $(VERILATOR_FLAGS) \
	  --Mdir $(VERIL_TIMING_OUT) \
	  $(VERIL_TOP) $(VERIL_TIMING_TB) $(CORE_RTL) $(VERIL_RTL)

# ---------------------------------------------------------------------------
# NPU tiling library test
# ---------------------------------------------------------------------------
TILE_SW_ELF := sw/npu_tile_test.elf
TILE_SW_BIN := sw/npu_tile_test.bin
TILE_SW_HEX := sw/npu_tile_prog.hex
OUT_TILE    := $(BUILD_DIR)/tb_npu_tile.vvp

$(TILE_SW_ELF): sw/start.S sw/npu_tile_test.c sw/npu_tile.c sw/npu_tile.h sw/link_tile.ld
	$(GCC) -march=rv64ima -mabi=lp64 -Os -ffreestanding -nostdlib \
	  -fno-builtin -T sw/link_tile.ld -Wl,--build-id=none \
	  -o $@ sw/start.S sw/npu_tile_test.c sw/npu_tile.c

$(TILE_SW_BIN): $(TILE_SW_ELF)
	$(OBJCOPY) -O binary $< $@

$(TILE_SW_HEX): $(TILE_SW_BIN) sw/bin2hex.py
	$(PYTHON) sw/bin2hex.py $(TILE_SW_BIN) $(TILE_SW_HEX)

tile_sw: $(TILE_SW_HEX)

$(OUT_TILE): $(SOC_FULL_RTL) $(CORE_RTL) tb/tb_npu_tile.sv $(TILE_SW_HEX)
	@mkdir -p $(BUILD_DIR)
	$(IVERILOG) $(GFLAGS) -o $@ $(CORE_RTL) $(SOC_FULL_RTL) tb/tb_npu_tile.sv

tile_test: $(OUT_TILE)
	$(VVP) $(OUT_TILE)

# ---------------------------------------------------------------------------
# NPU command-queue driver smoke test (full SoC, driver firmware)
#
# Builds sw/driver_test.c + sw/c930_npu_driver.c into firmware, boots it on
# the full SoC (crossbar + boot ROM + UART + APLIC + 2 NPUs), and verifies
# the driver's submit/drain path against real RTL. The TB runs three dims
# (1x1x1, 3x4x8, 8x12x16); each queues the GEMM 3x back-to-back through
# npu_drv_submit/npu_drv_drain and re-checks every C element on the TB side.
# ---------------------------------------------------------------------------
DRV_SW_ELF := sw/driver_test.elf
DRV_SW_BIN := sw/driver_test.bin
DRV_SW_HEX := sw/driver_prog.hex
OUT_DRV    := $(BUILD_DIR)/tb_npu_driver.vvp

$(DRV_SW_ELF): sw/start.S sw/driver_test.c sw/c930_npu_driver.c sw/c930_npu_driver.h sw/link_tile.ld
	$(GCC) -march=rv64ima -mabi=lp64 -Os -ffreestanding -nostdlib \
	  -fno-builtin -T sw/link_tile.ld -Wl,--build-id=none \
	  -o $@ sw/start.S sw/driver_test.c sw/c930_npu_driver.c

$(DRV_SW_BIN): $(DRV_SW_ELF)
	$(OBJCOPY) -O binary $< $@

$(DRV_SW_HEX): $(DRV_SW_BIN) sw/bin2hex.py
	$(PYTHON) sw/bin2hex.py $(DRV_SW_BIN) $(DRV_SW_HEX)

$(OUT_DRV): $(SOC_FULL_RTL) $(CORE_RTL) tb/tb_npu_tile.sv $(DRV_SW_HEX)
	@mkdir -p $(BUILD_DIR)
	$(IVERILOG) $(GFLAGS) -DFW_HEX_FILE='"$(DRV_SW_HEX)"' -DTILE_WAIT_BOUND=500000 \
	  -o $@ $(CORE_RTL) $(SOC_FULL_RTL) tb/tb_npu_tile.sv

# NOT RUNNABLE ON THIS HOST, and driver_fw below is what to run instead: the
# full SoC under iverilog manages tens of cycles a second, TILE_WAIT_BOUND alone
# is 500,000 cycles per wait, and three dims of three submits each never get
# there.  Measured 2026-09-25: 48,428 seconds of vvp CPU, overnight, without
# printing a single result.  Kept because it is the same firmware and the same
# checks, and a faster iverilog or a smaller bound would make it usable again.
driver_test: $(OUT_DRV)
	$(VVP) $(OUT_DRV)

# ---------------------------------------------------------------------------
# The same test on the Verilator four-core SoC, which finishes in seconds.
#
# sw/driver_test.c computes its own software reference and checks every C element
# on-core, so the harness preloads the operands and dimensions, waits for the
# magic and reads the verdict.  Three back-to-back submits per dim -- the first
# starts the engine, the other two queue -- one drain, and occupancy zero at the
# end, which is the completion contract the test exists for.
#
#   make driver_fw
# ---------------------------------------------------------------------------
.PHONY: driver_fw
driver_fw: $(DRV_SW_HEX) verilate-soc4
	bash synth_xilinx/build_soc4_verilator_wsl.sh run driver $(VERIL4_OUT)

# ---------------------------------------------------------------------------
# The core bench's gates (sim/tb_core_verilator.cc)
#
# Built by sim/build_core_verilator_wsl.sh: the vendored verilator_bin.exe only
# generates C++, so WSL g++ compiles the model.  The core alone, no CSR and no
# DMA, which is why a 3-million-cycle sweep finishes in seconds.
#
#   make core_tw      C2: a GEMM's cycles are affine in PTA_TW, slope Nt * Kt
#   make core_c2      C2's exit gate: section 2.1's cost model, term by term,
#                     on the broadside tile (PTM-B) at section 6.2's points
#   make core_mb      MB's exit gate: resident weight banks, one per (N tile,
#                     K tile), so section 6.2's EO-res point is measured
#   make core_act     A1 and A2: the activation stage, cycles and bit-exactness
# ---------------------------------------------------------------------------
.PHONY: core_tw core_c2 core_mb core_act core_act_chain
core_tw:
	@bash sim/build_core_verilator_wsl.sh run --tw

core_c2:
	@bash sim/build_core_verilator_wsl.sh PTM_B=1 run --c2

# 32 banks is section 6.2's Nt*Kt at M=64 N=8 K=256, which is what makes its
# EO-res point measurable instead of modelled.
core_mb:
	@bash sim/build_core_verilator_wsl.sh PTM_B=1 BANKS=32 run --mb

core_act:
	@bash sim/build_core_verilator_wsl.sh run --sweep --act identity

# A3 (grxcp pta_program_plan.md, track A; npu_act_stage_design_note.md 6): how
# many all-optical activations chain before a digital reset is needed, against
# the photons each carries and against fabrication detuning.  Reported, not
# gated: the only thing that can fail is the per-layer bitwise check, which says
# the RTL and the C reference still agree.  The sweep drives one build rather
# than rebuilding per point, and reads each photon count's i_act_k_shot out of
# the generator's own .json instead of recomputing it.
#
#   make core_act_chain              the full sweep, 4 shapes x 4 photon counts
#   make core_act_chain A3=--quick   two photon counts and one shape
core_act_chain:
	@$(PYTHON) sim/act_chain_sweep.py --layers 12 $(A3)

# ---------------------------------------------------------------------------
# The M unit's result hold (a CPU fix, found by C4(a)'s firmware)
#
# sw/mul_store_test.S is nine instructions that deadlocked the CPU: the booth
# and non-restoring datapaths present their result for one cycle and their FSM
# restarts the operation if the pipeline was stalled in it, and a store in MEM
# stalls it for ever -- stall_mem holds the store while the M unit is busy, and
# the held store re-requests the D-cache every time it completes.  A `mulw` two
# instructions ahead of a `sw` spun at a constant PC for 8 million cycles.
#
#   make mul_store              the reproducer: must finish, five values right
#   make mul_store NO_MUL=1     the control, with addw, which always passed
#
# Both run on the Verilator four-core SoC, which is the only full-SoC harness
# that finishes at a usable speed.
# ---------------------------------------------------------------------------
# The two variants are different images, so they are different files: one name
# would be cached across a change of NO_MUL and the control would run the
# multiply image against the control's numbers.
MS_VAR    := $(if $(filter 1,$(NO_MUL)),_nomul,)
MS_SW_ELF := sw/mul_store_test$(MS_VAR).elf
MS_SW_BIN := sw/mul_store_test$(MS_VAR).bin
MS_SW_HEX := sw/mul_store_prog$(MS_VAR).hex
MS_FLAGS  := $(if $(filter 1,$(NO_MUL)),-DNO_MUL,)
MS_ENV    := MULSTORE_FW=$(MS_SW_HEX)$(if $(filter 1,$(NO_MUL)), MULSTORE_NOMUL=1,)

$(MS_SW_HEX): sw/mul_store_test.S sw/bin2hex.py
	$(GCC) -march=rv64ima -mabi=lp64 -nostdlib -ffreestanding $(MS_FLAGS) \
	  -Wl,--build-id=none -Ttext=0 -o $(MS_SW_ELF) -x assembler-with-cpp $<
	$(OBJCOPY) -O binary $(MS_SW_ELF) $(MS_SW_BIN)
	$(PYTHON) sw/bin2hex.py $(MS_SW_BIN) $@

.PHONY: mul_store
mul_store: $(MS_SW_HEX) verilate-soc4
	bash synth_xilinx/build_soc4_verilator_wsl.sh run mulstore \
	  $(VERIL4_OUT) "$(MS_ENV)"

# ---------------------------------------------------------------------------
# The PTA register block, driven by firmware (phase C4(a))
#
# sw/pta_test.c configures the tile through the block at 0x4000_0100 and checks
# eight things: the decode, the two counters against a GEMM's shape, the tile
# answering an impairment, a calibration, a START during one, MODEL_RST, the
# MZM_NL refusal, and that PTA_ID and PTA_CAPS0..2 say what the other seven
# found.  It runs on the Verilator four-core SoC, because that is the
# only full-SoC harness that finishes at a usable speed -- iverilog manages tens
# of cycles a second on the L2 + 4 cores, which is what verilate-soc4 exists for.
#
#   make pta_fw PTM_C=1     the modelled tile: all eight checks
#   make pta_fw PTM_B=1     the broadside tile: the same eight
#   make pta_fw             the digital array, which refuses every impairment
#
# The harness is told which of the three it was built as (PTA_BUILD) and holds
# the identity words to it.  It used to decide that from a macro nothing
# defined, so the tile builds were never checked for having a tile.
#
# Three things had to be fixed before this could pass, and none of them was the
# register block:
#
#   * the CPU deadlocked.  A multiply finishing into a stalled pipeline loses
#     its result and restarts, and a store in MEM stalls it for ever -- see
#     doc/m_extension_result_hold.md and `make mul_store`.
#   * C cannot be cleared from the CPU.  c930_l2.sv records a sharer on a read
#     fill and drops the line on a write, so a line the CPU has written is one
#     the L2 no longer tracks: the NPU DMA's write to it invalidates nobody and
#     the CPU reads its own stale value.  This test only ever reads C.
#   * PTA_CAL_CFG.amp is an absolute bit position, valid only in
#     [DIN_W - B_a, DIN_W - 2], and no register reports DIN_W.  The bench's 6 is
#     right for its 8-bit tile and refused by this SoC's 16-bit one, so the
#     firmware finds one the tile accepts the way a driver would have to.
#
# `make npu` checks the same seven things over AXI-Lite (tb_c930_npu.sv's
# test_pta_regs); this is the same seven driven by a RISC-V program through the
# crossbar, the D-cache and the DMA, which is what a driver does.
# ---------------------------------------------------------------------------
PTA_SW_ELF := sw/pta_test.elf
PTA_SW_BIN := sw/pta_test.bin
PTA_SW_HEX := sw/pta_prog.hex

$(PTA_SW_ELF): sw/start.S sw/pta_test.c sw/c930_npu_driver.c sw/c930_npu_driver.h sw/link_tile.ld
	$(GCC) -march=rv64ima -mabi=lp64 -Os -ffreestanding -nostdlib \
	  -fno-builtin -T sw/link_tile.ld -Wl,--build-id=none \
	  -o $@ sw/start.S sw/pta_test.c sw/c930_npu_driver.c

$(PTA_SW_BIN): $(PTA_SW_ELF)
	$(OBJCOPY) -O binary $< $@

$(PTA_SW_HEX): $(PTA_SW_BIN) sw/bin2hex.py
	$(PYTHON) sw/bin2hex.py $(PTA_SW_BIN) $(PTA_SW_HEX)

pta_fw: $(PTA_SW_HEX) verilate-soc4
	@bash synth_xilinx/build_soc4_verilator_wsl.sh run pta $(VERIL4_OUT) \
	  "PTA_FW=$(PTA_SW_HEX) PTA_BUILD=$(if $(filter 1,$(PTM_B)),ptm_b,$(if $(filter 1,$(PTM_C)),ptm_c,array))"

# ---------------------------------------------------------------------------
# C4(c): section 6.2's sweep, on the SoC, driven by a RISC-V program.
#
# Four points -- TO-1ms, TO-10us, EO-scan, EO-res -- each setting PTA_TW, PTA_TS
# and MB's PTA_CTRL modes through MMIO, then reporting core cycles, the DMA's busy
# cycles, weight movement, shots and programmings.  EO-res is measured rather than
# modelled, which is what this step was waiting on MB for.
#
# The shape is this SoC's NPU (MAX_M=8, MAX_K=16, MAX_N=12), not section 6.2's
# M=64 N=8 K=256, which this build cannot be asked for at all -- the same gap
# section 6.1 records.  What carries over is the points, which are ratios.
# ---------------------------------------------------------------------------
SWP_SW_ELF := sw/pta_sweep.elf
SWP_SW_BIN := sw/pta_sweep.bin
SWP_SW_HEX := sw/pta_sweep_prog.hex

$(SWP_SW_ELF): sw/start.S sw/pta_sweep.c sw/c930_npu_driver.c sw/c930_npu_driver.h sw/link_tile.ld
	$(GCC) -march=rv64ima -mabi=lp64 -Os -ffreestanding -nostdlib \
	  -fno-builtin -T sw/link_tile.ld -Wl,--build-id=none \
	  -o $@ sw/start.S sw/pta_sweep.c sw/c930_npu_driver.c

$(SWP_SW_BIN): $(SWP_SW_ELF)
	$(OBJCOPY) -O binary $< $@

$(SWP_SW_HEX): $(SWP_SW_BIN) sw/bin2hex.py
	$(PYTHON) sw/bin2hex.py $(SWP_SW_BIN) $(SWP_SW_HEX)

# ---------------------------------------------------------------------------
# The L2 directory's blind spot.  A line the CPU has written leaves the
# directory, so a later DMA write to it invalidates nobody and the CPU reads its
# own stale value -- which is what cost C4(a) its firmware half.  The rule
# "firmware must not write a buffer the accelerator writes" has lived in comments
# in two firmwares since; this is it as a test.
# ---------------------------------------------------------------------------
L2C_SW_ELF := sw/l2_coh_test.elf
L2C_SW_BIN := sw/l2_coh_test.bin
L2C_SW_HEX := sw/l2_coh_prog.hex

$(L2C_SW_ELF): sw/start.S sw/l2_coh_test.c sw/c930_npu_driver.c sw/c930_npu_driver.h sw/link_tile.ld
	$(GCC) -march=rv64ima -mabi=lp64 -Os -ffreestanding -nostdlib \
	  -fno-builtin -T sw/link_tile.ld -Wl,--build-id=none \
	  -o $@ sw/start.S sw/l2_coh_test.c sw/c930_npu_driver.c

$(L2C_SW_BIN): $(L2C_SW_ELF)
	$(OBJCOPY) -O binary $< $@

$(L2C_SW_HEX): $(L2C_SW_BIN) sw/bin2hex.py
	$(PYTHON) sw/bin2hex.py $(L2C_SW_BIN) $(L2C_SW_HEX)

.PHONY: l2_coh
l2_coh: $(L2C_SW_HEX) verilate-soc4
	@bash synth_xilinx/build_soc4_verilator_wsl.sh run l2coh $(VERIL4_OUT) \
	  "PTA_FW=$(L2C_SW_HEX)"

.PHONY: pta_sweep
pta_sweep: $(SWP_SW_HEX) verilate-soc4
	@bash synth_xilinx/build_soc4_verilator_wsl.sh run sweep $(VERIL4_OUT)

# ---------------------------------------------------------------------------
# F2 (grxcp pta_program_plan.md, track F): the feed's options at the Pockels
# points, measured on the SoC.  EO-scan and EO-res, each with the feed as built
# (PF1 during compute, PF2 during the previous writeback) and with
# PTA_CTRL.STAGE_A, which reads all of A before launch and turns both prefetches
# off.  Each regime at Q = 1, where every per-GEMM counter is exact, and at
# Q = 4, where the wall clock prices what queueing buys.
#
# PTM_B=1 is the point: with PTM-C's 64-cycle drain the fetch finishes in the
# drain's shadow and every feed option measures the same, which is why F2 had to
# wait for SoC-B.  Run it on PTM-C as well and the options should converge.
# ---------------------------------------------------------------------------
FD_SW_ELF := sw/pta_feed.elf
FD_SW_BIN := sw/pta_feed.bin
FD_SW_HEX := sw/pta_feed_prog.hex

# _zicsr, which the other firmwares do not ask for: this one reads the CPU's
# cycle counter (CSR 0xC00) to time a whole batch, and at plain rv64ima the
# assembler rejects csrr as an unknown opcode.  The core has always implemented
# it (riscv_core_csr_unit.sv); npu_test.c reaches its CSRs by .word encoding for
# want of this flag.
$(FD_SW_ELF): sw/start.S sw/pta_feed.c sw/c930_npu_driver.c sw/c930_npu_driver.h sw/link_tile.ld
	$(GCC) -march=rv64ima_zicsr -mabi=lp64 -Os -ffreestanding -nostdlib \
	  -fno-builtin -T sw/link_tile.ld -Wl,--build-id=none \
	  -o $@ sw/start.S sw/pta_feed.c sw/c930_npu_driver.c

$(FD_SW_BIN): $(FD_SW_ELF)
	$(OBJCOPY) -O binary $< $@

$(FD_SW_HEX): $(FD_SW_BIN) sw/bin2hex.py
	$(PYTHON) sw/bin2hex.py $(FD_SW_BIN) $(FD_SW_HEX)

.PHONY: pta_feed
pta_feed: $(FD_SW_HEX) verilate-soc4
	@bash synth_xilinx/build_soc4_verilator_wsl.sh run feed $(VERIL4_OUT) \
	  "PTA_FW=$(FD_SW_HEX)"

# ---------------------------------------------------------------------------
# A-CSR: S_ACT reached from the host (doc/npu_act_stage_design_note.md 4, 7.4)
#
# sw/act_csr.c drives the whole activation through the register block -- the
# 1025-breakpoint table and the per-column scales through the indirect window at
# IADDR/IDATA, the configuration through the four scalar words -- and then repeats
# what gate A1 checks in the core bench: with the identity table and unit scales,
# C must come back exactly as it does with S_ACT disabled.
#
# Eleven points, every one PASS/FAIL.  The six that need firmware rather than the
# core bench are the ones about the window itself: the auto-increment is
# write-only, an index past NUM_COLS is dropped, the table is unreadable from the
# host, a breakpoint write while the core runs is dropped, REQUANT rides the queue
# entry, and r_j = 65536 wraps to zero.
#
#   make act_csr
# ---------------------------------------------------------------------------
AC_SW_ELF := sw/act_csr.elf
AC_SW_BIN := sw/act_csr.bin
AC_SW_HEX := sw/act_csr_prog.hex

$(AC_SW_ELF): sw/start.S sw/act_csr.c sw/c930_npu_driver.c sw/c930_npu_driver.h sw/link_tile.ld
	$(GCC) -march=rv64ima -mabi=lp64 -Os -ffreestanding -nostdlib \
	  -fno-builtin -T sw/link_tile.ld -Wl,--build-id=none \
	  -o $@ sw/start.S sw/act_csr.c sw/c930_npu_driver.c

$(AC_SW_BIN): $(AC_SW_ELF)
	$(OBJCOPY) -O binary $< $@

$(AC_SW_HEX): $(AC_SW_BIN) sw/bin2hex.py
	$(PYTHON) sw/bin2hex.py $(AC_SW_BIN) $(AC_SW_HEX)

.PHONY: act_csr
act_csr: $(AC_SW_HEX) verilate-soc4
	@bash synth_xilinx/build_soc4_verilator_wsl.sh run act $(VERIL4_OUT) \
	  "PTA_FW=$(AC_SW_HEX)"

# ---------------------------------------------------------------------------
# G0: the error model's conformance suite (grxcp pta_program_plan.md, track G)
#
# sim/pta_tile_model.c is already vendorable -- C99 with <stdint.h> and
# <stdlib.h> and nothing else, as decision D1 asked -- but a header another
# repository can compile is not a contract it can be held to.  sim/pta_vectors.txt
# is that contract: a deterministic file the gated model emits, which any
# implementation of the error model must reproduce bit for bit.
#
# The chain, and why it has three links:
#   `make core_pta_gates` holds rtl/pta/c930_ptm_c.sv to sim/pta_tile_model.c,
#   `make pta_vectors`    emits that model's answers into a committed file,
#   `make pta_vectors_check` holds the file to the model, and checks that the
#                         suite is not vacuous.
# A vendoring repository runs the third link with a C compiler and nothing else:
# no Verilator, no RTL, no Windows-plus-WSL build.
#
# The check does four things, and only the first is a diff: the committed file
# still reproduces; the clear case equals a plain integer GEMM computed
# independently; no case is identical to the clear case (a case whose impairment
# changes nothing cannot catch a copy that ignores it); and every two-GEMM case
# moves between its GEMMs, since drift is device state and that is the only way
# to catch a copy that resets per GEMM.
#
#   make pta_vectors          regenerate sim/pta_vectors.txt
#   make pta_vectors_check    the committed file still holds
#   make core_pta_gates       the RTL against the model, which is why to believe it
# ---------------------------------------------------------------------------
# gcc is not on the Windows PATH here -- it is in WSL, which is why
# build_core_verilator_wsl.sh exists -- so the two programs are built and run
# there.  The vector FILE is portable; only this build is host-specific, and
# HOST_CC still overrides on a host where gcc is native.
HOST_CC   ?= gcc
VEC_DIR   := build/pta_vectors
VEC_FILE  := sim/pta_vectors.txt
VEC_CFLAGS := -std=c99 -Wall -Wextra -O2 -Isim

.PHONY: pta_vectors pta_vectors_check core_pta_gates
pta_vectors:
	@wsl.exe -e bash -c "mkdir -p $(VEC_DIR) && \
	  $(HOST_CC) $(VEC_CFLAGS) -o $(VEC_DIR)/pta_vectors \
	    sim/pta_vectors.c sim/pta_tile_model.c && \
	  ./$(VEC_DIR)/pta_vectors $(VEC_FILE)"

pta_vectors_check:
	@wsl.exe -e bash -c "mkdir -p $(VEC_DIR) && \
	  $(HOST_CC) $(VEC_CFLAGS) -o $(VEC_DIR)/pta_vectors_check \
	    sim/pta_vectors_check.c sim/pta_tile_model.c && \
	  ./$(VEC_DIR)/pta_vectors_check $(VEC_FILE)"

# The P gates, which are why the model is worth vendoring.  The PTM-C build
# lands in build/ptm_c/verilator_core, NOT build/verilator_core -- running the
# digital-array binary with --tile ptm_c hangs waiting for a tile that is not
# there, which is easy to do by hand and is the reason this target exists.
core_pta_gates:
	@bash sim/build_core_verilator_wsl.sh PTM_C=1
	@wsl.exe -e bash -c "\
	  for m in directed quant thermal shot prog drift xtalk all refuse; do \
	    echo \"=== --pta \$$m\"; \
	    ./build/ptm_c/verilator_core/tb_core_verilator --tile ptm_c --pta \$$m \
	      | tail -3; \
	  done"

# ---------------------------------------------------------------------------
# Standalone NPU DPI shim for grxcp (pure C, no Verilator dependency)
# ---------------------------------------------------------------------------
NPU_DPI_OBJ := $(BUILD_DIR)/npu_dpi_shim.o
NPU_DPI_LIB := $(BUILD_DIR)/libnpu_dpi_shim.a

$(NPU_DPI_OBJ): sim/npu_dpi_shim.c sim/npu_dpi_shim.h
	@mkdir -p $(BUILD_DIR)
	$(HOST_CC) -c -Wall -Wextra -fPIC -o $@ sim/npu_dpi_shim.c

$(NPU_DPI_LIB): $(NPU_DPI_OBJ)
	rcs $@ $<

npu-shim: $(NPU_DPI_LIB)
	@echo "Built $(NPU_DPI_LIB)"
	@echo "Link with: -L$(BUILD_DIR) -lnpu_dpi_shim"
	@echo "Include:   sim/npu_dpi_shim.h"

# The shim's own tests, in both builds, and that each still compiles clean under
# the flags grxcp vendors it with.  The smoke test had no target and was run by
# hand when the shim changed, which is how a model stops being checked.
#
#   the array build   sim/test_grxcp_fixes.c, the shim alone
#   the tile build    sim/test_shim_pta.c, with -DNPU_DPI_WITH_PTA and
#                     pta_tile_model.c behind the registers: every impaired GEMM
#                     the shim returns is compared with pta_gemm() called
#                     directly, on a device taken through the same history
#
# The compiler is WSL's, as it is for the vector check above.
SHIM_DIR    := build/shim
SHIM_CFLAGS := -std=c99 -O1 -Wall -Wextra -Wpedantic -Werror

shim_test:
	@wsl.exe -e bash -c "mkdir -p $(SHIM_DIR) && \
	  $(HOST_CC) $(SHIM_CFLAGS) -c sim/npu_dpi_shim.c -o $(SHIM_DIR)/npu_dpi_shim.o && \
	  $(HOST_CC) $(SHIM_CFLAGS) -DNPU_DPI_WITH_PTA -Isim \
	    -c sim/npu_dpi_shim.c -o $(SHIM_DIR)/npu_dpi_shim_pta.o && \
	  $(HOST_CC) -O1 -Wall -Wextra -Isim -o $(SHIM_DIR)/test_grxcp_fixes \
	    sim/test_grxcp_fixes.c sim/npu_dpi_shim.c && \
	  ./$(SHIM_DIR)/test_grxcp_fixes && \
	  $(HOST_CC) -std=c99 -O1 -Wall -Wextra -DNPU_DPI_WITH_PTA -Isim \
	    -o $(SHIM_DIR)/test_shim_pta \
	    sim/test_shim_pta.c sim/npu_dpi_shim.c sim/pta_tile_model.c && \
	  ./$(SHIM_DIR)/test_shim_pta"

.PHONY: shim_test

# The G3/G4 shared header and the tiling library's runtime limits, checked on
# the host.  Both compile sources a driver vendors; neither needs Verilator.
# The firmware itself is cross-built separately (sw/firmware).
BULK_DIR := build/bulk

bulk_test:
	@wsl.exe -e bash -c "mkdir -p $(BULK_DIR) && \
	  $(HOST_CC) -std=c99 -O1 -Wall -Wextra -Wpedantic -Werror -Isw/firmware \
	    -o $(BULK_DIR)/test_grx_bulk sim/test_grx_bulk.c && \
	  ./$(BULK_DIR)/test_grx_bulk && \
	  $(HOST_CC) -std=c99 -O1 -Wall -Wextra -Isim -Isw \
	    -o $(BULK_DIR)/npu_tile_limits_test \
	    sw/npu_tile_limits_test.c sw/npu_tile.c sim/npu_dpi_shim.c && \
	  ./$(BULK_DIR)/npu_tile_limits_test"

.PHONY: bulk_test

# ---------------------------------------------------------------------------
# Gate C1(a)'s harness's own self-test (sim/pta_mnist.c), which needs no MNIST:
# sim/pta_mnist.sh runs `pta_mnist selftest` before it trains anything, and this
# is how to run it without the data.  Its check 3b is the seed sequence: every
# issued tile command's PTA_SEED, in order, against the normative derivation of
# grxcp's baseline section 7 (docs/designs/pta_fotonix_baseline.md), with the
# calibration phase's base pinned -- so an index that restarts, a calibration
# that stops numbering, or a base that moves is a red line and not a run whose
# numbers quietly changed.
#
#   make pta_mnist_selftest   the self-test, check 3b included
#   make pta_seed_seq_check   the four mutations that check 3b must catch
# ---------------------------------------------------------------------------
PTAM_DIR := build/pta_mnist_selftest

.PHONY: pta_mnist_selftest pta_seed_seq_check
pta_mnist_selftest:
	@wsl.exe -e bash -c "mkdir -p $(PTAM_DIR) && \
	  $(HOST_CC) -O2 -std=c99 -Wall -Wextra -pedantic -Isim \
	    -o $(PTAM_DIR)/pta_mnist sim/pta_mnist.c sim/pta_tile_model.c -lm && \
	  ./$(PTAM_DIR)/pta_mnist selftest"

pta_seed_seq_check:
	@wsl.exe -e bash -c "python3 sim/pta_seed_seq_mutants.py"

clean:
	rm -rf $(BUILD_DIR)
	rm -f $(SW_ELF) $(SW_BIN) $(SW_HEX)
	rm -f $(TILE_SW_ELF) $(TILE_SW_BIN) $(TILE_SW_HEX)
	rm -f $(DRV_SW_ELF) $(DRV_SW_BIN) $(DRV_SW_HEX)
	rm -f sw/mul_store_test*.elf sw/mul_store_test*.bin sw/mul_store_prog*.hex
	rm -f $(AC_SW_ELF) $(AC_SW_BIN) $(AC_SW_HEX)
	rm -rf $(VEC_DIR)
