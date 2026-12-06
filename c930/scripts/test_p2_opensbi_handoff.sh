#!/bin/sh
# Real OpenSBI handoff test. This checks the checked-in fw_jump ELF and, when
# P2_REAL_OBJDUMP is set, extracts its next-stage address with a real objdump.
# That extraction is the only 0x40000000 P2 handoff check here.
#
# The optional P2_REAL_QEMU path is a 0x80200000 RAM fallback, not a test of
# the 0x40000000 P2 handoff. It boots the raw fw_jump.bin and the P2 payload
# under real QEMU, patching the next-stage pointer to 0x80200000. It never uses
# the fake QEMU from the synthetic execution test. QEMU rejects the PIE ELF at
# its default 0x0 load address, and virt maps 0x40000000 as PCIe MMIO.

set -u

SCRIPT_DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
ELF=$SCRIPT_DIR/testdata/opensbi-1.9-fw_jump-lp64-0x40000000.elf
BIN=$SCRIPT_DIR/testdata/opensbi-1.9-fw_jump-lp64-0x40000000.bin
README=$SCRIPT_DIR/testdata/opensbi-1.9-fw_jump-lp64-0x40000000.README.md
DEFAULT_PAYLOAD=$SCRIPT_DIR/testdata/p2_probe.bin
DEFAULT_PATCH=$SCRIPT_DIR/testdata/jump_80200000.bin
PAYLOAD=${P2_REAL_PAYLOAD:-$DEFAULT_PAYLOAD}
PATCH=${P2_REAL_PATCH:-$DEFAULT_PATCH}
OBJDUMP=${P2_REAL_OBJDUMP:-}
REAL_QEMU=${P2_REAL_QEMU:-}

if [ ! -r "$ELF" ]; then
  echo "P2 HANDOFF FAIL: missing checked-in fixture: $ELF" >&2
  exit 1
fi
if [ ! -r "$README" ]; then
  echo "P2 HANDOFF FAIL: missing provenance README: $README" >&2
  exit 1
fi
if ! command -v sha256sum >/dev/null 2>&1; then
  echo "P2 HANDOFF FAIL: sha256sum is required" >&2
  exit 1
fi

expected_sha=$(sed -n 's/^SHA-256:.*/&/p' "$README" |
  sed -n 's/^SHA-256:[[:space:]]*\([0-9a-fA-F]\{64\}\)$/\1/p' |
  head -1)
actual_sha=$(sha256sum "$ELF" | cut -d' ' -f1)
if [ -z "$expected_sha" ]; then
  echo "P2 HANDOFF FAIL: README has no SHA-256" >&2
  exit 1
fi
if [ "$actual_sha" != "$expected_sha" ]; then
  echo "P2 HANDOFF FAIL: fixture SHA-256 $actual_sha does not match README $expected_sha" >&2
  exit 1
fi

read_sha() {
  key=$1
  sed -n "s/^$key SHA-256:.*/&/p" "$README" |
    sed -n "s/^$key SHA-256:[[:space:]]*\([0-9a-fA-F]\{64\}\)$/\1/p" |
    head -1
}

check_readme_sha() {
  key=$1
  path=$2
  if [ ! -r "$path" ]; then
    echo "P2 HANDOFF FAIL: missing $key fixture: $path" >&2
    return 1
  fi
  expected=$(read_sha "$key")
  actual=$(sha256sum "$path" | cut -d' ' -f1)
  if [ -z "$expected" ]; then
    echo "P2 HANDOFF FAIL: README has no $key SHA-256" >&2
    return 1
  fi
  if [ "$actual" != "$expected" ]; then
    echo "P2 HANDOFF FAIL: $key SHA-256 $actual does not match README $expected" >&2
    return 1
  fi
}

check_readme_sha BIN "$BIN" || exit 1
if [ -z "${P2_REAL_PAYLOAD:-}" ]; then
  check_readme_sha PAYLOAD "$DEFAULT_PAYLOAD" || exit 1
fi
if [ -z "${P2_REAL_PATCH:-}" ]; then
  check_readme_sha PATCH "$DEFAULT_PATCH" || exit 1
fi

JUMP_OFFSET=0x2b020
expected_jump="00 00 00 40 00 00 00 00"

check_raw_jump() {
  file=$1
  if ! command -v od >/dev/null 2>&1; then
    echo "P2 HANDOFF FAIL: od is required to check the raw jump pointer" >&2
    return 1
  fi
  if [ ! -r "$file" ]; then
    echo "P2 HANDOFF FAIL: missing raw jump fixture: $file" >&2
    return 1
  fi
  actual=$(od -An -tx1 -v -j "$((JUMP_OFFSET))" -N 8 "$file" |
    tr -s '[:space:]' ' ' | sed 's/^ //; s/ $//')
  if [ "$actual" != "$expected_jump" ]; then
    echo "P2 HANDOFF FAIL: raw fixture at $JUMP_OFFSET is '$actual', expected '$expected_jump' (0x40000000)" >&2
    return 1
  fi
}

