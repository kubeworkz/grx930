#!/bin/sh
# Run the P2 mcounteren probe payload under OpenSBI.
#
# The payload base and the OpenSBI jump address are unresolved until P2 defines
# its boot manifest. Read the jump address from the actual fw_jump ELF's
# disassembly, and refuse before running when it disagrees with the manifest.

set -u

if [ -z "${P2_PROBE_BASE:-}" ]; then
  echo "P2 RUN FAIL: P2_PROBE_BASE is unset; set it from the P2 boot manifest" >&2
  exit 2
fi

ROOT=${P2_ROOT:-$(pwd)}
SCRIPT_DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
QEMU=${P2_QEMU:-qemu-system-riscv64}
FW=${P2_FW:-$ROOT/opensbi/build/platform/generic/firmware/fw_jump.bin}
FW_ELF=${P2_FW_ELF:-${FW%.bin}.elf}
OBJDUMP=${P2_OBJDUMP:-riscv64-linux-gnu-objdump}
PAYLOAD=${P2_PAYLOAD:-$ROOT/p2/build/p2_mcounteren_probe.bin}
LOG=${P2_LOG:-$ROOT/p2-boot.log}
TIMEOUT=${P2_TIMEOUT:-180}

P2_ENTRY=$P2_PROBE_BASE
export P2_ENTRY

missing=0
for path in "$FW" "$FW_ELF" "$PAYLOAD"; do
  if [ ! -r "$path" ]; then
    echo "P2 RUN FAIL: missing artifact: $path" >&2
    missing=1
  fi
done
for command in "$QEMU" "$OBJDUMP" timeout; do
  if ! command -v "$command" >/dev/null 2>&1; then
    echo "P2 RUN FAIL: missing command: $command" >&2
    missing=1
  fi
done
if [ "$missing" -ne 0 ]; then
  exit 2
fi

OPENSBI_JUMP=$(P2_FW_ELF=$FW_ELF P2_OBJDUMP=$OBJDUMP \
  "$SCRIPT_DIR/p2_opensbi_jump.sh") || {
    echo "P2 RUN FAIL: cannot read the OpenSBI jump address from $FW_ELF" >&2
    exit 2
  }
case $OPENSBI_JUMP in
  0x*|[0-9]*) ;;
  *)
    echo "P2 RUN FAIL: invalid OpenSBI jump address: $OPENSBI_JUMP" >&2
    exit 2
    ;;
esac
if [ "$OPENSBI_JUMP" != "$P2_PROBE_BASE" ]; then
  echo "P2 RUN FAIL: OpenSBI jump $OPENSBI_JUMP does not match P2_PROBE_BASE=$P2_PROBE_BASE" >&2
  exit 2
fi
P2_OPENSBI_JUMP=$OPENSBI_JUMP
export P2_OPENSBI_JUMP

: >"$LOG"
timeout "$TIMEOUT" "$QEMU" \
  -M virt -cpu rv64 -m 64M -smp 1 \
  -bios "$FW" \
  -device "loader,file=$PAYLOAD,addr=$P2_PROBE_BASE,force-raw=on" \
  -append "console=ttyS0,115200 earlycon=sbi" \
  -nographic -no-reboot >"$LOG" 2>&1
qemu_rc=$?
echo "P2 QEMU EXIT: $qemu_rc" >&2

fail() {
  echo "P2 RUN FAIL: $1" >&2
  echo "P2 RUN STATUS: 1" >&2
  exit 1
}

[ "$qemu_rc" -eq 0 ] || fail "QEMU exit $qemu_rc"
grep -q "P2_PROBE_FAIL" "$LOG" && fail "P2_PROBE_FAIL present"
grep -q "P2_PROBE_PASS" "$LOG" || fail "missing P2_PROBE_PASS"

echo "P2 RUN STATUS: 0" >&2
exit 0
