// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Gridworkz
//
// Minimal bare-metal RV64 test for the SoC DDR smoke test.
//
// The testbench preloads eight 64-bit words at 0x9000 in DRAMSys backing
// memory. The CPU loads them through the SoC fabric, writes XORed copies to
// 0x8800, does byte and word stores at 0x8F40/0x8F48 to exercise partial
// strobes, checks the widened DDR window at 0x0001_0000 (old Boot ROM
// address) and 0x0080_0000/0x0080_0100, then writes a checksum and PASS
// marker at 0x8F00.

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

        // Widened DDR window: the old Boot ROM address is now DRAM, and
        // 0x0080_0000 lies well above the old 64 KB limit.
        li      t0, 0x00010000
        li      t1, 0x1122334455667788
        sd      t1, 0(t0)
        ld      a1, 0(t0)
        bne     a1, t1, fail

        li      t0, 0x00800000
        li      t1, 0x99AABBCCDDEEFF00
        sd      t1, 0(t0)
        ld      a1, 0(t0)
        bne     a1, t1, fail

        // Read the sentinel the testbench preloads at 0x0080_0100.
        li      t0, 0x00800100
        ld      a1, 0(t0)
        li      t2, 0x0123456789ABCDEF
        xor     a2, a1, t2
        li      t0, 0x8F20
        sd      a2, 0(t0)

        li      t0, 0x8F00
        li      a1, 0x534F4353          // "SOCS"
        sd      a1, 0(t0)
        sd      a0, 8(t0)
        li      a1, 0x50415353          // "PASS"
        sd      a1, 16(t0)

2:
        j       2b

fail:
        li      t0, 0x8F00
        li      a1, 0x534F4353          // "SOCS"
        sd      a1, 0(t0)
        li      a1, 0x4641494C          // "FAIL"
        sd      a1, 16(t0)
3:
        j       3b
