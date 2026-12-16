# OpenSBI 1.9 fw_jump fixture for P2_PROBE_BASE=0x40000000

This is a genuine OpenSBI v1.9 `fw_jump` ELF built with the next-stage entry
fixed at `0x40000000`. It is not a hand-patched firmware image.

Source:

```text
https://github.com/riscv-software-src/opensbi/archive/refs/tags/v1.9.tar.gz
```

Toolchain:

```text
Bootlin riscv64-lp64d glibc stable 2025.08-1
https://toolchains.bootlin.com/downloads/releases/toolchains/riscv64-lp64d/tarballs/riscv64-lp64d--glibc--stable-2025.08-1.tar.xz
```

Build command:

```sh
make -C opensbi \
  PLATFORM=generic \
  CROSS_COMPILE=riscv64-buildroot-linux-gnu- \
  FW_JUMP_ADDR=0x40000000
```

Then strip only debug information so the fixture stays small:

```sh
riscv64-buildroot-linux-gnu-strip --strip-debug \
  opensbi/build/platform/generic/firmware/fw_jump.elf
```

The resulting `fw_next_addr` reads `_jump_addr` from `.rodata`; that pointer is
`0x40000000`. The binary is stored as `opensbi-1.9-fw_jump-lp64-0x40000000.elf`.

SHA-256: c9d4e6e9fee233175da25cfe2d2f4b9fbb4df1dd0d3440d8547fabf8bb6c6473
BIN SHA-256: 000a88f0c12939d2d0170b47199165b9519e032ed1623b0a664074518cb0d136
PAYLOAD SHA-256: e86a47a919c8ee92feed26462027057fd030603bb1c166bd14d592d69a2f9f94
PATCH SHA-256: dc451c92774f462ff711b9a2ef6613312ef6b3fae1bb4eca5445f6f87a716515

The raw fallback is `opensbi-1.9-fw_jump-lp64-0x40000000.bin`, produced from
the ELF with:

```sh
riscv64-none-elf-objcopy -O binary \
  c930/scripts/testdata/opensbi-1.9-fw_jump-lp64-0x40000000.elf \
  c930/scripts/testdata/opensbi-1.9-fw_jump-lp64-0x40000000.bin
```

## Running the real ELF handoff check

The `0x40000000` handoff check does not depend on a local toolchain. Set an
explicit RISC-V objdump to exercise the real extraction:

```sh
P2_REAL_OBJDUMP=/path/to/riscv64-unknown-elf-objdump \
  c930/scripts/test_p2_opensbi_handoff.sh
```

Without `P2_REAL_OBJDUMP`, it checks the fixture SHA-256 and skips extraction.
The synthetic execution test remains `test_p2_rtl_linux.sh`; it does not use this
fixture.

The optional real QEMU path below is a separate `0x80200000` RAM fallback. It is
not a test of the `0x40000000` P2 handoff and does not validate that jump.

## Focused raw-jump guard test

The handoff test calls the shared raw-jump guard on the committed fixture but
does not run the mutated-copy negative case. That coverage is a separate test:

```sh
c930/scripts/test_p2_raw_jump_guard.sh
```

It copies the raw fixture, changes the byte at `0x2b020`, and requires the
guard in `p2_raw_jump.sh` to reject it. This test is not part of the default
handoff gate.

## Verified 0x80200000 QEMU fallback (not the P2 handoff)

This path is a `0x80200000` RAM fallback, not a test of the `0x40000000` P2
handoff. QEMU 8.2.2 rejects this ELF with `-bios`: the ELF is a PIE whose
program headers load at `0x0`, overlapping `mrom.reset`:

```text
Some ROM regions are overlapping
openSBI ELF program header segment 1 (addresses 0x0 - 0x39458)
mrom.reset (addresses 0x1000 - 0x1028)
```

The raw fallback boots:

```sh
qemu-system-riscv64 \
  -M virt -cpu rv64 -m 128M -smp 1 \
  -bios c930/scripts/testdata/opensbi-1.9-fw_jump-lp64-0x40000000.bin \
  -device loader,file=c930/scripts/testdata/jump_80200000.bin,addr=0x8002b020,force-raw=on \
  -device loader,file=c930/scripts/testdata/p2_probe.bin,addr=0x80200000,force-raw=on \
  -nographic -no-reboot
```

QEMU `virt` maps `0x40000000` as PCIe MMIO, not RAM, so the 8-byte
`jump_80200000.bin` patch changes only the in-memory `_jump_addr` pointer at
`0x8002b020` to `0x80200000`. The payload then runs from RAM and prints:

```text
P2_PROBE_PASS
```

The test performs the same fallback when a real QEMU is available:

```sh
P2_REAL_QEMU=qemu-system-riscv64 \
  c930/scripts/test_p2_opensbi_handoff.sh
```

That command reports `P2 QEMU FALLBACK OK: 0x80200000`, not
`P2 OPENSBI HANDOFF OK`. The payload source is `p2_probe.S`; its checked-in
binary is `p2_probe.bin`. If `P2_REAL_QEMU` is unset, this execution is skipped.
