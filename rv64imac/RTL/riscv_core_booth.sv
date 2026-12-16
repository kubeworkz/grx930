module riscv_core_booth
#(
  parameter XLEN = 64
)
(
  input  logic [XLEN-1:0]   i_booth_multiplicand,
  input  logic [XLEN-1:0]   i_booth_multilpier,
  input  logic              i_booth_signed,
  input  logic              i_booth_en,
  input  logic              i_booth_clk,
  input  logic              i_booth_rstn,
  output logic              o_booth_done,
  output logic [2*XLEN-1:0] o_booth_product
);
`ifndef SYNTHESIS
initial if (XLEN != 64) $error("riscv_core_booth requires XLEN=64 for riscv_core_add65_prefix");
`endif

typedef enum logic [1:0] {IDLE, MUL, DONE} State;

State state_reg, state_next;

logic [XLEN-1:0]        multiplier_reg, multiplier_next;          // M reg
logic [XLEN-1:0]        accumulator_reg, accumulator_next;  // A reg
logic [$clog2(XLEN):0]  cnt_reg, cnt_next;                  // n counter
logic [XLEN:0]          booth_sum;                          // 65-bit add result

// Booth shift sign bits.  Bit XLEN of the add result is the carry in
// unsigned mode and the sign in signed mode.  A zero multiplier bit adds
// nothing, so signed mode shifts the accumulator sign back in and unsigned
// mode shifts in 0.
logic add_sign;
logic shift_sign;

assign add_sign   = booth_sum[XLEN];
assign shift_sign = i_booth_signed ? accumulator_reg[XLEN-1] : 1'b0;

// The flat E0b screen showed this add as the worst path: ABC mapped the
// 64-bit accumulator add as a 64-stage ripple.  Use the same Kogge-Stone
// prefix adder as the divider; {carry, sum} is the 65-bit add result.
riscv_core_add65_prefix u_riscv_core_add65_prefix_booth (
  .i_add65_a   (i_booth_signed ? {accumulator_reg[XLEN-1], accumulator_reg} : {1'b0, accumulator_reg}),
  .i_add65_b   (i_booth_signed ? {i_booth_multiplicand[XLEN-1], i_booth_multiplicand} : {1'b0, i_booth_multiplicand}),
  .i_add65_sub (1'b0),
  .o_add65_sum (booth_sum),
  .o_add65_cout()
);
    
always_ff @(posedge i_booth_clk, negedge i_booth_rstn)
  begin: state_register_proc
    if (!i_booth_rstn) 
      begin
        state_reg <= IDLE;
        multiplier_reg <= 0;
        accumulator_reg <= 0;
        cnt_reg <= 64;
      end
    else
      begin
        state_reg <= state_next;
        multiplier_reg <= multiplier_next;
        accumulator_reg <= accumulator_next;
        cnt_reg <= cnt_next;
      end
  end

always_comb
  begin: next_state_logic_proc
    multiplier_next = multiplier_reg;
    accumulator_next = accumulator_reg;
    state_next = state_reg;
    cnt_next = cnt_reg;
    o_booth_done = 1'b0;
    // The held register pair drives the result path in every state.  The DONE
    // state no longer selects the product, so state_reg[1] does not start the
    // result mux.
    o_booth_product = {accumulator_reg, multiplier_reg};
    case (state_reg)
      IDLE:
        begin
          if (i_booth_en)
            begin
              multiplier_next = i_booth_multilpier;
              accumulator_next = 0;
              cnt_next = 64;
              state_next = MUL;
            end
          else
            begin
              state_next = IDLE;
            end
        end
      MUL:
        begin
          // Shift the 65-bit accumulator and the multiplier right together.
          // The add result already holds its 65th bit: the carry in unsigned
          // mode, the sign in signed mode.
          if (multiplier_reg[0])
            begin
              accumulator_next = {add_sign, booth_sum[XLEN-1:1]};
              multiplier_next  = {booth_sum[0], multiplier_reg[XLEN-1:1]};
            end
          else
            begin
              accumulator_next = {shift_sign, accumulator_reg[XLEN-1:1]};
              multiplier_next  = {accumulator_reg[0], multiplier_reg[XLEN-1:1]};
            end
          cnt_next = cnt_reg - 1;
          if (cnt_next == 0) 
            begin
              state_next = DONE;
            end
          else
            begin
              state_next = MUL;
            end
        end
      DONE:
        begin
          state_next = IDLE;
          o_booth_done = 1'b1;
        end
      default:
        begin
          state_next = IDLE;
        end
    endcase
  end

endmodule