module riscv_core_mul_out
#(
  parameter XLEN = 64
)
(
  input  logic              i_mul_out_srcA_Dsign,
  input  logic              i_mul_out_srcB_Dsign,
  input  logic              i_mul_out_srcA_Wsign,
  input  logic              i_mul_out_srcB_Wsign,
  input  logic [1:0]        i_mul_out_control,
  input  logic              i_mul_out_isword,
  input  logic [2*XLEN-1:0] i_mul_out_product,
  output logic [XLEN-1:0]   o_mul_out_result
);

`ifndef SYNTHESIS
initial if (XLEN != 64) $error("riscv_core_mul_out requires XLEN=64");
`endif

logic [1:0] srcA_srcB_sign;             
logic [1:0] srcA_srcB_word_sign;

logic [2*XLEN-1:0] product;
logic [2*XLEN-1:0] comp_product;

localparam [1:0] MUL    = 2'b00;        
localparam [1:0] MULH   = 2'b01;        
localparam [1:0] MULHSU = 2'b10;        
localparam [1:0] MULHU  = 2'b11;        
localparam [1:0] MULW   = 2'b00;

assign srcA_srcB_sign = {i_mul_out_srcA_Dsign, i_mul_out_srcB_Dsign};
assign srcA_srcB_word_sign = {i_mul_out_srcA_Wsign, i_mul_out_srcB_Wsign};

assign product = i_mul_out_product;
// ~product + 1 is the two's-complement negate of the 128-bit product.  In
// the flat E0b screen ABC made this the worst path: a 128-bit ripple.  Use two
// 65-bit Kogge-Stone adds, with the low carry feeding the high half.
logic [64:0] comp_low;
logic [64:0] comp_high;

riscv_core_add65_prefix u_riscv_core_add65_prefix_comp_low (
  .i_add65_a   ({1'b0, ~i_mul_out_product[63:0]}),
  .i_add65_b   (65'd1),
  .i_add65_sub (1'b0),
  .o_add65_sum (comp_low),
  .o_add65_cout()
);

riscv_core_add65_prefix u_riscv_core_add65_prefix_comp_high (
  .i_add65_a   ({1'b0, ~i_mul_out_product[127:64]}),
  .i_add65_b   ({64'b0, comp_low[64]}),
  .i_add65_sub (1'b0),
  .o_add65_sum (comp_high),
  .o_add65_cout()
);

assign comp_product = {comp_high[63:0], comp_low[63:0]};

always_comb
  begin: instr_proc
    if (!i_mul_out_isword) 
      begin
        case (i_mul_out_control)
          MUL:
            begin
              if (^srcA_srcB_sign)
                begin
                  o_mul_out_result = comp_product[XLEN-1:0];
                end
              else
                begin
                  o_mul_out_result = product[XLEN-1:0];
                end
            end
          MULH:
            begin
              if (^srcA_srcB_sign)
                begin
                  o_mul_out_result = comp_product[2*XLEN-1:XLEN];
                end
              else
                begin
                  o_mul_out_result = product[2*XLEN-1:XLEN];
                end
            end
          MULHSU:
            begin
              casex (srcA_srcB_sign)
                2'b0x:
                  begin
                    o_mul_out_result = product[2*XLEN-1:XLEN];
                  end 
                2'b1x:
                  begin
                    o_mul_out_result = comp_product[2*XLEN-1:XLEN];
                  end
                default:
                  begin
                    o_mul_out_result = product[2*XLEN-1:XLEN];
                  end
              endcase
            end
          MULHU:
            begin
              o_mul_out_result = product[2*XLEN-1:XLEN];
            end
          default:
            begin
              o_mul_out_result = product[XLEN-1:0];
            end
        endcase
      end
    else
      begin
        case (i_mul_out_control)
          MULW:
            begin
              if (^srcA_srcB_word_sign)
                begin
                  o_mul_out_result = {{(XLEN/2){comp_product[XLEN/2-1]}}, {comp_product[XLEN/2-1:0]}};
                end
              else
                begin
                  o_mul_out_result = {{(XLEN/2){product[XLEN/2-1]}}, {product[XLEN/2-1:0]}};
                end
            end
          default:
            begin
              o_mul_out_result = {{(XLEN/2){product[XLEN/2-1]}}, product[XLEN/2-1:0]};
            end
        endcase
      end
  end

endmodule