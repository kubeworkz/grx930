.section .text
.globl _start
_start:
  la t0, msg
  li t1, 0x10000000
1:
  lbu t2, 0(t0)
  beqz t2, 2f
3:
  lbu t3, 5(t1)
  andi t3, t3, 0x20
  beqz t3, 3b
  sb t2, 0(t1)
  addi t0, t0, 1
  j 1b
2:
  li t3, 0x10000000
4:
  lbu t4, 5(t3)
  andi t4, t4, 0x40
  beqz t4, 4b
  li t0, 0x100000
  li t1, 0x5555
  sw t1, 0(t0)
5:
  wfi
  j 5b

msg:
  .asciz "P2_PROBE_PASS\n"
