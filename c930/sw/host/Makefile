# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Gridworkz
# -----------------------------------------------------------------------------
# Makefile -- route A's host-side driver (c930/sw/host).
#
#   make          build libgrx_npu.a and the acceptance tests
#   make test     run A1 and A3/A4, A5 and A6 against sim/npu_dpi_shim.c,
#                 then U1-U6 and I2-I4 against a simulated firmware on a pty
#   make clean
#
# The driver is Linux userspace C99.  Neither suite needs a board: A1 runs
# against the register-accurate shim, and U1-U6 fork the firmware onto the
# master side of a pty (tests/uart_fw_sim.c).  The pty has no baud rate, so
# the UART runs are protocol tests, not timing measurements.
# -----------------------------------------------------------------------------

CC ?= cc
AR ?= ar

SIM   := ../../sim
SW    := ..
FW    := ../firmware
BUILD := build

CFLAGS := -std=c99 -O2 -Wall -Wextra -Wpedantic -Werror \
          -I. -I$(SW) -I$(FW) -I$(SIM)

# The shim is existing code and is not held to this Makefile's Werror.
SHIM_CFLAGS := -std=c99 -O2 -Wall -Wextra -I$(SIM)

# Every object depends on these: a stale object built against an older
# grx_npu.h has the transport's function pointers at the wrong offsets.
HDRS := grx_npu.h grx_uart.h grx_dpi.h tests/uart_fw_sim.h $(FW)/grx_bulk.h

LIB_SRCS := grx_npu.c grx_csr.c grx_dpi.c grx_uart.c
LIB_OBJS := $(addprefix $(BUILD)/,$(LIB_SRCS:.c=.o))
LIB      := $(BUILD)/libgrx_npu.a
SHIM     := $(BUILD)/npu_dpi_shim.o
TEST_A1  := $(BUILD)/test_a1
TEST_A3  := $(BUILD)/test_a3_batch
TEST_A5  := $(BUILD)/test_a5_bounds
TEST_A6  := $(BUILD)/test_a6_error
TEST_U   := $(BUILD)/test_u_uart
TEST_I   := $(BUILD)/test_i_gemm_cmd

.PHONY: all test clean

all: $(TEST_A1) $(TEST_A3) $(TEST_A5) $(TEST_A6) $(TEST_U) $(TEST_I)

$(BUILD):
	mkdir -p $(BUILD)

$(BUILD)/%.o: %.c $(HDRS) | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(SHIM): $(SIM)/npu_dpi_shim.c | $(BUILD)
	$(CC) $(SHIM_CFLAGS) -c $< -o $@

$(LIB): $(LIB_OBJS)
	$(AR) rcs $@ $^

$(TEST_A1): tests/test_a1.c $(LIB) $(SHIM) $(HDRS)
	$(CC) $(CFLAGS) tests/test_a1.c $(LIB) $(SHIM) -o $@

$(TEST_A3): tests/test_a3_batch.c $(LIB) $(SHIM) $(HDRS)
	$(CC) $(CFLAGS) tests/test_a3_batch.c $(LIB) $(SHIM) -o $@

$(TEST_A5): tests/test_a5_bounds.c $(LIB) $(SHIM) $(HDRS)
	$(CC) $(CFLAGS) tests/test_a5_bounds.c $(LIB) $(SHIM) -o $@

$(TEST_A6): tests/test_a6_error.c $(LIB) $(SHIM) $(HDRS)
	$(CC) $(CFLAGS) tests/test_a6_error.c $(LIB) $(SHIM) -o $@

# The UART tests do not link the shim: nothing they call is a DPI symbol.
$(TEST_U): tests/test_u1_uart.c tests/uart_fw_sim.c $(LIB) $(HDRS)
	$(CC) $(CFLAGS) tests/test_u1_uart.c tests/uart_fw_sim.c $(LIB) -o $@

$(TEST_I): tests/test_i1_gemm_cmd.c tests/uart_fw_sim.c $(LIB) $(HDRS)
	$(CC) $(CFLAGS) tests/test_i1_gemm_cmd.c tests/uart_fw_sim.c $(LIB) -o $@

test: $(TEST_A1) $(TEST_A3) $(TEST_A5) $(TEST_A6) $(TEST_U) $(TEST_I)
	./$(TEST_A1)
	./$(TEST_A3)
	./$(TEST_A5)
	./$(TEST_A6)
	./$(TEST_U)
	./$(TEST_I)

clean:
	rm -rf $(BUILD)
