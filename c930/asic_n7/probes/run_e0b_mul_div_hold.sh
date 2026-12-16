#!/usr/bin/env bash
# Run the mul_div result-hold bench against the canonical and mirror trees.
set -euo pipefail
cd "$(dirname "$0")/.."
R=../../rv64imac/RTL
M=../asic_gf180mcu/openlane2_rtl/src
B=build
P=probes

for tree in canonical mirror; do
  if [ "$tree" = canonical ]; then S=$R; else S=$M; fi
  iverilog -g2012 -o "$B/e0b_mul_div_hold_$tree.vvp" \
    "$S/riscv_core_mul_div.sv" "$S/riscv_core_mul_div_ctrl.sv" \
    "$S/riscv_core_mul_in.sv" "$S/riscv_core_booth.sv" \
    "$S/riscv_core_mul_out.sv" "$S/riscv_core_div_in.sv" \
    "$S/riscv_core_non_restoring.sv" "$S/riscv_core_div_out.sv" \
    "$S/riscv_core_mux2x1.sv" "$S/riscv_core_add65_prefix.sv" \
    "$S/riscv_core_add32_prefix.sv" "$P/tb_e0b_mul_div_hold.sv"
  vvp "$B/e0b_mul_div_hold_$tree.vvp" | tee "$B/e0b_mul_div_hold_$tree.log"
done
