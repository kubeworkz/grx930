foreach lib [split $::env(E0_LIBS) " "] {
  if {$lib ne ""} { read_liberty $lib }
}
read_lef /work/c930/asic_n7/asap7/lef/asap7_tech_1x_201209.lef
read_lef /work/c930/asic_n7/asap7/lef/asap7sc7p5t_28_R_1x_220121a.lef
set netlist build/riscv_core_top_e0_$::env(E0_CORNER).v
if {[info exists ::env(E0_NETLIST)]} { set netlist $::env(E0_NETLIST) }
puts "E0_NETLIST $netlist"
read_verilog $netlist
link_design riscv_core_top
read_sdc constraints/e0.sdc
puts "E0_CORNER $::env(E0_CORNER)"
report_wns
report_tns
report_design_area
report_checks -path_delay max -group_count 8 -digits 4 -fields {slew cap fanout}
exit
