#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_ROOT="$(cd "$SCRIPT_DIR/../../.." && pwd)"
PROD="$PROJECT_ROOT/build/production"
DFT="$PROD/dft"

mkdir -p "$DFT"

missing=()

# DFT Compiler normally runs inside Design Compiler (dc_shell); current TestMAX
# DFT uses testmax dft_shell. A testmax binary alone does not prove that the
# dft_shell subcommand is present, so require its help to advertise it.
if command -v testmax >/dev/null 2>&1 && testmax -help 2>&1 | grep -q 'dft_shell'; then
  dft_launcher="testmax dft_shell"
elif command -v dftc >/dev/null 2>&1; then
  dft_launcher="dftc"
elif command -v dc_shell >/dev/null 2>&1; then
  dft_launcher="dc_shell"
else
  dft_launcher=""
  missing+=("testmax dft_shell (verified via testmax -help), dftc, or dc_shell (DFT Compiler/TestMAX DFT)")
fi

# The docs-only Tcl skeletons carry GRX930_G1_SKELETON_NOT_EVIDENCE. Refuse them
# as G1 inputs so file presence cannot turn into a READY_TO_RUN claim before a
# licensed, real insertion/ATPG flow replaces them.
#
# TestMAX ATPG uses tmax2; legacy TetraMAX uses tmax/tmax64. Some licensed
# installs also expose a tetramax wrapper.
if command -v tmax2 >/dev/null 2>&1; then
  atpg_launcher="tmax2"
elif command -v tetramax >/dev/null 2>&1; then
  atpg_launcher="tetramax"
elif command -v tmax64 >/dev/null 2>&1; then
  atpg_launcher="tmax64"
elif command -v tmax >/dev/null 2>&1; then
  atpg_launcher="tmax"
else
  atpg_launcher=""
  missing+=("tmax2, tetramax, tmax64, or tmax (TestMAX/TetraMAX ATPG)")
fi

check_script() {
  local script="$1"
  if [ ! -s "$script" ] || [ ! -r "$script" ]; then
    missing+=("$script")
  elif grep -qF 'GRX930_G1_SKELETON_NOT_EVIDENCE' "$script"; then
    missing+=("$script (skeleton marker present; not G1 evidence)")
  elif ! grep -qvE '^[[:space:]]*(#|$)' "$script"; then
    missing+=("$script (comment-only or empty; not G1 evidence)")
  fi
}

check_script "$DFT/dft_insert.tcl"
check_script "$DFT/atpg.tcl"

if [ "${#missing[@]}" -ne 0 ]; then
  {
    echo "gate=G1"
    echo "status=BLOCKED"
    echo "generated_utc=$(date -u +%Y-%m-%dT%H:%M:%SZ)"
    echo "owner=DFT lead (unassigned)"
    for f in "${missing[@]}"; do echo "missing=$f"; done
    echo "note=No DFT insertion or ATPG result is claimed."
  } | tee "$DFT/G1_status.txt"
  exit 2
fi

echo "gate=G1" > "$DFT/G1_status.txt"
echo "status=READY_TO_RUN" >> "$DFT/G1_status.txt"
echo "note=Tool and script presence only; dft=${dft_launcher} atpg=${atpg_launcher}; signoff still requires the G1 exit criteria and owner signature." >> "$DFT/G1_status.txt"
cat "$DFT/G1_status.txt"
