//--------------------------module instantiation--------------------------
/*
riscv_core_alu
#(
  .XLEN ()
)
u_riscv_core_alu
(
  .i_alu_srcA    ()
  ,.i_alu_srcB   ()
  ,.i_alu_control()
  ,.i_alu_isword ()
  ,.i_alu_isword ()
  ,.o_alu_result ()
);
*/
//////////////////////////////////////////////////////////////////////////
module riscv_core_alu 
#(parameter XLEN = 64)
(
  input  logic [XLEN-1:0] i_alu_srcA,
  input  logic [XLEN-1:0] i_alu_srcB,
  input  logic [3:0]      i_alu_control,
  input  logic            i_alu_isword,
  output logic [XLEN-1:0] o_alu_result
);
`ifndef SYNTHESIS
initial if (XLEN != 64) $error("riscv_core_alu requires XLEN=64 for riscv_core_add65_prefix");
`endif

logic [31:0] o_alu_resultword;
logic [64:0] alu_addsub;

// The flat E0b screen made the 64-bit + and - the worst path once the
// multiplier negate was fixed.  Use the divider's Kogge-Stone adder for both:
// i_add65_sub inverts B and adds 1, so one adder covers add and subtract.
riscv_core_add65_prefix u_riscv_core_add65_prefix_alu (
  .i_add65_a   ({1'b0, i_alu_srcA}),
  .i_add65_b   ({1'b0, i_alu_srcB}),
  .i_add65_sub (i_alu_control == 4'b0001),
  .o_add65_sum (alu_addsub),
  .o_add65_cout()
);
always_comb
  begin: result_proc
    o_alu_resultword = '0;   // default assign: 64-bit path never writes it, so without this the synthesis tools infer a latch
    if(!i_alu_isword)
      begin
        case (i_alu_control)
          4'b0000: o_alu_result = alu_addsub[63:0];                             // add/addi
          4'b0001: o_alu_result = alu_addsub[63:0];                             // sub
          4'b0110: o_alu_result = i_alu_srcA ^ i_alu_srcB;                      // xor/xori
          4'b0011: o_alu_result = i_alu_srcA | i_alu_srcB;                      // or/ori
          4'b0010: o_alu_result = i_alu_srcA & i_alu_srcB;                      // and/andi
          4'b0100: o_alu_result = $signed(i_alu_srcA) << i_alu_srcB[5:0];       // sll/slli
          4'b0111: o_alu_result = $signed(i_alu_srcA) >> i_alu_srcB[5:0];       // srl/srli
          4'b1111: o_alu_result = $signed(i_alu_srcA) >>> i_alu_srcB[5:0];      // sra/srai
          4'b0101: o_alu_result = $signed(i_alu_srcA) < $signed(i_alu_srcB);    // slt/slti
          4'b1000: o_alu_result = $unsigned(i_alu_srcA) < $unsigned(i_alu_srcB);// sltu/sltiu
          default: o_alu_result = 'hxxxx_xxxx_xxxx_xxxx;
        endcase
      end
    else
      begin
        case (i_alu_control)
          4'b0000: o_alu_resultword = alu_addsub[31:0];                         // addw/addwi
          4'b0001: o_alu_resultword = alu_addsub[31:0];                         // subw
          4'b0100: o_alu_resultword = $signed(i_alu_srcA[31:0]) << i_alu_srcB[4:0];   // sllw/sllwi
          4'b0111: o_alu_resultword = $signed(i_alu_srcA[31:0]) >> i_alu_srcB[4:0];   // srlw/srlwi
          4'b1111: o_alu_resultword = $signed(i_alu_srcA[31:0]) >>> i_alu_srcB[4:0];  // sraw/srawi
          default: o_alu_resultword = 'hxxxx_xxxx;
        endcase
        o_alu_result = {{32{o_alu_resultword[31]}}, o_alu_resultword};
      end
  end
endmodule