//--------------------------module instantiation--------------------------//
/*
riscv_core_branch_unit
#(
  .XLEN ()
)
u_riscv_core_branch_unit
(
  .i_branch_unit_srcA    ()
  ,.i_branch_unit_srcB   ()
  ,.i_branch_unit_funct3 ()
  ,.o_branch_unit_istaken()
);
*/
//////////////////////////////////////////////////////////////////////////
module riscv_core_branch_unit
#(
  parameter XLEN = 64
)
(
  input  logic [XLEN-1:0] i_branch_unit_srcA,
  input  logic [XLEN-1:0] i_branch_unit_srcB,
  input  logic [2:0]      i_branch_unit_funct3,
  input  logic            i_branch_unit_enable,
  output logic            o_branch_unit_istaken
);

// Balanced 64-bit compare from the E0b comparator probe: eight 8-bit slices
// with a three-level combine.  It stays combinational because a branch must
// resolve in EX in the same cycle as its target.
logic [7:0] eq_s;
logic [7:0] lt_s;
logic [3:0] eq1;
logic [3:0] lt1;
logic [1:0] eq2;
logic [1:0] lt2;
logic       eq_all;
logic       ltu_all;
logic       slt_all;
logic       istaken;

genvar i;
generate
  for (i = 0; i < 8; i++) begin : g_slice
    assign eq_s[i] = (i_branch_unit_srcA[8*i +: 8] ==
                      i_branch_unit_srcB[8*i +: 8]);
    assign lt_s[i] = (i_branch_unit_srcA[8*i +: 8] <
                      i_branch_unit_srcB[8*i +: 8]);
  end
endgenerate

// Level 1: four 16-bit groups.
assign eq1[0] = eq_s[0] & eq_s[1];
assign lt1[0] = lt_s[1] | (eq_s[1] & lt_s[0]);
assign eq1[1] = eq_s[2] & eq_s[3];
assign lt1[1] = lt_s[3] | (eq_s[3] & lt_s[2]);
assign eq1[2] = eq_s[4] & eq_s[5];
assign lt1[2] = lt_s[5] | (eq_s[5] & lt_s[4]);
assign eq1[3] = eq_s[6] & eq_s[7];
assign lt1[3] = lt_s[7] | (eq_s[7] & lt_s[6]);

// Level 2: two 32-bit groups.
assign eq2[0] = eq1[0] & eq1[1];
assign lt2[0] = lt1[1] | (eq1[1] & lt1[0]);
assign eq2[1] = eq1[2] & eq1[3];
assign lt2[1] = lt1[3] | (eq1[3] & lt1[2]);

// Level 3: full 64-bit compare.  For signed less-than, a sign difference
// decides the result; otherwise the unsigned comparison is correct.
assign eq_all  = eq2[0] & eq2[1];
assign ltu_all = lt2[1] | (eq2[1] & lt2[0]);
assign slt_all = (i_branch_unit_srcA[XLEN-1] ^ i_branch_unit_srcB[XLEN-1])
                 ? i_branch_unit_srcA[XLEN-1] : ltu_all;

always_comb begin : istaken_proc
  if (i_branch_unit_enable) begin
    case (i_branch_unit_funct3)
      3'b000:  istaken = eq_all;          // beq
      3'b001:  istaken = ~eq_all;         // bne
      3'b100:  istaken = slt_all;         // blt
      3'b101:  istaken = ~slt_all;        // bge
      3'b110:  istaken = ltu_all;         // bltu
      3'b111:  istaken = ~ltu_all;        // bgeu
      default: istaken = 1'b0;
    endcase
  end else begin
    istaken = 1'b0;
  end
end

assign o_branch_unit_istaken = istaken;

endmodule
