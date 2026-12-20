#!/bin/bash
# Check that the minimal DDR5 model stops with an error for unsupported
# controller options: same-bank refresh, refresh management, and power-down.
# Run from WSL. Requires DRAMSYS_ROOT to point at a built DRAMSys 5.7.0 tree
# (default: $HOME/DRAMSys).
set -e

HERE="$(cd "$(dirname "$0")" && pwd)"
DRAMSYS_ROOT="${DRAMSYS_ROOT:-$HOME/DRAMSys}"
BUILD_DIR="${BUILD_DIR:-$HERE/build}"
CONFIGS="$HERE/configs"

if [ ! -f "$DRAMSYS_ROOT/build/lib/libdramsys.so" ]; then
  echo "libdramsys.so not found under $DRAMSYS_ROOT/build/lib" >&2
  exit 1
fi

mkdir -p "$BUILD_DIR"

g++ -std=c++17 -O2 -DUSE_DRAMPOWER \
  -I"$HERE" \
  -I"$DRAMSYS_ROOT/src" \
  -I"$DRAMSYS_ROOT/build/_deps/dramutils-src/include" \
  -I"$DRAMSYS_ROOT/build/_deps/nlohmann_json-src/include" \
  -I"$DRAMSYS_ROOT/build/_deps/fmt-src/include" \
  -I"$DRAMSYS_ROOT/build/_deps/drampower-src/src/DRAMPower" \
  -isystem "$DRAMSYS_ROOT/build/_deps/systemclanguage-src/src" \
  "$HERE/axi_tlm_bridge.cpp" \
  "$HERE/tb_axi_tlm_bridge.cpp" \
  -L"$DRAMSYS_ROOT/build/lib" \
  -Wl,-rpath,"$DRAMSYS_ROOT/build/lib" \
  -ldramsys -lsystemc -lDRAMPower -lsqlite3 \
  -o "$BUILD_DIR/tb_axi_tlm_bridge"

TMP_DIR="$(mktemp -d)"
trap 'rm -rf "$TMP_DIR"' EXIT

cp "$CONFIGS/ddr5-16Gbx8-4800.json" "$CONFIGS/ddr5-am-16Gbx8.json" "$TMP_DIR/"

run_case() {
  local name="$1"
  local mcconfig="$2"
  local expected="$3"
  local config="$TMP_DIR/ddr5-neg-$name.json"
  local output
  local rc

  sed -e "s/\"mcconfig\": \"fr_fcfs.json\"/\"mcconfig\": \"$mcconfig\"/" \
    -e "s/\"SimulationName\": \"ddr5-bridge-smoke\"/\"SimulationName\": \"ddr5-neg-$name\"/" \
    -e "s/\"simulationid\": \"ddr5-bridge-smoke\"/\"simulationid\": \"ddr5-neg-$name\"/" \
    "$CONFIGS/ddr5-bridge-smoke.json" > "$config"

  set +e
  output="$(cd "$BUILD_DIR" && ./tb_axi_tlm_bridge "$config" 2>&1)"
  rc=$?
  set -e

  if [ "$rc" -eq 0 ]; then
    echo "[neg] FAIL $name: run exited with status 0" >&2
    return 1
  fi
  if ! printf '%s\n' "$output" | grep -Fq "$expected"; then
    echo "[neg] FAIL $name: missing error: $expected" >&2
    printf '%s\n' "$output" | tail -20 >&2
    return 1
  fi
  if printf '%s\n' "$output" | grep -Fq "[tb] PASS"; then
    echo "[neg] FAIL $name: run reached [tb] PASS" >&2
    return 1
  fi
  echo "[neg] PASS $name (exit $rc)"
}

failed=0

sed 's/"RefreshPolicy": "AllBank"/"RefreshPolicy": "SameBank"/' \
  "$CONFIGS/fr_fcfs.json" > "$TMP_DIR/neg-samebank.json"
run_case samebank neg-samebank.json \
  "The minimal DDR5 model supports only all-bank refresh." || failed=1

sed 's/"RefreshManagement": false/"RefreshManagement": true/' \
  "$CONFIGS/fr_fcfs.json" > "$TMP_DIR/neg-refresh-management.json"
run_case refresh_management neg-refresh-management.json \
  "The minimal DDR5 model does not support refresh management." || failed=1

sed 's/"PowerDownPolicy": "NoPowerDown"/"PowerDownPolicy": "Staggered"/' \
  "$CONFIGS/fr_fcfs.json" > "$TMP_DIR/neg-power-down.json"
run_case power_down neg-power-down.json \
  "The minimal DDR5 model does not support power-down." || failed=1

if [ "$failed" -ne 0 ]; then
  echo "[neg] FAIL" >&2
  exit 1
fi

echo "[neg] PASS"
