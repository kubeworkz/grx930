#!/bin/sh
# Real OpenSBI handoff test. This checks the checked-in fw_jump ELF and, when
# P2_REAL_OBJDUMP is set, extracts its next-stage address with a real objdump.
# When P2_REAL_QEMU is set, it boots that ELF and P2_REAL_PAYLOAD under real
# QEMU. It never uses the fake QEMU from the synthetic execution test.

set -u

SCRIPT_DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
ELF=$SCRIPT_DIR/testdata/opensbi-1.9-fw_jump-lp64-0x40000000.elf
README=$SCRIPT_DIR/testdata/opensbi-1.9-fw_jump-lp64-0x40000000.README.md
OBJDUMP=${P2_REAL_OBJDUMP:-}
REAL_QEMU=${P2_REAL_QEMU:-}
REAL_PAYLOAD=${P2_REAL_PAYLOAD:-${P2_PAYLOAD:-}}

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

TMP=$(mktemp -d "${TMPDIR:-/tmp}/p2-opensbi-handoff.XXXXXX") || exit 1
trap 'rm -rf "$TMP"' EXIT HUP INT TERM
worked=0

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
  worked=1
fi

if [ -n "$REAL_QEMU" ]; then
  if ! command -v "$REAL_QEMU" >/dev/null 2>&1; then
    echo "P2 HANDOFF FAIL: P2_REAL_QEMU is not runnable: $REAL_QEMU" >&2
    exit 1
  fi
  if [ -z "$REAL_PAYLOAD" ] || [ ! -r "$REAL_PAYLOAD" ]; then
    echo "P2 HANDOFF FAIL: set P2_REAL_PAYLOAD to the P2 payload" >&2
    exit 1
  fi
  timeout 120 "$REAL_QEMU" \
    -M virt -cpu rv64 -m 128M -smp 1 \
    -bios "$ELF" \
    -device "loader,file=$REAL_PAYLOAD,addr=0x40000000,force-raw=on" \
    -append "console=ttyS0,115200 earlycon=sbi" \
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
  worked=1
fi

if [ "$worked" -eq 0 ]; then
  echo "SKIP: P2 handoff: set P2_REAL_OBJDUMP and/or P2_REAL_QEMU" >&2
  exit 0
fi

echo "P2 OPENSBI HANDOFF OK"
exit 0
