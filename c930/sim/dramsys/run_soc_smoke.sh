#!/bin/bash
# Build and run the GRX930 SoC-level DRAMSys smoke test.
#
# MODE=cpu (default) runs the CPU DDR smoke firmware. MODE=npu runs the
# NPU GEMM smoke firmware. MODE=video runs the virtual display and keyboard
# smoke firmware. MODE=doom runs a free-running 320x200 video firmware with
# host keys read from stdin; it requires FIRMWARE. MODE=doom_smoke runs the
# permanent 320x200 Doom smoke firmware with its test WAD and feeds the test
# keys on stdin. Override FIRMWARE to use another image.
#
# Optional environment for MODE=doom (and --max-cycles for all modes):
#   MAX_CYCLES        stop after this many cycles (0 = no limit)
#   WAD               WAD file to preload into DRAM
#   WAD_ADDR          WAD DRAM base address (default 0x00800000)
#   FRAME_LIMIT       write at most this many PPM frames (0 = all)
#   KEY_HOLD_CYCLES   release a held host key after this many cycles
#
# The Verilator model is generated with $VERILATOR_BIN, then compiled in WSL
# with g++ together with AxiTlmBridge, the SystemC harness, and DRAMSys.
# Requires a built public DRAMSys 5.7.0 tree at $DRAMSYS_ROOT (default
# $HOME/DRAMSys).
#
# When VERILATOR_BIN is the Windows oss-cad-suite verilator_bin.exe, run this
# script from WSL (WSL can execute it) and point VERILATOR_INC at the matching
# share/verilator/include directory. BUILD_DIR must be on a drive visible to
# Windows; the default c930/build/soc_dramsys_smoke is.
set -e

HERE="$(cd "$(dirname "$0")" && pwd)"
C930="$(cd "$HERE/../.." && pwd)"
BUILD_DIR="${BUILD_DIR:-$C930/build/soc_dramsys_smoke}"
CONFIG="${CONFIG:-$HERE/configs/ddr4-bridge-smoke.json}"
MODE="${MODE:-cpu}"
DEFAULT_WAD=""
if [ "$MODE" = "npu" ]; then
  DEFAULT_FIRMWARE="$HERE/firmware/soc_npu_gemm_smoke.hex"
elif [ "$MODE" = "video" ]; then
  DEFAULT_FIRMWARE="$HERE/firmware/soc_video_keyboard.hex"
elif [ "$MODE" = "doom" ]; then
  DEFAULT_FIRMWARE=""
elif [ "$MODE" = "doom_smoke" ]; then
  DEFAULT_FIRMWARE="$HERE/firmware/soc_doom_smoke.hex"
  DEFAULT_WAD="$HERE/firmware/soc_doom_smoke.wad"
elif [ "$MODE" = "cpu" ]; then
  DEFAULT_FIRMWARE="$HERE/firmware/soc_ddr_smoke.hex"
else
  echo "Unknown MODE '$MODE' (use cpu, npu, video, doom, or doom_smoke)." >&2
  exit 1
fi
FIRMWARE="${FIRMWARE:-$DEFAULT_FIRMWARE}"
MAX_CYCLES="${MAX_CYCLES:-}"
WAD="${WAD:-$DEFAULT_WAD}"
WAD_ADDR="${WAD_ADDR:-}"
FRAME_LIMIT="${FRAME_LIMIT:-}"
KEY_HOLD_CYCLES="${KEY_HOLD_CYCLES:-}"
DRAMSYS_ROOT="${DRAMSYS_ROOT:-$HOME/DRAMSys}"
JOBS="${JOBS:-2}"

