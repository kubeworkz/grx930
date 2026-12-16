// 32-bit adder for the two-cycle target adder: eight 4-bit radix-4 blocks.
// Each block has a block P/G and a 4-bit local carry chain; the block
// carries ripple within each four-block group and use group carries between
// the two groups.  This is not a full 8-block prefix tree; it replaces the
// five Kogge-Stone stages of riscv_core_add32_prefix.
module riscv_core_add32_radix4 (
  input  logic [31:0] i_add32_a,
  input  logic [31:0] i_add32_b,
  input  logic        i_add32_cin,
  output logic [31:0] o_add32_sum,
  output logic        o_add32_cout
);

  logic [31:0] p, g;
  logic [7:0]  bp, bg;   // block propagate/generate, 4-bit blocks
  logic [7:0]  bc;       // carry into each block
  logic [31:0] bcbit;    // carry into each bit
  logic        p03, g03; // prefix of blocks 0..3

  assign p = i_add32_a ^ i_add32_b;
  assign g = i_add32_a & i_add32_b;

  genvar b;
  generate
    for (b = 0; b < 8; b++) begin : g_block
      assign bp[b] = p[4*b] & p[4*b+1] & p[4*b+2] & p[4*b+3];
      assign bg[b] = g[4*b+3] |
                     (p[4*b+3] & g[4*b+2]) |
                     (p[4*b+3] & p[4*b+2] & g[4*b+1]) |
                     (p[4*b+3] & p[4*b+2] & p[4*b+1] & g[4*b]);
    end
  endgenerate

  // Block carries: a 4-bit block carry network; blocks 0..3 ripple into
  // the group carry that feeds blocks 4..7.
  assign bc[0] = i_add32_cin;
  assign bc[1] = bg[0] | (bp[0] & i_add32_cin);
  assign bc[2] = bg[1] | (bp[1] & bg[0]) |
                 (bp[1] & bp[0] & i_add32_cin);
  assign bc[3] = bg[2] | (bp[2] & bg[1]) |
                 (bp[2] & bp[1] & bg[0]) |
                 (bp[2] & bp[1] & bp[0] & i_add32_cin);

  assign p03 = bp[0] & bp[1] & bp[2] & bp[3];
  assign g03 = bg[3] | (bp[3] & bg[2]) |
               (bp[3] & bp[2] & bg[1]) |
               (bp[3] & bp[2] & bp[1] & bg[0]);

  assign bc[4] = g03 | (p03 & i_add32_cin);
  assign bc[5] = bg[4] | (bp[4] & bc[4]);
  assign bc[6] = bg[5] | (bp[5] & bg[4]) |
                 (bp[5] & bp[4] & bc[4]);
  assign bc[7] = bg[6] | (bp[6] & bg[5]) |
                 (bp[6] & bp[5] & bg[4]) |
                 (bp[6] & bp[5] & bp[4] & bc[4]);

  // Bit carries: block carry plus the local 4-bit carry chain.
  generate
    for (b = 0; b < 8; b++) begin : g_carry
      assign bcbit[4*b]   = bc[b];
      assign bcbit[4*b+1] = g[4*b] | (p[4*b] & bc[b]);
      assign bcbit[4*b+2] = g[4*b+1] | (p[4*b+1] & g[4*b]) |
                            (p[4*b+1] & p[4*b] & bc[b]);
      assign bcbit[4*b+3] = g[4*b+2] | (p[4*b+2] & g[4*b+1]) |
                            (p[4*b+2] & p[4*b+1] & g[4*b]) |
                            (p[4*b+2] & p[4*b+1] & p[4*b] & bc[b]);
    end
  endgenerate

  assign o_add32_sum  = p ^ bcbit;
  assign o_add32_cout = g[31] | (p[31] & bcbit[31]);

endmodule
