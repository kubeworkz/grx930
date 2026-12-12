module riscv_core_mul_out
#(
  parameter XLEN = 64
)
(
  input  logic [1:0]        i_mul_out_control,
  input  logic              i_mul_out_isword,
  input  logic [2*XLEN-1:0] i_mul_out_product,
  output logic [XLEN-1:0]   o_mul_out_result
);

`ifndef SYNTHESIS
initial if (XLEN != 64) $error("riscv_core_mul_out requires XLEN=64");
`endif

localparam [1:0] MUL    = 2'b00;

logic [2*XLEN-1:0] product;

assign product = i_mul_out_product;

// The booth now presents the two's-complement product: mul_in selects the
// operands so the unsigned booth array produces the signed result directly.
// The result path therefore has only the half select and the word sign
// extension; there is no 128-bit negate here.
always_comb
  begin: instr_proc
    if (!i_mul_out_isword)
      begin
        case (i_mul_out_control)
          MUL:
            o_mul_out_result = product[XLEN-1:0];
          default:
            o_mul_out_result = product[2*XLEN-1:XLEN];
        endcase
      end
    else
      begin
        o_mul_out_result = {{(XLEN/2){product[XLEN/2-1]}}, product[XLEN/2-1:0]};
      end
  end

endmodule
