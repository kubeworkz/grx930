#!/bin/bash
# Run all DRAMSys SoC smoke modes through run_soc_smoke.sh.
# Every mode runs even if an earlier mode fails. Exit nonzero if any mode fails.
set -u

HERE="$(cd "$(dirname "$0")" && pwd)"
MODES=(cpu npu video doom_smoke)
failed=()
skip_build=0

for mode in "${MODES[@]}"; do
  echo "[soc-smoke-all] === $mode ==="
  if (
    unset FIRMWARE MAX_CYCLES WAD WAD_ADDR FRAME_LIMIT KEY_HOLD_CYCLES
    MODE="$mode" SOC_SMOKE_SKIP_BUILD="$skip_build" \
      bash "$HERE/run_soc_smoke.sh"
  ); then
    echo "[soc-smoke-all] $mode: PASS"
  else
    rc=$?
    echo "[soc-smoke-all] $mode: FAIL (exit $rc)" >&2
    failed+=("$mode")
  fi
  skip_build=1
done

if [ "${#failed[@]}" -ne 0 ]; then
  echo "[soc-smoke-all] FAILED: ${failed[*]}" >&2
  exit 1
fi

echo "[soc-smoke-all] PASS: ${MODES[*]}"
