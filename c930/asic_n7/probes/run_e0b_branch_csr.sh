#!/usr/bin/env bash
# Focused E0b branch/CSR check.
#
# 1. Static: the canonical, mirror and archived tops must have no
#    instr_addr_miss_ex / ex_target_lsb / branch target or mismatch names,
#    and must tie i_csr_unit_instr_addr_misaligned to 1'b0.  The branch units
#    must have no target/mismatch ports.
# 2. Dynamic: run tb_e0b_branch_csr, which checks all branch funct3, edge and
#    random operands, the ebreak/ecall/illegal/misaligned CSR causes, and the
#    old (taken && target[0]) condition with the CSR input tied to 0.
# 3. Top-level: Yosys elaboration of the mirror top; the CSR cell's
#    i_csr_unit_instr_addr_misaligned must be the constant 1'b0.
set -euo pipefail
cd "$(dirname "$0")/.."
ROOT=../..

TOPS=(
  "$ROOT/rv64imac/RTL/riscv_core_top.sv"
  "../asic_gf180mcu/openlane2_rtl/src/riscv_core_top.sv"
  "$ROOT/rv64imac/RTL/Branch_Predicition/TOP WITH BRANCH PREDICTION/riscv_core_top.sv"
)
BRANCHES=(
  "$ROOT/rv64imac/RTL/riscv_core_branch_unit.sv"
  "../asic_gf180mcu/openlane2_rtl/src/riscv_core_branch_unit.sv"
)

fail=0
for f in "${TOPS[@]}"; do
  if grep -nE 'instr_addr_miss_ex|ex_target_lsb|branch_unit_targetPC|branch_unit_addr_mismatch' "$f"; then
    echo "STATIC_FAIL leftover in $f"
    fail=1
  fi
  if ! grep -q "i_csr_unit_instr_addr_misaligned(1'b0)" "$f"; then
    echo "STATIC_FAIL missing CSR tie in $f"
    fail=1
  fi
done
for f in "${BRANCHES[@]}"; do
  if grep -nE 'targetPC|addr_mismatch' "$f"; then
    echo "STATIC_FAIL branch port in $f"
    fail=1
  fi
done
if [ "$fail" -ne 0 ]; then
  echo "STATIC_FAIL"
  exit 1
fi
echo "STATIC_PASS"

# Top-level elaboration: the mirror top's CSR cell must have its misaligned
# input connected to the constant 1'b0.  If the old net returns, the JSON
# connection is a wire name and the check fails.
if ! command -v docker >/dev/null 2>&1; then
  echo "TOP_TIE_FAIL docker not found"
  exit 1
fi
IMAGE=openroad/orfs@sha256:f9aecc32b6c4557b4744998ac249704057c9962327a0437b569736573cb001a3
HOST_WORKTREE=${HOST_WORKTREE:-C:/Users/kubew/grx930-n7}

# Keep the Yosys file list in step with the screen's synth script.
{
  sed -n '1,/^hierarchy/p' scripts/e0b_synth_TT.ys
  echo 'proc'
  echo 'write_json /work/c930/asic_n7/build/e0b_top_tie.json'
} > probes/e0b_top_tie.ys

set +e
docker run --rm --entrypoint bash -v "$HOST_WORKTREE:/work" "$IMAGE" -lc "
  export PATH=/OpenROAD-flow-scripts/tools/install/yosys/bin:\$PATH
  cd /work/c930/asic_n7
  yosys -Q -s probes/e0b_top_tie.ys > build/e0b_top_tie_yosys.log 2>&1
  rc=\$?
  echo YOSYS_EXIT=\$rc
  exit \$rc"
rc=$?
set -e
if [ "$rc" -ne 0 ]; then
  echo "TOP_TIE_FAIL yosys exit $rc"
  exit 1
fi
python - <<'PY'
import json, sys
d = json.load(open('build/e0b_top_tie.json'))
top = d.get('modules', {}).get('riscv_core_top')
if not top:
    print('TOP_TIE_FAIL no riscv_core_top module')
    sys.exit(1)
found = False
for name, cell in top.get('cells', {}).items():
    if cell.get('type') == 'riscv_core_csr_unit':
        found = True
        conn = cell.get('connections', {}).get('i_csr_unit_instr_addr_misaligned')
        print('CSR_CELL', name, 'MISALIGNED_CONN', conn)
        if conn not in (['0'], ["1'0"]):
            print('TOP_TIE_FAIL CSR misaligned input is not constant 0')
            sys.exit(1)
if not found:
    print('TOP_TIE_FAIL no CSR cell')
    sys.exit(1)
print('TOP_TIE_PASS')
PY

iverilog -g2012 -o build/tb_e0b_branch_csr.vvp \
  probes/tb_e0b_branch_csr.sv \
  "$ROOT/rv64imac/RTL/riscv_core_branch_unit.sv" \
  "$ROOT/rv64imac/RTL/riscv_core_csr_unit.sv" \
  > build/e0b_branch_csr_compile.log 2>&1
set +e
vvp build/tb_e0b_branch_csr.vvp > build/e0b_branch_csr_check.log 2>&1
rc=$?
set -e
cat build/e0b_branch_csr_check.log
exit "$rc"
