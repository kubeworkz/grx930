#!/bin/sh
# Print the next-stage address encoded in an OpenSBI fw_jump ELF.
# The ELF is the source of truth; this does not read a sidecar manifest.

set -u

ELF=${P2_FW_ELF:-}
OBJDUMP=${P2_OBJDUMP:-}
FW_START=${P2_FW_START:-0x80000000}

if [ -z "$ELF" ] || [ ! -r "$ELF" ]; then
  echo "P2 JUMP FAIL: missing OpenSBI ELF: $ELF" >&2
  exit 2
fi
if [ -z "$OBJDUMP" ] || ! command -v "$OBJDUMP" >/dev/null 2>&1; then
  echo "P2 JUMP FAIL: missing objdump: $OBJDUMP" >&2
  exit 2
fi

dis=$("$OBJDUMP" -d "$ELF") || {
  echo "P2 JUMP FAIL: cannot disassemble $ELF" >&2
  exit 2
}

fw_next=$(printf '%s\n' "$dis" | sed -n '/<fw_next_addr>:/,/^$/p')
offset=$(printf '%s\n' "$fw_next" |
  sed -n 's/.*lui[[:space:]]*a1,[[:space:]]*\(0x[0-9a-fA-F]*\).*/\1/p' |
  tail -1)
if [ -n "$offset" ]; then
  if [ $((offset & 0x80000)) -ne 0 ]; then
    offset=$((offset - 0x100000))
  fi
  printf '0x%x\n' "$((FW_START + offset * 4096))"
  exit 0
fi

jump_sym=$(printf '%s\n' "$fw_next" |
  sed -n 's/.*# *\([0-9a-fA-F]*\) <_jump_addr>.*/\1/p' |
  tail -1)
if [ -n "$jump_sym" ]; then
  dump=$("$OBJDUMP" -s -j .rodata \
    --start-address=0x$jump_sym \
    --stop-address=$((0x$jump_sym + 8)) "$ELF") || {
      echo "P2 JUMP FAIL: cannot read _jump_addr from $ELF" >&2
      exit 2
    }
  words=$(printf '%s\n' "$dump" |
    sed -n 's/^[[:space:]][0-9a-fA-F]*[[:space:]]\([0-9a-fA-F]\{8\}\)[[:space:]]\([0-9a-fA-F]\{8\}\).*/\1 \2/p' |
    head -1)
  [ -n "$words" ] || {
    echo "P2 JUMP FAIL: cannot decode _jump_addr from $ELF" >&2
    exit 2
  }
  set -- $words
  low=$(printf '%s\n' "$1" | sed 's/\(..\)\(..\)\(..\)\(..\)/\4\3\2\1/')
  high=$(printf '%s\n' "$2" | sed 's/\(..\)\(..\)\(..\)\(..\)/\4\3\2\1/')
  printf '0x%x\n' "$((0x$high * 4294967296 + 0x$low))"
  exit 0
fi

jump=$(printf '%s\n' "$dis" |
  sed -n 's/.*li[[:space:]]*t0,[[:space:]]*\(0x[0-9a-fA-F]*\).*/\1/p' |
  tail -1)
if [ -n "$jump" ]; then
  echo "$jump"
  exit 0
fi

hi=$(printf '%s\n' "$dis" |
  sed -n 's/.*lui[[:space:]]*t0,[[:space:]]*\(0x[0-9a-fA-F]*\).*/\1/p' |
  tail -1)
[ -n "$hi" ] || {
  echo "P2 JUMP FAIL: cannot find a next-stage address in $ELF" >&2
  exit 2
}
printf '0x%x\n' "$((hi << 12))"
exit 0
