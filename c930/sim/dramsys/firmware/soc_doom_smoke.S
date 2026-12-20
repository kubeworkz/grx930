// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Gridworkz
//
// Permanent 320x200 Doom-mode smoke test.
//
// The hex image carries a sentinel at 0x0010_0000 so loading it covers
// firmware images larger than 64 KB. The test WAD is preloaded at
// 0x0080_0000 with size 70001 bytes: the first four bytes are "IWAD" and the
// last byte is 0xA5.
//
// The firmware builds a 320x200 8-bit-index framebuffer at 0x0002_0000 with a
// 256-entry palette at 0x0001_FC00. Background colour: palette 1 (red) when
// the sentinel and WAD checks pass, palette 2 (green) when the sentinel check
// fails, and palette 3 (blue) when the WAD check fails.
//
// It waits for four host key events, logs each event at 0x8F30, draws a 16x16
// block at x = 16 * event index, y = 16, and publishes a frame. Palette
// entries 4..11 are a grey ramp selected by bits [10:8] of the event. After
// the CPU cycle counter passes 520000, it writes the result block at 0x8F00:
// "DOOM" tag, event count, status flags at +0x20 (bit 0 sentinel, bit 1 WAD
// header, bit 2 WAD tail), and PASS/FAIL at +0x10.

        .section .text
        .globl _start
        .option norvc

_start:
        // Clear the 256-entry palette at 0x0001_FC00.
        li      t0, 0x0001FC00
        li      t1, 256
1:
        sw      zero, 0(t0)
        addi    t0, t0, 4
        addi    t1, t1, -1
        bnez    t1, 1b

        // Palette 1..3: red, green, blue. 4..11: grey ramp that encodes bits
        // [10:8] of each keyboard event.
        li      t0, 0x0001FC00
        li      t1, 0x00FF0000
        sw      t1, 4(t0)
        li      t1, 0x0000FF00
        sw      t1, 8(t0)
        li      t1, 0x000000FF
        sw      t1, 12(t0)
        li      t1, 0x101010
        sw      t1, 16(t0)
        li      t1, 0x202020
        sw      t1, 20(t0)
        li      t1, 0x303030
        sw      t1, 24(t0)
        li      t1, 0x404040
        sw      t1, 28(t0)
        li      t1, 0x505050
        sw      t1, 32(t0)
        li      t1, 0x606060
        sw      t1, 36(t0)
        li      t1, 0x707070
        sw      t1, 40(t0)
        li      t1, 0x808080
        sw      t1, 44(t0)

        // Status flags: bit 0 sentinel, bit 1 WAD header, bit 2 WAD tail.
        li      s4, 0
        li      t0, 0x00100000
        ld      t1, 0(t0)
        li      t2, 0x1122334455667788
        bne     t1, t2, check_wad
        ori     s4, s4, 1
check_wad:
        li      t0, 0x00800000
        lw      t1, 0(t0)
        li      t2, 0x44415749
        bne     t1, t2, check_wad_tail
        ori     s4, s4, 2
check_wad_tail:
        li      t0, 0x00811170
        lbu     t1, 0(t0)
        li      t2, 0xA5
        bne     t1, t2, choose_bg
        ori     s4, s4, 4
choose_bg:
        li      s0, 1
        andi    t1, s4, 1
        beqz    t1, sentinel_bad
        li      t0, 7
        beq     s4, t0, fill_screen
        li      s0, 3
        j       fill_screen
sentinel_bad:
        li      s0, 2

fill_screen:
        li      t0, 0x00020000
        li      t2, 8000
        li      t5, 0x0101010101010101
        mul     t3, s0, t5
1:
        sd      t3, 0(t0)
        addi    t0, t0, 8
        addi    t2, t2, -1
        bnez    t2, 1b

        li      s2, 0x40002000
        li      t0, 0x00020000
        sw      t0, 0x08(s2)
        li      t0, 0x0001FC00
        sw      t0, 0x0C(s2)
        li      t0, 320
        sw      t0, 0x10(s2)
        li      t0, 200
        sw      t0, 0x14(s2)
        li      t0, 320
        sw      t0, 0x18(s2)
        li      t0, 1
        sw      t0, 0x00(s2)
        sw      t0, 0x1C(s2)

        li      s1, 0x40003000
        li      s3, 0
key_loop:
        lw      t0, 0(s1)
        andi    t0, t0, 1
        beqz    t0, key_loop
        lw      t1, 4(s1)
        li      t0, 0x8F30
        slli    t5, s3, 2
        add     t0, t0, t5
        sw      t1, 0(t0)
        srli    t2, t1, 8
        andi    t2, t2, 7
        addi    t2, t2, 4
        li      t3, 16
        mul     t4, s3, t3
        li      t0, 0x00021400
        add     t0, t0, t4
        li      t5, 16
1:
        mv      t6, t0
        li      a0, 16
2:
        sb      t2, 0(t6)
        addi    t6, t6, 1
        addi    a0, a0, -1
        bnez    a0, 2b
        addi    t0, t0, 320
        addi    t5, t5, -1
        bnez    t5, 1b
        addi    s3, s3, 1
        li      t0, 1
        sw      t0, 0x1C(s2)
        li      t0, 4
        blt     s3, t0, key_loop

        // Hold the run past 500,000 cycles before reporting.
        li      t1, 520000
wait_cycles:
        rdcycle t0
        bltu    t0, t1, wait_cycles

        li      t0, 0x8F00
        li      t1, 0x4D4F4F44          // "DOOM"
        sd      t1, 0(t0)
        li      t1, 4
        sd      t1, 8(t0)
        sd      s4, 32(t0)
        li      t2, 7
        li      t1, 0x4641494C          // "FAIL"
        bne     s4, t2, write_marker
        li      t1, 0x50415353          // "PASS"
write_marker:
        sd      t1, 16(t0)
done:
        j       done
