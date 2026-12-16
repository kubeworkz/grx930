# P1 pinned RV64 QEMU virt baseline

**Status:** normative P1/P3 baseline. This is not a C930 RTL boot and not a
cycle-accurate model.

**Purpose:** give P1 a reproducible RV64 Linux/OpenSBI/initramfs target, and give
P3 one fixed reference for the C930 RV64 co-sim boot. It does not prove the C930
CPU, SoC or silicon.

## 1. Pins

| Component | Pin | Build / artifact |
|---|---|---|
| QEMU | **11.1.4**, tag `v11.1.4` | host `qemu-system-riscv64` |
| OpenSBI | **1.9**, tag `v1.9` | `generic` platform, `FW_JUMP`, `fw_jump.bin` |
| Linux | **6.12.120**, tag `v6.12.120` | `arch/riscv/boot/Image` |
| Initramfs | **Buildroot 2025.02.20 LTS**, BusyBox **1.37.0** | `rootfs.cpio.gz` |
| Console | QEMU `virt` NS16550 UART at `ttyS0` | kernel and initramfs |
| Interrupts/timer | QEMU `virt` PLIC + CLINT | P1 baseline |

The C930 16550 UART, PLIC/APLIC, CLINT/Sstc and memory controller must match
the *stage behavior* of this baseline. They do not have to match its addresses.

Build pins:

```sh
# OpenSBI
git -C opensbi checkout v1.9
make -C opensbi PLATFORM=generic CROSS_COMPILE=riscv64-linux-gnu- FW_JUMP=y
# -> opensbi/build/platform/generic/firmware/fw_jump.bin

# Linux
git -C linux checkout v6.12.120
make -C linux ARCH=riscv CROSS_COMPILE=riscv64-linux-gnu- defconfig
# enable CONFIG_SERIAL_8250, CONFIG_SERIAL_8250_CONSOLE, CONFIG_BLK_DEV_INITRD
make -C linux ARCH=riscv CROSS_COMPILE=riscv64-linux-gnu- -j"$(nproc)"
# -> linux/arch/riscv/boot/Image

# Initramfs: Buildroot 2025.02.20, cpio.gz, BR2_INIT_BUSYBOX
# Overlay contains /init below; kernel is built outside Buildroot.
```

`/init` in the initramfs is the pass/fail probe:

```sh
#!/bin/sh
mount -t proc proc /proc
mount -t sysfs sysfs /sys
echo "STAGE initramfs-mounted"
echo "STAGE init-start"
[ "$(uname -m)" = riscv64 ] || { echo "BASELINE_FAIL arch"; exit 1; poweroff -f; }
grep -q rv64 /proc/cpuinfo || { echo "BASELINE_FAIL isa"; exit 1; poweroff -f; }
grep -q "Linux version 6.12.120" /proc/version || { echo "BASELINE_FAIL kernel"; exit 1; poweroff -f; }
busybox_line="$(busybox 2>&1 | head -n1)"
printf '%s\n' "$busybox_line"
printf '%s\n' "$busybox_line" | grep -q "BusyBox v1.37.0" || { echo "BASELINE_FAIL busybox"; exit 1; poweroff -f; }
echo "STAGE busybox-ready"
echo "BASELINE_OK"
poweroff -f
```

## 2. Boot command

Run the wrapper from the pinned artifact directory:

```sh
P1_ROOT="$PWD" "$PWD/scripts/run_p1_baseline.sh"
```

The wrapper returns 0 only on the pass condition below. It returns 1 when the log
contains `BASELINE_FAIL` or lacks `BASELINE_OK`, even though QEMU itself exits 0
after the guest panic. It does not use `-no-shutdown` or a timeout status as the
failure signal.

The machine is 512 MiB, one hart, CLINT + PLIC, and an NS16550 UART. It is the
same memory size and boot flow as the Phase 0 board, but RV64.

**Sstc/APLIC variant:** the P1 baseline deliberately uses CLINT + PLIC. If P2
selects Sstc or APLIC for the C930, add a QEMU variant only when QEMU supports
that controller, keeping the same image and initramfs. Record the difference in
P3; do not silently replace the P1 baseline.

## 3. P1 pass condition

P1 passes only when all of these are true:

1. `scripts/run_p1_baseline.sh` returns **0**. It returns nonzero if the log
   contains `BASELINE_FAIL`, or if any required marker is absent or out of order.
   This does not rely on QEMU's process status; QEMU can return 0 after a guest
   panic.
2. `qemu-boot.log` contains these markers **in this order**:
   - `OpenSBI v1.9`
   - `Linux version 6.12.120`
   - `STAGE initramfs-mounted`
   - `STAGE init-start`
   - `BusyBox v1.37.0`
   - `STAGE busybox-ready`
   - `BASELINE_OK`
3. There is no `BASELINE_FAIL`, `Kernel panic`, or `Attempted to kill init`.

A pass is a software-path pass: the pinned OpenSBI, RV64 kernel and initramfs
reach BusyBox, run the probe, and power off. It is not an RTL or C930 pass.

### Forced-failure check

The negative control uses the same kernel, OpenSBI and initramfs with
`P1_INIT=/init-fail`:

```sh
P1_ROOT="$PWD" P1_INIT=/init-fail "$PWD/scripts/run_p1_baseline.sh"
status=$?
```

Expected:

- `status` is **1**.
- The wrapper prints `P1 QEMU EXIT: 0`, then `P1 FAIL: BASELINE_FAIL present`
  and `P1 RUN STATUS: 1`.
- The log contains `BASELINE_FAIL` and no `BASELINE_OK`.

QEMU still exits 0 after the guest panic; the wrapper's status is the P1 run
status, and it does not use `-no-shutdown` or a timeout status as the signal.

The synthetic self-test is `scripts/test_run_p1_baseline.sh`.

## 4. What P3 compares

P3 runs the same pinned kernel/initramfs under the C930 RV64 co-sim and compares
**boot stages**, not logs byte-for-byte.

| Property | QEMU baseline | C930 co-sim | P3 rule |
|---|---|---|---|
| Stage sequence | fixed above | must be identical | compare |
| OpenSBI version | 1.9 | 1.9 | must match |
| Kernel version | 6.12.120 | 6.12.120 | must match |
| Initramfs probe | `BASELINE_OK` | `BASELINE_OK` | must match |
| Exit status | 0 after `poweroff -f` | 0 after `poweroff -f` | must match |
| Addresses, timestamps, cycle counts | reference only | different | ignore |
| `CPU`/`Memory:` lines | reference only | different | ignore |

**P3 pass:** the C930 co-sim shows the same ordered stage sequence, the same
terminal `BASELINE_OK`, and the same clean shutdown. A missing stage, a repeated
stage, a different terminal error, or a hang before `BASELINE_OK` is a P3 failure.

**P3 fail example:** QEMU reaches `STAGE init-start`; co-sim traps before
`STAGE initramfs-mounted`. That is a platform-path defect, not a P1 software
failure. P3 must report the first divergent stage.

QEMU is TCG, not a timing model. P3 does not compare performance, cycle counts
or text addresses. Phase 0's RV32 log is not part of this comparison.