# Resolve caller-supplied relative paths before changing directory.
case "$BUILD_DIR" in /*) ;; *) BUILD_DIR="$PWD/$BUILD_DIR" ;; esac
case "$CONFIG" in /*) ;; *) CONFIG="$PWD/$CONFIG" ;; esac
if [ -n "$FIRMWARE" ]; then
  case "$FIRMWARE" in /*) ;; *) FIRMWARE="$PWD/$FIRMWARE" ;; esac
fi
if [ -n "$WAD" ]; then
  case "$WAD" in /*) ;; *) WAD="$PWD/$WAD" ;; esac
fi
case "$DRAMSYS_ROOT" in /*) ;; *) DRAMSYS_ROOT="$PWD/$DRAMSYS_ROOT" ;; esac

if [ -z "${VERILATOR_BIN:-}" ]; then
  if [ -x "$C930/toolchain/oss-cad-suite/bin/verilator_bin.exe" ]; then
    VERILATOR_BIN="$C930/toolchain/oss-cad-suite/bin/verilator_bin.exe"
  elif [ -x "$C930/toolchain/oss-cad-suite/bin/verilator" ]; then
    VERILATOR_BIN="$C930/toolchain/oss-cad-suite/bin/verilator"
  elif command -v verilator >/dev/null 2>&1; then
    VERILATOR_BIN="$(command -v verilator)"
  else
    echo "Verilator not found. Set VERILATOR_BIN and VERILATOR_INC." >&2
    exit 1
  fi
fi

if [ -z "${VERILATOR_INC:-}" ]; then
  if [ -n "${VERILATOR_ROOT:-}" ] && [ -d "$VERILATOR_ROOT/include" ]; then
    VERILATOR_INC="$VERILATOR_ROOT/include"
  else
    VERILATOR_INC="$C930/toolchain/oss-cad-suite/share/verilator/include"
  fi
fi
if [ ! -d "$VERILATOR_INC" ] || [ ! -f "$VERILATOR_INC/verilated.cpp" ]; then
  echo "Verilator include directory not found: $VERILATOR_INC" >&2
  echo "Set VERILATOR_INC to the share/verilator/include directory." >&2
  exit 1
fi
if [ -z "${VERILATOR_ROOT:-}" ]; then
  if [ -d "$(dirname "$VERILATOR_INC")/include" ]; then
    VERILATOR_ROOT="$(cd "$(dirname "$VERILATOR_INC")" && pwd)"
  fi
fi
export VERILATOR_ROOT
if [[ "$VERILATOR_BIN" == *.exe ]]; then
  # WSL passes only variables listed in WSLENV to Windows executables. The /p
  # flag converts the WSL path to a Windows path for verilator_bin.exe.
  export WSLENV="${WSLENV:+$WSLENV:}VERILATOR_ROOT/p"
fi

if [ ! -f "$DRAMSYS_ROOT/build/lib/libdramsys.so" ]; then
  echo "libdramsys.so not found under $DRAMSYS_ROOT/build/lib" >&2
  exit 1
fi
if [ ! -f "$CONFIG" ]; then
  echo "DRAMSys config not found: $CONFIG" >&2
  exit 1
fi
if [ -z "$FIRMWARE" ]; then
  echo "Set FIRMWARE for MODE=$MODE." >&2
  exit 1
fi
if [ ! -f "$FIRMWARE" ]; then
  echo "Firmware hex not found: $FIRMWARE" >&2
  exit 1
fi
if [ -n "$WAD" ] && [ ! -f "$WAD" ]; then
  echo "WAD not found: $WAD" >&2
  exit 1
fi

# Keep the caller's stdin for the simulation; build tools must not drain a
# piped host key stream in MODE=doom.
exec 3<&0
exec </dev/null

GEN_DIR="$BUILD_DIR/gen"
RUN_DIR="$BUILD_DIR/run"
# run_soc_smoke_all.sh builds once and reuses the harness for the other modes.
if [ "${SOC_SMOKE_SKIP_BUILD:-0}" = "1" ]; then
  if [ ! -x "$BUILD_DIR/tb_soc_dramsys" ]; then
    echo "Built harness not found: $BUILD_DIR/tb_soc_dramsys" >&2
    exit 1
  fi
  mkdir -p "$RUN_DIR"
else
rm -rf "$GEN_DIR"
mkdir -p "$GEN_DIR" "$RUN_DIR"

CORE_RTL=$(ls ../rv64imac/RTL/*.sv)
NPU_RTL="\
  rtl/c930_fp16_mul.sv \
  rtl/c930_bf16_mul.sv \
  rtl/c930_fp_mul.sv \
  rtl/c930_fp16_acc.sv \
  rtl/c930_cla_sub.sv \
  rtl/c930_cla_comp.sv \
  rtl/c930_fx_acc.sv \
  rtl/c930_tensor_pe.sv \
  rtl/c930_systolic_array.sv \
  rtl/c930_npu_act.sv \
  rtl/c930_npu_core.sv \
  rtl/c930_npu_csr.sv \
  rtl/c930_npu_dma.sv \
  rtl/c930_npu_top.sv"
SOC_FULL_RTL="$NPU_RTL \
  rtl/c930_ddr.sv \
  rtl/c930_mmio_bridge.sv \
  rtl/c930_soc_top.sv \
  rtl/c930_l2.sv \
  rtl/c930_axi_crossbar.sv \
  rtl/c930_axi_dma_arb.sv \
  rtl/c930_axi_cache_adapter.sv \
  rtl/c930_bootrom.sv \
  rtl/c930_uart.sv \
  rtl/c930_video.sv \
  rtl/c930_keyboard.sv \
  rtl/c930_aplic.sv \
  rtl/c930_mmio_arb.sv"

cd "$C930"
GEN_REL="$(python3 -c 'import os,sys; print(os.path.relpath(sys.argv[1], sys.argv[2]))' "$GEN_DIR" "$C930")"

echo "[soc-smoke] Verilating c930_soc_axi_verilator ..."
"$VERILATOR_BIN" --cc \
  -Wall -Wno-DECLFILENAME -Wno-fatal \
  -Wno-EOFNEWLINE -Wno-REDEFMACRO -Wno-UNUSEDSIGNAL -Wno-UNUSEDPARAM \
  -Wno-PINMISSING -Wno-UNOPTFLAT -Wno-WIDTH -Wno-CASEX \
  --threads 1 --Mdir "$GEN_REL" \
  -I../rv64imac/RTL \
  --top-module c930_soc_axi_verilator \
  sim/c930_soc_axi_verilator.sv \
  $CORE_RTL $SOC_FULL_RTL

DRAMSYS_FLAGS=(
  -DUSE_DRAMPOWER
  -I"$HERE"
  -I"$DRAMSYS_ROOT/src"
  -I"$DRAMSYS_ROOT/build/_deps/dramutils-src/include"
  -I"$DRAMSYS_ROOT/build/_deps/nlohmann_json-src/include"
  -I"$DRAMSYS_ROOT/build/_deps/fmt-src/include"
  -I"$DRAMSYS_ROOT/build/_deps/drampower-src/src/DRAMPower"
  -isystem "$DRAMSYS_ROOT/build/_deps/systemclanguage-src/src"
)

echo "[soc-smoke] Compiling bridge and harness ..."
cd "$GEN_DIR"
g++ -std=c++17 -O1 -pthread -I"$VERILATOR_INC" -I. \
  "${DRAMSYS_FLAGS[@]}" \
  -c "$HERE/axi_tlm_bridge.cpp" -o axi_tlm_bridge.o
g++ -std=c++17 -O1 -pthread -I"$VERILATOR_INC" -I. \
  "${DRAMSYS_FLAGS[@]}" \
  -c "$HERE/tb_soc_dramsys.cpp" -o tb_soc_dramsys.o

gen_cpp=()
for f in *.cpp; do
  [ -e "$f" ] && gen_cpp+=("$f")
done
if [ "${#gen_cpp[@]}" -eq 0 ]; then
  echo "Verilator produced no C++ files in $GEN_DIR" >&2
  exit 1
fi
echo "[soc-smoke] Compiling ${#gen_cpp[@]} Verilator C++ files (jobs=$JOBS) ..."
printf '%s\n' "${gen_cpp[@]}" | xargs -P "$JOBS" -I{} \
  g++ -std=c++17 -O1 -pthread -I"$VERILATOR_INC" -I. -c "{}" -o "{}.o"

echo "[soc-smoke] Compiling Verilator runtime ..."
g++ -std=c++17 -O1 -pthread -I"$VERILATOR_INC" -I. \
  -c "$VERILATOR_INC/verilated.cpp" -o verilated.o
g++ -std=c++17 -O1 -pthread -I"$VERILATOR_INC" -I. \
  -c "$VERILATOR_INC/verilated_threads.cpp" -o verilated_threads.o

echo "[soc-smoke] Linking ..."
gen_obj=()
for f in *.cpp; do
  [ -e "$f" ] && gen_obj+=("$f.o")
done
g++ -std=c++17 -O1 -pthread \
  -o "$BUILD_DIR/tb_soc_dramsys" \
  tb_soc_dramsys.o axi_tlm_bridge.o "${gen_obj[@]}" \
  verilated.o verilated_threads.o \
  -L"$DRAMSYS_ROOT/build/lib" \
  -Wl,-rpath,"$DRAMSYS_ROOT/build/lib" \
  -ldramsys -lsystemc -lDRAMPower -lsqlite3
fi

ARGS=("$CONFIG" "$FIRMWARE" "$MODE")
if [ -n "$MAX_CYCLES" ]; then ARGS+=(--max-cycles "$MAX_CYCLES"); fi
if [ -n "$WAD" ]; then ARGS+=(--wad "$WAD"); fi
if [ -n "$WAD_ADDR" ]; then ARGS+=(--wad-addr "$WAD_ADDR"); fi
if [ -n "$FRAME_LIMIT" ]; then ARGS+=(--frame-limit "$FRAME_LIMIT"); fi
if [ -n "$KEY_HOLD_CYCLES" ]; then ARGS+=(--key-hold-cycles "$KEY_HOLD_CYCLES"); fi
cd "$RUN_DIR"
if [ "$MODE" = "doom_smoke" ]; then
  printf 'A\033[C' | "$BUILD_DIR/tb_soc_dramsys" "${ARGS[@]}"
  exit $?
fi
exec "$BUILD_DIR/tb_soc_dramsys" "${ARGS[@]}" <&3
