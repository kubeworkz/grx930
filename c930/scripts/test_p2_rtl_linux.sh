#!/bin/sh
# Synthetic self-test for scripts/build_p2_opensbi.sh,
# scripts/link_p2_rtl_linux.sh and scripts/run_p2_rtl_linux.sh.
# It does not link or boot a real P2 target.

set -u

SCRIPT_DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
BUILD=$SCRIPT_DIR/build_p2_opensbi.sh
LINK=$SCRIPT_DIR/link_p2_rtl_linux.sh
RUN=$SCRIPT_DIR/run_p2_rtl_linux.sh
REAL_ELF=$SCRIPT_DIR/testdata/opensbi-1.9-fw_jump-lp64-0x40000000.elf
REAL_README=$SCRIPT_DIR/testdata/opensbi-1.9-fw_jump-lp64-0x40000000.README.md
REAL_OBJDUMP=${P2_REAL_OBJDUMP:-}
TMP=$(mktemp -d "${TMPDIR:-/tmp}/p2-wrapper-test.XXXXXX") || exit 2
trap 'rm -rf "$TMP"' EXIT HUP INT TERM

mkdir -p "$TMP/p2/probe" "$TMP/opensbi" "$TMP/opensbi-src"
: >"$TMP/p2/probe/p2_mcounteren_probe.S"
: >"$TMP/p2/probe/p2_mcounteren_probe.ld"

cat >"$TMP/cc" <<'EOF'
#!/bin/sh
printf '%s\n' "$@" >"$CC_LOG"
base=
out=
while [ $# -gt 0 ]; do
  case $1 in
  *--defsym=P2_PROBE_BASE=*) base=${1##*--defsym=P2_PROBE_BASE=} ;;
  -o) out=$2; shift 2; continue ;;
  esac
  shift
done
[ -n "$out" ] || exit 2
[ -n "$base" ] || exit 2
base=$((base))

put8() {
  esc=$(printf '%03o' "$(( $1 & 255 ))")
  printf "\\$esc" >>"$2"
}
put16() {
  value=$1
  put8 "$value" "$2"
  put8 "$((value >> 8))" "$2"
}
put32() {
  value=$1
  put16 "$value" "$2"
  put16 "$((value >> 16))" "$2"
}
put64() {
  value=$1
  put32 "$value" "$2"
  put32 "$((value >> 32))" "$2"
}

: >"$out"
printf '\177ELF\002\001\001\000' >>"$out"
i=0
while [ "$i" -lt 8 ]; do
  put8 0 "$out"
  i=$((i + 1))
done
put16 2 "$out"
put16 243 "$out"
put32 1 "$out"
put64 "$base" "$out"
put64 64 "$out"
put64 0 "$out"
put32 0 "$out"
put16 64 "$out"
put16 56 "$out"
put16 1 "$out"
put16 64 "$out"
put16 0 "$out"
put16 0 "$out"

put32 1 "$out"
put32 5 "$out"
put64 120 "$out"
put64 "$base" "$out"
put64 "$base" "$out"
put64 16 "$out"
put64 16 "$out"
put64 4096 "$out"
i=0
while [ "$i" -lt 16 ]; do
  put8 0 "$out"
  i=$((i + 1))
done
exit 0
EOF

cat >"$TMP/make" <<'EOF'
#!/bin/sh
printf '%s\n' "$@" >"$MAKE_LOG"
src=
while [ $# -gt 0 ]; do
  case $1 in
  -C) src=$2; shift 2; continue ;;
  esac
  shift
done
[ -n "$src" ] || exit 2
built=$src/build/platform/generic/firmware
mkdir -p "$built" || exit 2
printf 'FW_JUMP_ADDR=%s\n' "$P2_PROBE_BASE" >"$built/fw_jump.bin"
printf 'FW_JUMP_ADDR=%s\n' "$P2_PROBE_BASE" >"$built/fw_jump.elf"
EOF

cat >"$TMP/objdump" <<'EOF'
#!/bin/sh
file=
while [ $# -gt 0 ]; do
  case $1 in
  -d) ;;
  *) file=$1 ;;
  esac
  shift
done
[ -r "$file" ] || exit 2
sed -n 's/^FW_JUMP_ADDR=/li t0, /p' "$file"
EOF

cat >"$TMP/objcopy" <<'EOF'
#!/bin/sh
out=
while [ $# -gt 0 ]; do
  case $1 in
  -O) shift 2 ;;
  *)
    out=$1
    shift
    ;;
  esac
