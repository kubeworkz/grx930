#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SOURCE_SCRIPT="$SCRIPT_DIR/g1_dft.sh"

[ -s "$SOURCE_SCRIPT" ] || { echo "FAIL: missing $SOURCE_SCRIPT"; exit 1; }

tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT

stub="$tmp/stub"
runroot="$tmp/project"
status="$runroot/build/production/dft/G1_status.txt"
mkdir -p "$stub" "$runroot/build/production/run" "$runroot/build/production/dft"
cp "$SOURCE_SCRIPT" "$runroot/build/production/run/g1_dft.sh"
chmod +x "$runroot/build/production/run/g1_dft.sh"
printf '# test stub\n' > "$runroot/build/production/dft/dft_insert.tcl"
printf '# test stub\n' > "$runroot/build/production/dft/atpg.tcl"

make_stub() {
  local name="$1"
  cat > "$stub/$name" <<'EOF'
#!/usr/bin/env bash
exit 0
EOF
  chmod +x "$stub/$name"
}

make_testmax() {
  local advertises="$1"
  if [ "$advertises" = yes ]; then
    cat > "$stub/testmax" <<'EOF'
#!/usr/bin/env bash
if [ "${1:-}" = "-help" ]; then
  echo "TestMAX commands: testmax dft_shell"
  exit 0
fi
exit 0
EOF
  else
    cat > "$stub/testmax" <<'EOF'
#!/usr/bin/env bash
if [ "${1:-}" = "-help" ]; then
  echo "TestMAX commands: testmax only"
  exit 0
fi
exit 0
EOF
  fi
  chmod +x "$stub/testmax"
}

reset_stubs() {
  rm -f "$stub"/*
}

run_case() {
  local label="$1"
  local expected_dft="$2"
  local expected_atpg="$3"

  set +e
  PATH="$stub:$PATH" bash "$runroot/build/production/run/g1_dft.sh" > "$tmp/$label.out" 2>&1
  local rc=$?
  set -e

  if [ "$rc" -ne 0 ]; then
    echo "FAIL: $label exited $rc"
    cat "$tmp/$label.out"
    exit 1
  fi
  grep -qx 'status=READY_TO_RUN' "$status" || {
    echo "FAIL: $label did not report READY_TO_RUN"
    cat "$status"
    exit 1
  }
  grep -Fq "dft=$expected_dft " "$status" || {
    echo "FAIL: $label did not select DFT $expected_dft"
    cat "$status"
    exit 1
  }
  grep -Fq "atpg=$expected_atpg;" "$status" || {
    echo "FAIL: $label did not select ATPG $expected_atpg"
    cat "$status"
    exit 1
  }
  echo "PASS: $label -> dft=$expected_dft atpg=$expected_atpg"
}

# testmax is preferred only when its help advertises dft_shell, even when
# dftc and dc_shell are also present.
reset_stubs
make_testmax yes
make_stub dftc
make_stub dc_shell
make_stub tmax2
run_case "testmax-dft-shell" "testmax dft_shell" "tmax2"

# A testmax binary without the dft_shell subcommand falls through to dftc.
reset_stubs
make_testmax no
make_stub dftc
make_stub dc_shell
make_stub tmax2
run_case "testmax-without-dft-shell-falls-back-to-dftc" "dftc" "tmax2"

# Without testmax dft_shell or dftc, fall through to dc_shell.
reset_stubs
make_testmax no
make_stub dc_shell
make_stub tmax2
run_case "testmax-without-dft-shell-falls-back-to-dc-shell" "dc_shell" "tmax2"

# ATPG selection order: tmax2 -> tetramax -> tmax64 -> tmax.
reset_stubs
make_stub dc_shell
make_stub tmax2
make_stub tetramax
make_stub tmax64
make_stub tmax
run_case "atpg-prefers-tmax2" "dc_shell" "tmax2"

reset_stubs
make_stub dc_shell
make_stub tetramax
make_stub tmax64
make_stub tmax
run_case "atpg-falls-back-to-tetramax" "dc_shell" "tetramax"

reset_stubs
make_stub dc_shell
make_stub tmax64
make_stub tmax
run_case "atpg-falls-back-to-tmax64" "dc_shell" "tmax64"

reset_stubs
make_stub dc_shell
make_stub tmax
run_case "atpg-falls-back-to-tmax" "dc_shell" "tmax"

echo "All G1 launcher selection tests passed."
