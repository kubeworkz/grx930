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
  make_stub tmax2
}

run_case() {
  local label="$1"
  local expected_dft="$2"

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
    echo "FAIL: $label did not select $expected_dft"
    cat "$status"
    exit 1
  }
  echo "PASS: $label -> $expected_dft"
}

# testmax is preferred only when its help advertises dft_shell, even when
# dftc and dc_shell are also present.
reset_stubs
make_testmax yes
make_stub dftc
make_stub dc_shell
run_case "testmax-dft-shell" "testmax dft_shell"

# A testmax binary without the dft_shell subcommand falls through to dftc.
reset_stubs
make_testmax no
make_stub dftc
make_stub dc_shell
run_case "testmax-without-dft-shell-falls-back-to-dftc" "dftc"

# Without testmax dft_shell or dftc, fall through to dc_shell.
reset_stubs
make_testmax no
make_stub dc_shell
run_case "testmax-without-dft-shell-falls-back-to-dc-shell" "dc_shell"

echo "All G1 launcher selection tests passed."
