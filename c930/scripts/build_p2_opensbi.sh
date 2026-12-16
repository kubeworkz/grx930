#!/bin/sh
# Rebuild OpenSBI's fw_jump for the P2 payload base.
# run_p2_rtl_linux.sh reads the jump address from the built ELF, not from a
# sidecar written here.

set -u

if [ -z "${P2_PROBE_BASE:-}" ]; then
  echo "P2 OPENSBI FAIL: P2_PROBE_BASE is unset; set it from the P2 boot manifest" >&2
  exit 2
fi

ROOT=${P2_ROOT:-$(pwd)}
SRC=${P2_OPENSBI_SRC:-$ROOT/opensbi}
MAKE=${P2_MAKE:-make}
CROSS=${P2_CROSS_COMPILE:-riscv64-linux-gnu-}
OUT=${P2_FW:-$ROOT/opensbi/build/platform/generic/firmware/fw_jump.bin}
ELF_OUT=${P2_FW_ELF:-${OUT%.bin}.elf}

if [ ! -d "$SRC" ]; then
  echo "P2 OPENSBI FAIL: missing OpenSBI source: $SRC" >&2
  exit 2
fi
if ! command -v "$MAKE" >/dev/null 2>&1; then
  echo "P2 OPENSBI FAIL: missing command: $MAKE" >&2
  exit 2
fi

"$MAKE" -C "$SRC" \
  PLATFORM=generic \
  CROSS_COMPILE="$CROSS" \
  FW_JUMP_ADDR="$P2_PROBE_BASE" || {
    echo "P2 OPENSBI FAIL: build failed" >&2
    exit 1
  }

BUILT_BIN=$SRC/build/platform/generic/firmware/fw_jump.bin
BUILT_ELF=$SRC/build/platform/generic/firmware/fw_jump.elf
if [ ! -s "$BUILT_BIN" ] || [ ! -s "$BUILT_ELF" ]; then
  echo "P2 OPENSBI FAIL: build produced no fw_jump binary/ELF" >&2
  exit 1
fi

mkdir -p "$(dirname "$OUT")" "$(dirname "$ELF_OUT")" || exit 2
cp "$BUILT_BIN" "$OUT" || exit 2
cp "$BUILT_ELF" "$ELF_OUT" || exit 2

echo "P2 OPENSBI STATUS: 0" >&2
exit 0
