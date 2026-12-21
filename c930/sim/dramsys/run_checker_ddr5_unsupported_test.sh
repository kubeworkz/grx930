#!/bin/bash
# Check that CheckerDDR5 stops the run with an error when it receives a command
# that the minimal DDR5 model does not support.
# Run from WSL. Requires DRAMSYS_ROOT to point at a built DRAMSys 5.7.0 tree
# (default: $HOME/DRAMSys).
set -e

HERE="$(cd "$(dirname "$0")" && pwd)"
DRAMSYS_ROOT="${DRAMSYS_ROOT:-$HOME/DRAMSys}"
BUILD_DIR="${BUILD_DIR:-$HERE/build}"
CONFIG="${1:-$HERE/configs/ddr5-bridge-smoke.json}"
case "$CONFIG" in
  /*) ;;
  *) CONFIG="$PWD/$CONFIG" ;;
esac

if [ ! -f "$DRAMSYS_ROOT/build/lib/libdramsys.so" ]; then
  echo "libdramsys.so not found under $DRAMSYS_ROOT/build/lib" >&2
  exit 1
fi

mkdir -p "$BUILD_DIR"

g++ -std=c++17 -O2 -DUSE_DRAMPOWER \
  -I"$DRAMSYS_ROOT/src" \
  -I"$DRAMSYS_ROOT/build/_deps/dramutils-src/include" \
  -I"$DRAMSYS_ROOT/build/_deps/nlohmann_json-src/include" \
  -I"$DRAMSYS_ROOT/build/_deps/fmt-src/include" \
  -I"$DRAMSYS_ROOT/build/_deps/drampower-src/src/DRAMPower" \
  -isystem "$DRAMSYS_ROOT/build/_deps/systemclanguage-src/src" \
  "$HERE/tb_checker_ddr5_unsupported.cpp" \
  -L"$DRAMSYS_ROOT/build/lib" \
  -Wl,-rpath,"$DRAMSYS_ROOT/build/lib" \
  -ldramsys -lsystemc -lDRAMPower -lsqlite3 \
  -o "$BUILD_DIR/tb_checker_ddr5_unsupported"

set +e
output="$(cd "$BUILD_DIR" && ./tb_checker_ddr5_unsupported "$CONFIG" 2>&1)"
rc=$?
set -e

if [ "$rc" -eq 0 ]; then
  echo "[checker-test] FAIL: run exited with status 0" >&2
  exit 1
fi
if ! printf '%s\n' "$output" | grep -Fq "Command not supported by the minimal DDR5 model: REFPB"; then
  echo "[checker-test] FAIL: missing unsupported command error" >&2
  printf '%s\n' "$output" | tail -20 >&2
  exit 1
fi
if printf '%s\n' "$output" | grep -Fq "[checker-test] FAIL"; then
  echo "[checker-test] FAIL: unsupported command was accepted" >&2
  exit 1
fi

echo "[checker-test] PASS (exit $rc)"
