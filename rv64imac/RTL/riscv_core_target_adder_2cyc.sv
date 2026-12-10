// Two-cycle target adder, split across the ID and EX stages.
//
// The low 32-bit prefix half adds the PC and immediate while the instruction
// is in ID.  Its sum, carry and the high-half inputs are registered at the
// ID/EX edge.  The high 32-bit prefix half then adds them in EX, and the
// resulting target feeds pc_plus_imm in the same EX cycle as the branch
// comparator.  This removes the full 64-bit carry chain from either stage
// without adding a branch resolution cycle.
module riscv_core_target_adder_2cyc (
  input  logic        i_clk,
  input  logic        i_rst_n,
  input  logic        i_pipe_clr,
  input  logic        i_pipe_en_n,
  input  logic [63:0] i_id_pc,
  input  logic [63:0] i_id_imm,
  output logic [63:0] o_ex_target
);

  logic [31:0] low_sum;
  logic        low_carry;
  logic [31:0] high_sum;
  logic [31:0] high_a_q;
  logic [31:0] high_b_q;
  logic [31:0] low_sum_q;
  logic        carry_q;

  riscv_core_add32_prefix u_low (
    .i_add32_a   (i_id_pc[31:0]),
    .i_add32_b   (i_id_imm[31:0]),
    .i_add32_cin (1'b0),
    .o_add32_sum (low_sum),
    .o_add32_cout(low_carry)
  );

  riscv_core_add32_prefix u_high (
    .i_add32_a   (high_a_q),
    .i_add32_b   (high_b_q),
    .i_add32_cin (carry_q),
    .o_add32_sum (high_sum),
    .o_add32_cout()
  );

  // Match the ID/EX pipeline register controls: a flush clears the target,
  // and a stall holds it.  A branch in EX uses the target in the same cycle,
  // before the flush edge retires its ID/EX entry.
  always_ff @(posedge i_clk, negedge i_rst_n) begin
    if (!i_rst_n) begin
      high_a_q  <= 32'b0;
      high_b_q  <= 32'b0;
      low_sum_q <= 32'b0;
      carry_q   <= 1'b0;
    end else if (i_pipe_clr) begin
      high_a_q  <= 32'b0;
      high_b_q  <= 32'b0;
      low_sum_q <= 32'b0;
      carry_q   <= 1'b0;
    end else if (!i_pipe_en_n) begin
      high_a_q  <= i_id_pc[63:32];
      high_b_q  <= i_id_imm[63:32];
      low_sum_q <= low_sum;
      carry_q   <= low_carry;
    end
  end

  assign o_ex_target = {high_sum, low_sum_q};

endmodule