check_raw_jump "$BIN" || exit 1

NEG=$(mktemp -d "${TMPDIR:-/tmp}/p2-jump-negative.XXXXXX") || exit 1
cp "$BIN" "$NEG/raw.bin" || { rm -rf "$NEG"; exit 1; }
printf '\101' | dd of="$NEG/raw.bin" bs=1 seek="$((JUMP_OFFSET))" \
  conv=notrunc 2>/dev/null || { rm -rf "$NEG"; exit 1; }
if check_raw_jump "$NEG/raw.bin" 2>"$NEG/err"; then
  echo "P2 HANDOFF FAIL: negative raw jump guard unexpectedly passed" >&2
  rm -rf "$NEG"
  exit 1
fi
if ! grep -q "raw fixture at 0x2b020" "$NEG/err"; then
  echo "P2 HANDOFF FAIL: negative check did not hit the raw jump guard" >&2
  sed -n '1,80p' "$NEG/err" >&2
  rm -rf "$NEG"
  exit 1
fi
rm -rf "$NEG"
echo "P2 RAW JUMP GUARD NEGATIVE OK"

TMP=$(mktemp -d "${TMPDIR:-/tmp}/p2-opensbi-handoff.XXXXXX") || exit 1
trap 'rm -rf "$TMP"' EXIT HUP INT TERM
handoff_checked=0
qemu_fallback=0

if [ -n "$OBJDUMP" ]; then
  if [ ! -x "$OBJDUMP" ]; then
    echo "P2 HANDOFF FAIL: P2_REAL_OBJDUMP is not executable: $OBJDUMP" >&2
    exit 1
  fi
  jump=$(P2_FW_ELF=$ELF P2_OBJDUMP=$OBJDUMP P2_FW_START=0x80000000 \
    "$SCRIPT_DIR/p2_opensbi_jump.sh") || {
      echo "P2 HANDOFF FAIL: cannot extract the OpenSBI jump" >&2
      exit 1
    }
  if [ "$jump" != "0x40000000" ]; then
    echo "P2 HANDOFF FAIL: OpenSBI jump $jump is not 0x40000000" >&2
    exit 1
  fi
  handoff_checked=1
fi

if [ -n "$REAL_QEMU" ]; then
  if ! command -v "$REAL_QEMU" >/dev/null 2>&1; then
    echo "P2 HANDOFF FAIL: P2_REAL_QEMU is not runnable: $REAL_QEMU" >&2
    exit 1
  fi
  for path in "$PAYLOAD" "$PATCH"; do
    if [ ! -r "$path" ]; then
      echo "P2 HANDOFF FAIL: missing QEMU fixture: $path" >&2
      exit 1
    fi
  done
  timeout 120 "$REAL_QEMU" \
    -M virt -cpu rv64 -m 128M -smp 1 \
    -bios "$BIN" \
    -device "loader,file=$PATCH,addr=0x8002b020,force-raw=on" \
    -device "loader,file=$PAYLOAD,addr=0x80200000,force-raw=on" \
    -nographic -no-reboot >"$TMP/qemu.log" 2>&1
  qemu_rc=$?
  if [ "$qemu_rc" -ne 0 ]; then
    echo "P2 HANDOFF FAIL: real QEMU exit $qemu_rc" >&2
    sed -n '1,120p' "$TMP/qemu.log" >&2
    exit 1
  fi
  if ! grep -q "P2_PROBE_PASS" "$TMP/qemu.log"; then
    echo "P2 HANDOFF FAIL: real QEMU did not reach P2_PROBE_PASS" >&2
    sed -n '1,120p' "$TMP/qemu.log" >&2
    exit 1
  fi
  qemu_fallback=1
fi

if [ "$handoff_checked" -eq 0 ] && [ "$qemu_fallback" -eq 0 ]; then
  echo "SKIP: P2 handoff: set P2_REAL_OBJDUMP and/or P2_REAL_QEMU" >&2
  exit 0
fi

if [ "$handoff_checked" -eq 1 ]; then
  echo "P2 OPENSBI HANDOFF OK: 0x40000000 (ELF extraction)"
fi
if [ "$qemu_fallback" -eq 1 ]; then
  echo "P2 QEMU FALLBACK OK: 0x80200000 (not P2 0x40000000 handoff)"
fi
exit 0
