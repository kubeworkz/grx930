// Iterative non-restoring unsigned divider.
//
// The E0b critical path ran from the EX ALU-control register through div_in,
// the 64-bit ripple subtractor, div_out and the three EX result muxes.  The
// changes below keep that path out of one cycle:
//   * the divisor is captured when the operation starts;
//   * the 65-bit accumulator add/subtract uses a Kogge-Stone prefix adder;
//   * the raw quotient/remainder are registered after the last divide step;
//   * a correction cycle fixes the remainder, and an output cycle presents
//     done and the result.
// The result is two cycles later than before, but the divider handshake uses
// o_non_restoring_done, so the control FSM waits for it.
// XLEN must remain 64: riscv_core_add65_prefix is a fixed 65-bit helper.
module riscv_core_non_restoring
#(
  parameter XLEN = 64
)
(
  input  logic [XLEN-1:0] i_non_restoring_dividend,
  input  logic [XLEN-1:0] i_non_restoring_divisor,
  input  logic            i_non_restoring_en,
  input  logic            i_non_restoring_clk,
  input  logic            i_non_restoring_rstn,
  output logic            o_non_restoring_done,
  output logic [XLEN-1:0] o_non_restoring_quotient,
  output logic [XLEN-1:0] o_non_restoring_remainder
);

  typedef enum logic [1:0] {IDLE, DIVIDE, CORRECT, OUT} State;

  State state_reg, state_next;

  logic [XLEN-1:0]        dividend_reg, dividend_next;        // Q reg
  logic [XLEN-1:0]        divisor_reg, divisor_next;          // registered D
  logic [XLEN:0]          accumulator_reg, accumulator_next;  // A reg
  logic [$clog2(XLEN):0]  cnt_reg, cnt_next;                  // n counter
  logic [XLEN-1:0]        quotient_reg, quotient_next;
  logic [XLEN:0]          remainder_reg, remainder_next;
  logic [XLEN-1:0]        quotient_out, quotient_out_next;
  logic [XLEN-1:0]        remainder_out, remainder_out_next;

  logic [XLEN:0] shifted_acc;
  logic [XLEN:0] divisor_ext;
  logic [XLEN:0] addsub_result;
  logic [XLEN:0] corrected_remainder;

  assign divisor_ext = {{1{1'b0}}, divisor_reg};
  assign shifted_acc = {accumulator_reg[XLEN-1:0], dividend_reg[XLEN-1]};

  riscv_core_add65_prefix u_riscv_core_add65_prefix_addsub (
    .i_add65_a   (shifted_acc),
    .i_add65_b   (divisor_ext),
    .i_add65_sub (~accumulator_reg[XLEN]),
    .o_add65_sum (addsub_result),
    .o_add65_cout()
  );

  riscv_core_add65_prefix u_riscv_core_add65_prefix_correct (
    .i_add65_a   (remainder_reg),
    .i_add65_b   (divisor_ext),
    .i_add65_sub (1'b0),
    .o_add65_sum (corrected_remainder),
    .o_add65_cout()
  );

  always_ff @(posedge i_non_restoring_clk, negedge i_non_restoring_rstn)
    begin: state_register_proc
      if (!i_non_restoring_rstn)
        begin
          state_reg <= IDLE;
          dividend_reg <= '0;
          divisor_reg <= '0;
          accumulator_reg <= '0;
          cnt_reg <= XLEN;
          quotient_reg <= '0;
          remainder_reg <= '0;
          quotient_out <= '0;
          remainder_out <= '0;
        end
      else
        begin
          state_reg <= state_next;
          dividend_reg <= dividend_next;
          divisor_reg <= divisor_next;
          accumulator_reg <= accumulator_next;
          cnt_reg <= cnt_next;
          quotient_reg <= quotient_next;
          remainder_reg <= remainder_next;
          quotient_out <= quotient_out_next;
          remainder_out <= remainder_out_next;
        end
    end

  always_comb
    begin: next_state_logic_proc
      dividend_next = dividend_reg;
      divisor_next = divisor_reg;
      accumulator_next = accumulator_reg;
      cnt_next = cnt_reg;
      quotient_next = quotient_reg;
      remainder_next = remainder_reg;
      quotient_out_next = quotient_out;
      remainder_out_next = remainder_out;
      o_non_restoring_done = 1'b0;
      o_non_restoring_quotient = '0;
      o_non_restoring_remainder = '0;

      case (state_reg)
        IDLE:
          begin
            if (i_non_restoring_en)
              begin
                dividend_next = i_non_restoring_dividend;
                divisor_next = i_non_restoring_divisor;
                accumulator_next = '0;
                cnt_next = XLEN;
                state_next = DIVIDE;
              end
            else
              begin
                state_next = IDLE;
              end
          end

        DIVIDE:
          begin
            dividend_next = {dividend_reg[XLEN-2:0], 1'b0};
            accumulator_next = addsub_result;
            dividend_next[0] = ~accumulator_next[XLEN];
            cnt_next = cnt_reg - 1'b1;

            if (cnt_next == 0)
              begin
                quotient_next = dividend_next;
                remainder_next = accumulator_next;
                state_next = CORRECT;
              end
            else
              begin
                state_next = DIVIDE;
              end
          end

        CORRECT:
          begin
            // The quotient has no correction; this register gives the final
            // result muxes a short, already-registered source.
            quotient_out_next = quotient_reg;
            remainder_out_next = remainder_reg[XLEN] ? corrected_remainder[XLEN-1:0]
                                                    : remainder_reg[XLEN-1:0];
            state_next = OUT;
          end

        OUT:
          begin
            o_non_restoring_done = 1'b1;
            o_non_restoring_quotient = quotient_out;
            o_non_restoring_remainder = remainder_out;
            state_next = IDLE;
          end

        default:
          begin
            state_next = IDLE;
          end
      endcase
    end

endmodule
