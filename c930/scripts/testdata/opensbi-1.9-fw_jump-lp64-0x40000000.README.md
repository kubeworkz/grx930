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

## Running the real handoff test

The fixture is checked in, but the real handoff test does not depend on a local
toolchain. Set an explicit RISC-V objdump to exercise the real extraction:

```sh
P2_REAL_OBJDUMP=/path/to/riscv64-unknown-elf-objdump \
  c930/scripts/test_p2_opensbi_handoff.sh
```

Without `P2_REAL_OBJDUMP`, it checks the fixture SHA-256 and skips extraction.
The synthetic execution test remains `test_p2_rtl_linux.sh`; it does not use this
fixture.

## Optional real QEMU execution

Point the handoff test at a real QEMU and a P2 payload to boot this fixture
instead of only extracting its jump address:

```sh
P2_REAL_QEMU=qemu-system-riscv64 \
P2_REAL_PAYLOAD=/path/to/p2_mcounteren_probe.bin \
P2_REAL_OBJDUMP=/path/to/riscv64-unknown-elf-objdump \
  c930/scripts/test_p2_opensbi_handoff.sh
```

QEMU runs the checked-in `fw_jump` ELF as its firmware and loads the payload at
`0x40000000`; the test requires `P2_PROBE_PASS` in the output. If
`P2_REAL_QEMU` is unset, this execution is skipped. If `P2_REAL_OBJDUMP` is
unset, the jump extraction is skipped but the optional QEMU execution can still
run. Neither path uses the fake QEMU from the synthetic test.
