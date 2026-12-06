#!/bin/sh
# Real OpenSBI handoff test. This checks the checked-in fw_jump ELF and, when
# P2_REAL_OBJDUMP is set, extracts its next-stage address with a real objdump.
# It does not run QEMU and is separate from the synthetic execution test.

set -u

SCRIPT_DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
ELF=$SCRIPT_DIR/testdata/opensbi-1.9-fw_jump-lp64-0x40000000.elf
README=$SCRIPT_DIR/testdata/opensbi-1.9-fw_jump-lp64-0x40000000.README.md
OBJDUMP=${P2_REAL_OBJDUMP:-}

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

if [ -z "$OBJDUMP" ]; then
  echo "SKIP: P2 handoff: set P2_REAL_OBJDUMP to a riscv64 objdump" >&2
  exit 0
fi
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

echo "P2 OPENSBI HANDOFF OK: $jump"
exit 0
