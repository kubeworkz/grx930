// 32-bit Kogge-Stone prefix adder for the two-cycle target adder.
// The E0b probe showed this prefix is fast enough for one 32-bit half per
// pipeline stage at both TT and SS.  The carry-in is folded into the first
// generate term so the low half starts at cin=0 and the high half uses the
// registered carry from the low half.
module riscv_core_add32_prefix (
  input  logic [31:0] i_add32_a,
  input  logic [31:0] i_add32_b,
  input  logic        i_add32_cin,
  output logic [31:0] o_add32_sum,
  output logic        o_add32_cout
);

  logic [31:0] p [0:5];
  logic [31:0] g [0:5];

  assign p[0] = i_add32_a ^ i_add32_b;
  assign g[0] = (i_add32_a & i_add32_b) |
                ((i_add32_a ^ i_add32_b) & {{31{1'b0}}, i_add32_cin});

  genvar s, i;
  generate
    for (s = 0; s < 5; s++) begin : g_stage
      for (i = 0; i < 32; i++) begin : g_bit
        if (i >= (1 << s)) begin : g_combine
          assign p[s+1][i] = p[s][i] & p[s][i-(1 << s)];
          assign g[s+1][i] = g[s][i] | (p[s][i] & g[s][i-(1 << s)]);
        end else begin : g_pass
          assign p[s+1][i] = p[s][i];
          assign g[s+1][i] = g[s][i];
        end
      end
    end
  endgenerate

  assign o_add32_sum[0] = p[0][0] ^ i_add32_cin;
  generate
    for (i = 1; i < 32; i++) begin : g_sum
      assign o_add32_sum[i] = p[0][i] ^ g[5][i-1];
    end
  endgenerate

  assign o_add32_cout = g[5][31];

endmodule
