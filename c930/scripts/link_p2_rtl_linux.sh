#!/bin/sh
# Link the P2 mcounteren probe.
#
# P2 has no boot manifest in this tree yet. The probe base is therefore not a
# constant: it must come from that manifest, and this script refuses before it
# tries to link when the value is absent.

set -u

if [ -z "${P2_PROBE_BASE:-}" ]; then
  echo "P2 LINK FAIL: P2_PROBE_BASE is unset; set it from the P2 boot manifest" >&2
  exit 2
fi

ROOT=${P2_ROOT:-$(pwd)}
CC=${P2_CC:-riscv64-linux-gnu-gcc}
OBJCOPY=${P2_OBJCOPY:-riscv64-linux-gnu-objcopy}
SRC=${P2_PROBE_SRC:-$ROOT/p2/probe/p2_mcounteren_probe.S}
LDSCRIPT=${P2_PROBE_LD:-$ROOT/p2/probe/p2_mcounteren_probe.ld}
OUT=${P2_PROBE_ELF:-$ROOT/p2/build/p2_mcounteren_probe.elf}
BIN=${P2_PROBE_BIN:-$ROOT/p2/build/p2_mcounteren_probe.bin}

missing=0
for path in "$SRC" "$LDSCRIPT"; do
  if [ ! -r "$path" ]; then
    echo "P2 LINK FAIL: missing input: $path" >&2
    missing=1
  fi
done
for command in "$CC" "$OBJCOPY"; do
  if ! command -v "$command" >/dev/null 2>&1; then
    echo "P2 LINK FAIL: missing command: $command" >&2
    missing=1
  fi
done
if [ "$missing" -ne 0 ]; then
  exit 2
fi

mkdir -p "$(dirname "$OUT")" || exit 2

"$CC" \
  -march=rv64imac_zicsr_zifencei_zicntr -mabi=lp64 \
  -mcmodel=medany -fno-pie -no-pie -ffreestanding \
  -nostdlib -nostartfiles -Wl,--build-id=none \
  -Wl,"--defsym=P2_PROBE_BASE=$P2_PROBE_BASE" \
  -T "$LDSCRIPT" \
  -o "$OUT" "$SRC" || {
    echo "P2 LINK FAIL: link command failed" >&2
    exit 1
  }

"$OBJCOPY" -O binary "$OUT" "$BIN" || {
  echo "P2 LINK FAIL: objcopy failed" >&2
  exit 1
}
[ -s "$BIN" ] || {
  echo "P2 LINK FAIL: empty payload: $BIN" >&2
  exit 1
}

echo "P2 LINK STATUS: 0" >&2
exit 0
