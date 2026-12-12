# E0 zero-wire constraints. ASAP7 Liberty time unit is 1 ps, so 1 ns = 1000 and 15 % = 150.
create_clock -name core_clk -period 1000 [get_ports i_riscv_core_clk]
set_input_delay 150 -clock core_clk [all_inputs]
set_output_delay 150 -clock core_clk [all_outputs]
set_false_path -from [get_ports i_riscv_core_rst_n]
