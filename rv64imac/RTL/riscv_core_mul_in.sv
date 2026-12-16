module riscv_core_mul_in
#(
  parameter XLEN = 64
)
( 
  input   logic [XLEN-1:0] i_mul_in_srcA,
  input   logic [XLEN-1:0] i_mul_in_srcB,
  input   logic [1:0]      i_mul_in_control,
  input   logic            i_mul_in_isword,
  output  logic [XLEN-1:0] o_mul_in_multiplicand,
  output  logic [XLEN-1:0] o_mul_in_multiplier,
  output  logic            o_mul_in_booth_signed
);

localparam [1:0] MUL    = 2'b00;
localparam [1:0] MULH   = 2'b01;
localparam [1:0] MULHSU = 2'b10;
localparam [1:0] MULHU  = 2'b11;

logic [XLEN-1:0] srcA_comp;
logic [XLEN-1:0] srcB_comp;

logic [XLEN-1:0]   srcA_word;
logic [XLEN-1:0]   srcA_word_comp;
logic [XLEN/2-1:0] srcB_word_comp;

assign srcA_comp = ~i_mul_in_srcA + 1'b1;
assign srcB_comp = ~i_mul_in_srcB + 1'b1;

// Word operands: sign-extend the low 32 bits before the negation, so the
// 64-bit multiplicand keeps the two's-complement value of the 32-bit result.
assign srcA_word      = {{(XLEN/2){i_mul_in_srcA[XLEN/2-1]}}, i_mul_in_srcA[XLEN/2-1:0]};
assign srcA_word_comp = ~srcA_word + 1'b1;
assign srcB_word_comp = ~i_mul_in_srcB[XLEN/2-1:0] + 1'b1;

// The signed flag tells the booth to sign-extend the multiplicand.  MUL/MULH
// negate the multiplicand when the multiplier is negative, so the product is
// the two's-complement product.  MULHSU keeps the signed multiplicand.  The
// one exception is A = -2^(XLEN-1) with a negative multiplier: its magnitude
// 2^(XLEN-1) is not a signed XLEN-bit value, so the 0x8000... pattern must be
// treated as unsigned.
assign o_mul_in_booth_signed =
  i_mul_in_isword ? 1'b1 :
  (i_mul_in_control == MULHU) ? 1'b0 :
  !((i_mul_in_control == MUL || i_mul_in_control == MULH) &&
    i_mul_in_srcB[XLEN-1] &&
    (i_mul_in_srcA == {1'b1, {(XLEN-1){1'b0}}}));

always_comb
  begin: instr_proc
    if (!i_mul_in_isword)
      begin
        case (i_mul_in_control)
          MUL, MULH:
            begin
              o_mul_in_multiplicand = i_mul_in_srcB[XLEN-1] ? srcA_comp : i_mul_in_srcA;
              o_mul_in_multiplier   = i_mul_in_srcB[XLEN-1] ? srcB_comp : i_mul_in_srcB;
            end
          MULHSU:
            begin
              o_mul_in_multiplicand = i_mul_in_srcA;
              o_mul_in_multiplier   = i_mul_in_srcB;
            end
          MULHU:
            begin
              o_mul_in_multiplicand = i_mul_in_srcA;
              o_mul_in_multiplier   = i_mul_in_srcB;
            end
          default:
            begin
              o_mul_in_multiplicand = i_mul_in_srcA;
              o_mul_in_multiplier   = i_mul_in_srcB;
            end
        endcase
      end
    else
      begin
        o_mul_in_multiplicand = i_mul_in_srcB[XLEN/2-1] ? srcA_word_comp : srcA_word;
        o_mul_in_multiplier   = i_mul_in_srcB[XLEN/2-1] ? srcB_word_comp : i_mul_in_srcB[XLEN/2-1:0];
      end
  end

endmodule
