#!/bin/sh
# Run the pinned P1 RV64 QEMU virt baseline.
#
# Exit status:
#   0  pass: all ordered markers present, no BASELINE_FAIL/panic
#   1  probe failure, including QEMU exiting 0 after a guest panic
#   2  missing artifact or command
#
# QEMU itself exits 0 after a guest panic with the standard baseline command.
# The wrapper therefore owns the run status; it does not depend on -no-shutdown.

set -u

ROOT=${P1_ROOT:-$(pwd)}
QEMU=${P1_QEMU:-qemu-system-riscv64}
OPENSBI=${P1_OPENSBI:-$ROOT/opensbi/build/platform/generic/firmware/fw_jump.bin}
KERNEL=${P1_KERNEL:-$ROOT/linux/arch/riscv/boot/Image}
INITRD=${P1_INITRD:-$ROOT/buildroot/output/images/rootfs.cpio.gz}
INIT=${P1_INIT:-/init}
LOG=${P1_LOG:-$ROOT/qemu-boot.log}
TIMEOUT=${P1_TIMEOUT:-180}

missing=0
for path in "$OPENSBI" "$KERNEL" "$INITRD"; do
  if [ ! -r "$path" ]; then
    echo "P1 FAIL: missing artifact: $path" >&2
    missing=1
  fi
done
if [ "$missing" -ne 0 ]; then
  exit 2
fi
if ! command -v "$QEMU" >/dev/null 2>&1; then
  echo "P1 FAIL: missing command: $QEMU" >&2
  exit 2
fi
if ! command -v timeout >/dev/null 2>&1; then
  echo "P1 FAIL: missing command: timeout" >&2
  exit 2
fi

: >"$LOG"
timeout "$TIMEOUT" "$QEMU" \
  -M virt -cpu rv64 -m 512M -smp 1 \
  -bios "$OPENSBI" \
  -kernel "$KERNEL" \
  -initrd "$INITRD" \
  -append "console=ttyS0,115200 earlycon=sbi rdinit=$INIT panic=-1" \
  -nographic -no-reboot >"$LOG" 2>&1
qemu_rc=$?
echo "P1 QEMU EXIT: $qemu_rc" >&2

fail() {
  echo "P1 FAIL: $1" >&2
  echo "P1 RUN STATUS: 1" >&2
  exit 1
}

[ "$qemu_rc" -eq 0 ] || fail "QEMU exit $qemu_rc"

grep -q "BASELINE_FAIL" "$LOG" && fail "BASELINE_FAIL present"
grep -q "Kernel panic" "$LOG" && fail "Kernel panic present"
grep -q "Attempted to kill init" "$LOG" && fail "init killed"

last=0
for marker in \
  "OpenSBI v1.9" \
  "Linux version 6.12.120" \
  "STAGE initramfs-mounted" \
  "STAGE init-start" \
  "BusyBox v1.37.0" \
  "STAGE busybox-ready" \
  "BASELINE_OK"
do
  line=$(grep -n -F -m1 "$marker" "$LOG" | cut -d: -f1)
  if [ -z "$line" ]; then
    fail "missing marker: $marker"
  fi
  if [ "$line" -le "$last" ]; then
    fail "out-of-order marker: $marker"
  fi
  last=$line
done

echo "P1 RUN STATUS: 0" >&2
exit 0
