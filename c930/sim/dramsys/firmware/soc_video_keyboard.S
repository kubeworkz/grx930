// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Gridworkz
//
// Minimal bare-metal RV64 test for the simulation virtual display and host
// keyboard input.
//
// The firmware draws 8 horizontal colour bands into a 64x32 8-bit-index
// framebuffer at 0x0002_0000 using a 16-entry palette at 0x0001_FC00, enables
// the video controller at 0x4000_2000, and writes FRAME to publish the first
// frame. It then waits for three host key events from the keyboard controller
// at 0x4000_3000. Each event draws an 8x8 block at x=8, 16, 24 and publishes a
// new frame. The key events are logged at 0x8F30 and the result is written at
// 0x8F00: "VIDK" tag, event count, then PASS/FAIL marker at +0x10.

        .section .text
        .globl _start
        .option norvc

_start:
        // Palette entries 0..15 (0x00RRGGBB) at 0x0001_FC00.
        li      t0, 0x0001FC00
        li      t1, 0x000000
        sw      t1, 0x00(t0)
        li      t1, 0xFF0000
        sw      t1, 0x04(t0)
        li      t1, 0x00FF00
        sw      t1, 0x08(t0)
        li      t1, 0x0000FF
        sw      t1, 0x0C(t0)
        li      t1, 0xFFFF00
        sw      t1, 0x10(t0)
        li      t1, 0x00FFFF
        sw      t1, 0x14(t0)
        li      t1, 0xFF00FF
        sw      t1, 0x18(t0)
        li      t1, 0xFFFFFF
        sw      t1, 0x1C(t0)
        li      t1, 0x404040
        sw      t1, 0x20(t0)
        li      t1, 0x00FF80
        sw      t1, 0x24(t0)
        li      t1, 0xCC6600
        sw      t1, 0x28(t0)
        li      t1, 0xFF8000
        sw      t1, 0x2C(t0)
        li      t1, 0x0080FF
        sw      t1, 0x30(t0)
        li      t1, 0x8000FF
        sw      t1, 0x34(t0)
        li      t1, 0x808080
        sw      t1, 0x38(t0)
        li      t1, 0x80FF80
        sw      t1, 0x3C(t0)

        // Fill the 64x32 framebuffer at 0x0002_0000 with 8 bands of 4 rows.
        li      t0, 0x00020000
        li      t1, 0                   // row
        li      t2, 32
        li      t5, 0x0101010101010101
fill_row:
        srli    t3, t1, 2
        andi    t3, t3, 7               // palette index = (row >> 2) & 7
        mul     t3, t3, t5              // replicate the index into 8 bytes
        li      t4, 8                   // 8 doublewords per 64-byte row
fill_word:
        sd      t3, 0(t0)
        addi    t0, t0, 8
        addi    t4, t4, -1
        bnez    t4, fill_word
        addi    t1, t1, 1
        blt     t1, t2, fill_row

        // Program and enable the video controller at 0x4000_2000.
        li      t0, 0x40002000
        li      t1, 0x00020000
        sw      t1, 0x08(t0)            // FB_BASE
        li      t1, 0x0001FC00
        sw      t1, 0x0C(t0)            // PALETTE_BASE
        li      t1, 64
        sw      t1, 0x10(t0)            // WIDTH
        li      t1, 32
        sw      t1, 0x14(t0)            // HEIGHT
        li      t1, 64
        sw      t1, 0x18(t0)            // STRIDE
        li      t1, 1
        sw      t1, 0x00(t0)            // CTRL: enable
        lw      t2, 0x04(t0)            // STATUS must report enable
        andi    t2, t2, 1
        beqz    t2, fail
        sw      t1, 0x1C(t0)            // FRAME: publish frame 0

        // Event 0: 'A' pressed, block at x=8.
        call    wait_key
        li      t0, 0x8F30
        sw      a0, 0(t0)               // key log[0]
        li      t1, 0x00000141
        bne     a0, t1, fail
        andi    a2, a0, 7
        addi    a2, a2, 8               // palette index = 8 + (event & 7)
        li      a1, 8
        call    draw_block
        call    publish_frame

        // Event 1: 'A' released, block at x=16.
        call    wait_key
        li      t0, 0x8F30
        sw      a0, 4(t0)               // key log[1]
        li      t1, 0x00000041
        bne     a0, t1, fail
        andi    a2, a0, 7
        addi    a2, a2, 8
        li      a1, 16
        call    draw_block
        call    publish_frame

        // Event 2: extended key 0x74 pressed, block at x=24.
        call    wait_key
        li      t0, 0x8F30
        sw      a0, 8(t0)               // key log[2]
        li      t1, 0x00000374
        bne     a0, t1, fail
        andi    a2, a0, 7
        addi    a2, a2, 8
        li      a1, 24
        call    draw_block
        call    publish_frame

        // Read back the frame count (4 published frames).
        li      t0, 0x40002000
        lw      t2, 0x1C(t0)
        li      t1, 0x8F20
        sw      t2, 0(t1)

        // Result block at 0x8F00.
        li      t0, 0x8F00
        li      t1, 0x5649444B          // "VIDK"
        sd      t1, 0(t0)
        li      t1, 3                   // event count
        sd      t1, 8(t0)
        li      t1, 0x50415353          // "PASS"
        sd      t1, 16(t0)
done:
        j       done

fail:
        li      t0, 0x8F00
        li      t1, 0x5649444B          // "VIDK"
        sd      t1, 0(t0)
        li      t1, 0x4641494C          // "FAIL"
        sd      t1, 16(t0)
fail_loop:
        j       fail_loop

// Poll keyboard STATUS (0x4000_3000) and return the oldest event in a0.
wait_key:
        li      t0, 0x40003000
1:
        lw      t1, 0(t0)
        andi    t1, t1, 1
        beqz    t1, 1b
        lw      a0, 4(t0)
        ret

// Draw an 8x8 block at (a1, 0) in palette index a2.
draw_block:
        li      t0, 0x00020000
        add     t0, t0, a1
        li      t4, 8
1:
        mv      t5, t0
        li      t6, 8
2:
        sb      a2, 0(t5)
        addi    t5, t5, 1
        addi    t6, t6, -1
        bnez    t6, 2b
        addi    t0, t0, 64
        addi    t4, t4, -1
        bnez    t4, 1b
        ret

// Increment the video frame count (write FRAME).
publish_frame:
        li      t0, 0x40002000
        li      t1, 1
        sw      t1, 0x1C(t0)
        ret