done
[ -n "$out" ] || exit 2
printf 'P2_PROBE_PAYLOAD\n' >"$out"
EOF

cat >"$TMP/qemu" <<'EOF'
#!/bin/sh
printf '%s\n' "$@" >"$QEMU_LOG"
firmware=
payload=
load=
while [ $# -gt 0 ]; do
  case $1 in
  -bios) firmware=$2; shift 2; continue ;;
  loader,file=*)
    rest=${1#loader,file=}
    payload=${rest%%,*}
    rest=${rest#*,addr=}
    load=${rest%%,*}
    ;;
  esac
  shift
done
[ -r "$firmware" ] || { echo "fake QEMU: no readable firmware: $firmware" >&2; exit 1; }
[ -r "$payload" ] || { echo "fake QEMU: no readable payload: $payload" >&2; exit 1; }
[ -n "$load" ] || { echo "fake QEMU: no loader address" >&2; exit 1; }
[ "$load" = "$P2_OPENSBI_JUMP" ] || { echo "fake QEMU: OpenSBI jumps to $P2_OPENSBI_JUMP, not loader address $load" >&2; exit 1; }
[ "$P2_OPENSBI_JUMP" = "$P2_PROBE_BASE" ] || { echo "fake QEMU: OpenSBI jump $P2_OPENSBI_JUMP is not P2_PROBE_BASE=$P2_PROBE_BASE" >&2; exit 1; }
printf 'P2_OPENSBI_JUMP=%s\n' "$P2_OPENSBI_JUMP" >>"$QEMU_LOG"
printf 'P2_EXEC_BASE=%s\n' "$load" >>"$QEMU_LOG"
cat <<'LOG'
P2_PROBE_PASS synthetic test
LOG
EOF
chmod +x "$TMP/cc" "$TMP/make" "$TMP/objcopy" "$TMP/objdump" "$TMP/qemu"

failures=0
real_ran=0

run_unset() {
  name=$1
  script=$2
  expected=$3
  out=$TMP/$name.out

  (
    unset P2_PROBE_BASE
    P2_ROOT=$TMP
    P2_CC=$TMP/cc
    P2_OBJCOPY=$TMP/objcopy
    P2_QEMU=$TMP/qemu
    P2_FW=$TMP/fw_jump.bin
    P2_FW_ELF=$TMP/fw_jump.elf
    P2_OBJDUMP=$TMP/objdump
    P2_PAYLOAD=$TMP/p2/build/p2_mcounteren_probe.bin
    P2_LOG=$TMP/$name.log
    P2_TIMEOUT=5
    export P2_ROOT P2_CC P2_OBJCOPY P2_QEMU P2_FW P2_FW_ELF P2_OBJDUMP
    export P2_PAYLOAD P2_LOG P2_TIMEOUT
    "$script"
  ) >"$out" 2>&1
  status=$?

  if [ "$status" -ne 2 ]; then
    echo "FAIL: $name: status $status, expected 2" >&2
    sed -n '1,80p' "$out" >&2
    failures=$((failures + 1))
    return
  fi
  if ! grep -q "$expected" "$out"; then
    echo "FAIL: $name: missing diagnostic: $expected" >&2
    sed -n '1,80p' "$out" >&2
    failures=$((failures + 1))
    return
  fi

  echo "PASS: $name (status $status)"
}

run_set() {
  name=$1
  script=$2
  expected=$3
  want=${4:-0}
  base=${5:-0x40000000}
  fw=${6:-$TMP/fw_jump.bin}
  fw_elf=${7:-$TMP/fw_jump.elf}
  objdump=${8:-$TMP/objdump}
  out=$TMP/$name.out

  (
    P2_PROBE_BASE=$base
    P2_ROOT=$TMP
    P2_CC=$TMP/cc
    P2_OBJCOPY=$TMP/objcopy
    P2_QEMU=$TMP/qemu
    P2_FW=$fw
    P2_FW_ELF=$fw_elf
    P2_OBJDUMP=$objdump
    P2_PAYLOAD=$TMP/p2/build/p2_mcounteren_probe.bin
    P2_LOG=$TMP/$name.log
    P2_TIMEOUT=5
    CC_LOG=$TMP/cc.args
    QEMU_LOG=$TMP/qemu.args
    export P2_PROBE_BASE P2_ROOT P2_CC P2_OBJCOPY P2_QEMU P2_FW P2_FW_ELF P2_OBJDUMP
    export P2_PAYLOAD P2_LOG P2_TIMEOUT CC_LOG QEMU_LOG
    "$script"
  ) >"$out" 2>&1
  status=$?

  if [ "$status" -ne "$want" ]; then
    echo "FAIL: $name: status $status, expected $want" >&2
    sed -n '1,80p' "$out" >&2
    failures=$((failures + 1))
    return
  fi
  if ! grep -q "$expected" "$out"; then
    echo "FAIL: $name: missing success status: $expected" >&2
    sed -n '1,80p' "$out" >&2
    failures=$((failures + 1))
    return
  fi

  echo "PASS: $name (status $status)"
}

read_le() {
  file=$1
  offset=$2
  count=$3
  set -- $(od -An -tu1 -v -j "$offset" -N "$count" "$file")
  value=0
  factor=1
  while [ $# -gt 0 ]; do
    value=$((value + $1 * factor))
    factor=$((factor * 256))
    shift
  done
  echo "$value"
}

check_elf() {
  file=$1
  expected=$2
  if [ ! -r "$file" ]; then
    echo "FAIL: link-set: missing ELF output: $file" >&2
    failures=$((failures + 1))
    return
  fi

  entry=$(read_le "$file" 24 8)
  load_type=$(read_le "$file" 64 4)
  p_offset=$(read_le "$file" 72 8)
  vaddr=$(read_le "$file" 80 8)
  paddr=$(read_le "$file" 88 8)
  p_filesz=$(read_le "$file" 96 8)
  p_memsz=$(read_le "$file" 104 8)
  file_size=$(wc -c <"$file" | tr -d ' ')

  if [ "$entry" -ne "$expected" ]; then
    echo "FAIL: link-set: ELF entry $entry, expected $expected" >&2
    failures=$((failures + 1))
  fi
  if [ "$load_type" -ne 1 ]; then
    echo "FAIL: link-set: ELF segment type $load_type, expected PT_LOAD" >&2
    failures=$((failures + 1))
  fi
  if [ "$vaddr" -ne "$expected" ] || [ "$paddr" -ne "$expected" ]; then
    echo "FAIL: link-set: ELF LOAD at $vaddr/$paddr, expected $expected" >&2
    failures=$((failures + 1))
  fi
  if [ "$p_filesz" -le 0 ]; then
    echo "FAIL: link-set: ELF LOAD has zero file size" >&2
    failures=$((failures + 1))
  fi
  if [ $((p_offset + p_filesz)) -gt "$file_size" ]; then
    echo "FAIL: link-set: ELF LOAD exceeds the file ($p_offset+$p_filesz > $file_size)" >&2
    failures=$((failures + 1))
  fi
  if [ "$p_memsz" -lt "$p_filesz" ]; then
    echo "FAIL: link-set: ELF LOAD memory size is smaller than its file size" >&2
    failures=$((failures + 1))
  fi
}

run_unset link-unset "$LINK" "P2 LINK FAIL: P2_PROBE_BASE is unset"
run_unset run-unset "$RUN" "P2 RUN FAIL: P2_PROBE_BASE is unset"

if [ -e "$TMP/p2/build/p2_mcounteren_probe.bin" ]; then
  echo "FAIL: link-set: payload existed before the link" >&2
  failures=$((failures + 1))
fi

P2_PROBE_BASE=0x40000000 \
P2_ROOT=$TMP \
P2_OPENSBI_SRC=$TMP/opensbi-src \
P2_FW=$TMP/fw_jump.bin \
P2_FW_ELF=$TMP/fw_jump.elf \
P2_MAKE=$TMP/make \
MAKE_LOG=$TMP/make.args \
  "$BUILD" >"$TMP/build.out" 2>&1
build_status=$?
if [ "$build_status" -ne 0 ] || [ ! -s "$TMP/fw_jump.bin" ] || [ ! -s "$TMP/fw_jump.elf" ]; then
  echo "FAIL: build-opensbi: status $build_status; missing firmware or ELF" >&2
  sed -n '1,80p' "$TMP/build.out" >&2
  failures=$((failures + 1))
fi

run_set link-set "$LINK" "P2 LINK STATUS: 0"
check_elf "$TMP/p2/build/p2_mcounteren_probe.elf" "$((0x40000000))"
cp "$TMP/fw_jump.elf" "$TMP/fw_jump.elf.save"
printf 'FW_JUMP_ADDR=0x30000000\n' >"$TMP/fw_jump.elf"
run_set run-mismatch "$RUN" "OpenSBI jump 0x30000000 does not match" 2
cp "$TMP/fw_jump.elf.save" "$TMP/fw_jump.elf"

run_set run-set "$RUN" "P2 RUN STATUS: 0"

if ! grep -q -- "--defsym=P2_PROBE_BASE=0x40000000" "$TMP/cc.args"; then
  echo "FAIL: link-set: linker base did not match the manifest value" >&2
  failures=$((failures + 1))
fi

if [ ! -s "$TMP/p2/build/p2_mcounteren_probe.bin" ]; then
  echo "FAIL: run-set: no payload from the link step" >&2
  failures=$((failures + 1))
fi

if ! grep -q -- "$TMP/p2/build/p2_mcounteren_probe.bin" "$TMP/qemu.args"; then
  echo "FAIL: run-set: QEMU did not load the link payload" >&2
  failures=$((failures + 1))
fi

if ! grep -q -- "loader,file=$TMP/p2/build/p2_mcounteren_probe.bin,addr=0x40000000" "$TMP/qemu.args"; then
  echo "FAIL: run-set: QEMU did not load the payload at P2_PROBE_BASE" >&2
  failures=$((failures + 1))
fi

if ! grep -q -- "-bios" "$TMP/qemu.args"; then
  echo "FAIL: run-set: QEMU did not boot OpenSBI" >&2
  failures=$((failures + 1))
fi

if ! grep -q -- "P2_OPENSBI_JUMP=0x40000000" "$TMP/qemu.args"; then
  echo "FAIL: run-set: OpenSBI jump did not match P2_PROBE_BASE" >&2
  failures=$((failures + 1))
fi

if ! grep -q -- "P2_EXEC_BASE=0x40000000" "$TMP/qemu.args"; then
  echo "FAIL: run-set: fake QEMU did not execute at P2_PROBE_BASE" >&2
  failures=$((failures + 1))
fi

if [ ! -r "$REAL_ELF" ]; then
  echo "FAIL: real-opensbi: missing checked-in fixture: $REAL_ELF" >&2
  failures=$((failures + 1))
elif [ ! -r "$REAL_README" ]; then
  echo "FAIL: real-opensbi: missing provenance README: $REAL_README" >&2
  failures=$((failures + 1))
elif ! command -v sha256sum >/dev/null 2>&1; then
  echo "FAIL: real-opensbi: sha256sum is required to check the fixture" >&2
  failures=$((failures + 1))
else
  expected_sha=$(sed -n 's/^SHA-256:.*/&/p' "$REAL_README" | sed -n 's/^SHA-256:[[:space:]]*\([0-9a-fA-F]\{64\}\)$/\1/p' | head -1)
  actual_sha=$(sha256sum "$REAL_ELF" | cut -d' ' -f1)
  if [ -z "$expected_sha" ]; then
    echo "FAIL: real-opensbi: README has no SHA-256" >&2
    failures=$((failures + 1))
  elif [ "$actual_sha" != "$expected_sha" ]; then
    echo "FAIL: real-opensbi: fixture SHA-256 $actual_sha does not match README $expected_sha" >&2
    failures=$((failures + 1))
  elif [ -z "$REAL_OBJDUMP" ]; then
    echo "SKIP: real-opensbi: set P2_REAL_OBJDUMP to a riscv64 objdump" >&2
  elif [ ! -x "$REAL_OBJDUMP" ]; then
    echo "FAIL: real-opensbi: P2_REAL_OBJDUMP is not executable: $REAL_OBJDUMP" >&2
    failures=$((failures + 1))
  else
    real_ran=1
    run_set run-real "$RUN" "P2 RUN STATUS: 0" 0 0x40000000 \
      "$REAL_ELF" "$REAL_ELF" "$REAL_OBJDUMP"
    if ! grep -q -- "P2_OPENSBI_JUMP=0x40000000" "$TMP/qemu.args"; then
      echo "FAIL: real-opensbi: extractor missed the real fw_next_addr" >&2
      failures=$((failures + 1))
    fi
    if ! grep -q -- "P2_EXEC_BASE=0x40000000" "$TMP/qemu.args"; then
      echo "FAIL: real-opensbi: execution did not reach the real jump address" >&2
      failures=$((failures + 1))
    fi
  fi
fi

if [ "$failures" -ne 0 ]; then
  echo "$failures synthetic P2 self-test(s) failed" >&2
  exit 1
fi

if [ "$real_ran" -eq 1 ]; then
  echo "6/6 synthetic P2 self-tests passed"
else
  echo "5/5 synthetic P2 self-tests passed; real OpenSBI skipped"
fi
exit 0
