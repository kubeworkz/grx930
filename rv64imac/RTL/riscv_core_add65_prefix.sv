// 65-bit Kogge-Stone prefix add/subtract for the non-restoring divider.
// The divider's accumulator is 65 bits, so the extra carry/sign bit is part of
// the prefix tree.  i_sub selects a - b: b is inverted and the carry-in is 1.
module riscv_core_add65_prefix (
  input  logic [64:0] i_add65_a,
  input  logic [64:0] i_add65_b,
  input  logic        i_add65_sub,
  output logic [64:0] o_add65_sum,
  output logic        o_add65_cout
);

  logic [64:0] b_eff;
  logic [64:0] p [0:6];
  logic [64:0] g [0:6];

  assign b_eff = i_add65_b ^ {65{i_add65_sub}};

  assign p[0] = i_add65_a ^ b_eff;
  assign g[0][0] = (i_add65_a[0] & b_eff[0]) |
                   ((i_add65_a[0] ^ b_eff[0]) & i_add65_sub);

  genvar s, i;
  generate
    for (i = 1; i < 65; i++) begin : g_first
      assign g[0][i] = i_add65_a[i] & b_eff[i];
    end

    for (s = 0; s < 6; s++) begin : g_stage
      for (i = 0; i < 65; i++) begin : g_bit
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

  assign o_add65_sum[0] = p[0][0] ^ i_add65_sub;

  generate
    for (i = 1; i < 65; i++) begin : g_sum
      assign o_add65_sum[i] = p[0][i] ^ g[6][i-1];
    end
  endgenerate

  assign o_add65_cout = g[6][64];

endmodule
