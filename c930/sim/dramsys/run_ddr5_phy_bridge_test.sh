#!/bin/bash
# Run the nonzero-PHY DDR5 bridge smoke config and check the golden read and
# write response latencies. Run from WSL. Requires DRAMSYS_ROOT to point at a
# built public DRAMSys 5.7.0 tree (default: $HOME/DRAMSys).
set -e

HERE="$(cd "$(dirname "$0")" && pwd)"
C930_DIR="$(cd "$HERE/../.." && pwd)"
DRAMSYS_ROOT="${DRAMSYS_ROOT:-$HOME/DRAMSys}"
BUILD_DIR="${BUILD_DIR:-$C930_DIR/build/dramsys_phy_bridge}"
CONFIG="$HERE/configs/ddr5-bridge-smoke-phy.json"

if [ ! -f "$DRAMSYS_ROOT/build/lib/libdramsys.so" ]; then
  echo "libdramsys.so not found under $DRAMSYS_ROOT/build/lib" >&2
  exit 1
fi

set +e
output="$(DRAMSYS_ROOT="$DRAMSYS_ROOT" BUILD_DIR="$BUILD_DIR" bash "$HERE/run_bridge_test.sh" "$CONFIG" 2>&1)"
rc=$?
set -e

if [ "$rc" -ne 0 ]; then
  echo "[phy-bridge] FAIL: bridge exited with status $rc" >&2
  printf '%s\n' "$output" | tail -20 >&2
  exit 1
fi

check_line() {
  if ! printf '%s\n' "$output" | grep -Fxq "$1"; then
    echo "[phy-bridge] FAIL: missing expected line: $1" >&2
    printf '%s\n' "$output" | tail -20 >&2
    exit 1
  fi
}

check_line "[tb] PASS"
check_line "[tb] write id=0 addr=0x4000 bresp=0 latency_cycles=51"
check_line "[tb] write id=1 addr=0x6000 bresp=0 latency_cycles=131"
check_line "[tb] write id=2 addr=0x8000 bresp=0 latency_cycles=212"
check_line "[tb] write id=3 addr=0x12000 bresp=0 latency_cycles=293"
check_line "[tb] write id=4 addr=0x10000 bresp=0 latency_cycles=326"
check_line "[tb] read id=0 addr=0x4000 rresp=0 latency_cycles=92 data=match"
check_line "[tb] read id=1 addr=0x6000 rresp=0 latency_cycles=140 data=match"
check_line "[tb] read id=2 addr=0x8000 rresp=0 latency_cycles=187 data=match"
check_line "[tb] read id=3 addr=0x10000 rresp=0 latency_cycles=38 data=match"
check_line "[tb] read id=4 addr=0x12000 rresp=0 latency_cycles=195 data=match"

echo "[phy-bridge] PASS"
