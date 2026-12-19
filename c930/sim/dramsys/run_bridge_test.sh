#!/bin/bash
# Build and run the AXI-to-TLM bridge test against a DRAMSys build.
# Run from WSL. Requires DRAMSYS_ROOT to point at a built public DRAMSys 5.7.0
# tree (default: $HOME/DRAMSys).
set -e

HERE="$(cd "$(dirname "$0")" && pwd)"
DRAMSYS_ROOT="${DRAMSYS_ROOT:-$HOME/DRAMSys}"
BUILD_DIR="${BUILD_DIR:-$HERE/build}"
CONFIG="${1:-$HERE/configs/ddr4-bridge-smoke.json}"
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

cd "$BUILD_DIR"
exec ./tb_axi_tlm_bridge "$CONFIG"
