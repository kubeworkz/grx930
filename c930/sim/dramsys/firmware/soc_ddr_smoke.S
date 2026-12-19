// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Gridworkz
//
// Minimal bare-metal RV64 test for the SoC DDR smoke test.
//
// The testbench preloads eight 64-bit words at 0x9000 in DRAMSys backing
// memory. The CPU loads them through the SoC fabric, writes XORed copies to
// 0x8800, does byte and word stores at 0x8F40/0x8F48 to exercise partial
// strobes, then writes a checksum and PASS marker at 0x8F00.

        .section .text
        .globl _start
        .option norvc

_start:
        li      t0, 0x9000              // input words
        li      t1, 0x8800              // output words
        li      t2, 0x0123456789ABCDEF
        li      t3, 8
        li      a0, 0                   // checksum

1:
        ld      a1, 0(t0)
        xor     a2, a1, t2
        sd      a2, 0(t1)
        add     a0, a0, a2
        addi    t0, t0, 8
        addi    t1, t1, 8
        addi    t3, t3, -1
        bnez    t3, 1b

        li      t0, 0x8F40
        li      a1, 0xA5
        sb      a1, 0(t0)

        li      t0, 0x8F48
        li      a1, 0x5A5A1234
        sw      a1, 0(t0)

        li      t0, 0x8F00
        li      a1, 0x534F4353          // "SOCS"
        sd      a1, 0(t0)
        sd      a0, 8(t0)
        li      a1, 0x50415353          // "PASS"
        sd      a1, 16(t0)

2:
        j       2b
