#!/bin/sh
# Sourceable guard for the raw OpenSBI fixture's next-stage pointer.
# The raw fixture must still contain 0x40000000 at the _jump_addr offset.

P2_JUMP_OFFSET=0x2b020
P2_EXPECTED_JUMP="00 00 00 40 00 00 00 00"
if command -v od >/dev/null 2>&1; then
  P2_OD_AVAILABLE=1
else
  P2_OD_AVAILABLE=0
fi

check_raw_jump() {
  p2_jump_file=$1
  if [ "$P2_OD_AVAILABLE" -ne 1 ]; then
    echo "P2 HANDOFF FAIL: od is required to check the raw jump pointer" >&2
    return 1
  fi
  if [ ! -r "$p2_jump_file" ]; then
    echo "P2 HANDOFF FAIL: missing raw jump fixture: $p2_jump_file" >&2
    return 1
  fi
  p2_jump_actual=$(od -A n -t x1 -v -j "$((P2_JUMP_OFFSET))" -N 8 "$p2_jump_file" |
    tr -s '[:space:]' ' ' | sed 's/^ //; s/ $//')
  if [ "$p2_jump_actual" != "$P2_EXPECTED_JUMP" ]; then
    echo "P2 HANDOFF FAIL: raw fixture at $P2_JUMP_OFFSET is '$p2_jump_actual', expected '$P2_EXPECTED_JUMP' (0x40000000)" >&2
    return 1
  fi
}
