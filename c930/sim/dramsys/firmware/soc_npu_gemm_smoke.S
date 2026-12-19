// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Gridworkz
//
// NPU GEMM smoke firmware for the SoC DRAMSys test.
//
// The testbench preloads A (3x12 INT8 at 0xA000) and B (12x3 INT8 at
// 0xA030) in DRAMSys backing memory. This firmware programs the NPU CSRs for
// a 3x3x12 INT8 GEMM with C at 0xA078, starts the NPU, polls STATUS, and
// writes an NPUG/PASS (or NPUG/FAIL) marker at 0x8F00.

        .section .text
        .globl _start
        .option norvc

_start:
        li      t0, 0x40000000          // NPU CSR base
        li      t1, 3
        sw      t1, 0x08(t0)            // DIM_M
        sw      t1, 0x0C(t0)            // DIM_N
        li      t1, 12
        sw      t1, 0x10(t0)            // DIM_K
        li      t1, 0xA000
        sw      t1, 0x14(t0)            // A_BASE
        li      t1, 0xA030
        sw      t1, 0x18(t0)            // B_BASE
        li      t1, 0xA078
        sw      t1, 0x1C(t0)            // C_BASE
        sw      zero, 0x20(t0)          // PREC = INT8
        lw      t2, 0x20(t0)            // read-back barrier before START
        li      t1, 1
        sw      t1, 0x00(t0)            // CTRL = START

poll:
        lw      t3, 0x04(t0)            // STATUS: [2]=error [1]=done [0]=busy
        andi    t4, t3, 4
        bnez    t4, failed
        andi    t4, t3, 2
        bnez    t4, passed
        j       poll

passed:
        li      t5, 0x8F00
        li      t6, 0x4E505547          // "NPUG"
        sw      t6, 0(t5)
        sw      t3, 4(t5)
        li      t6, 0x50415353          // "PASS"
        sw      t6, 16(t5)
1:
        j       1b

failed:
        li      t5, 0x8F00
        li      t6, 0x4E505547          // "NPUG"
        sw      t6, 0(t5)
        sw      t3, 4(t5)
        li      t6, 0x4641494C          // "FAIL"
        sw      t6, 16(t5)
2:
        j       2b
