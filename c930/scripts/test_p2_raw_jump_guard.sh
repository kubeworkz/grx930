#!/bin/sh
# Focused negative test for the raw jump-pointer guard. This is not part of the
# default handoff gate; it verifies that a mutated fixture fails the guard.

set -u

SCRIPT_DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
BIN=$SCRIPT_DIR/testdata/opensbi-1.9-fw_jump-lp64-0x40000000.bin
. "$SCRIPT_DIR/p2_raw_jump.sh"

if [ ! -r "$BIN" ]; then
  echo "P2 JUMP GUARD FAIL: missing raw fixture: $BIN" >&2
  exit 1
fi

TMP=$(mktemp -d "${TMPDIR:-/tmp}/p2-jump-guard.XXXXXX") || exit 1
trap 'rm -rf "$TMP"' EXIT HUP INT TERM

cp "$BIN" "$TMP/raw.bin" || exit 1
printf '\101' | dd of="$TMP/raw.bin" bs=1 seek="$((P2_JUMP_OFFSET))" \
  conv=notrunc 2>/dev/null || exit 1

if check_raw_jump "$TMP/raw.bin" 2>"$TMP/err"; then
  echo "P2 JUMP GUARD FAIL: mutated fixture unexpectedly passed" >&2
  exit 1
fi
if ! grep -q "raw fixture at $P2_JUMP_OFFSET" "$TMP/err"; then
  echo "P2 JUMP GUARD FAIL: mutated fixture missed the guard diagnostic" >&2
  sed -n '1,80p' "$TMP/err" >&2
  exit 1
fi

echo "P2 RAW JUMP GUARD NEGATIVE OK"
exit 0
