module tb_mul_div_hold;
  logic clk = 0;
  logic rstn = 0;
  logic en = 0;
  logic stall = 1;
  logic isword = 0;
  logic [63:0] a, b;
  logic [2:0] ctl = 3'b000;
  wire busy, done, of, dbz;
  wire [63:0] result;

  riscv_core_mul_div dut (
    .i_mul_div_srcA(a),
    .i_mul_div_srcB(b),
    .i_mul_div_control(ctl),
    .i_mul_div_en(en),
    .i_mul_div_isword(isword),
    .i_mul_div_clk(clk),
    .i_mul_div_rstn(rstn),
    .i_mul_div_stall_ex(stall),
    .o_mul_div_busy(busy),
    .o_mul_div_done(done),
    .o_mul_div_overflow(of),
    .o_mul_div_div_by_zero(dbz),
    .o_mul_div_result(result)
  );

  always #5 clk = ~clk;

  int errors = 0;
  int checks = 0;

  task automatic check(input string name, input logic cond);
    checks++;
    if (!cond) begin
      errors++;
      $display("FAIL %s at t=%0t", name, $time);
    end
  endtask

  initial begin
    repeat (3) @(negedge clk);
    rstn = 1'b1;

    // mulw 7 * 9 = 63, with EX stalled and en held high.
    stall = 1'b1;
    a = 64'd7;
    b = 64'd9;
    ctl = 3'b000;
    isword = 1'b1;
    en = 1'b1;

    for (int k = 0; k < 90 && !done; k++) @(negedge clk);
    check("done asserted into stall", done);
    check("busy low while held", !busy);
    check("mulw result 63", result == 64'd63);

    // Keep the instruction in EX for five cycles and check the result holds.
    for (int k = 0; k < 5; k++) begin
      @(negedge clk);
      check("done stays high", done);
      check("busy stays low", !busy);
      check("result stays 63", result == 64'd63);
    end

    // The pipeline advances: drop en and release the stall.
    en = 1'b0;
    stall = 1'b0;
    @(negedge clk);
    check("done drops after release", !done);

    // The unit must accept a new operation after the held result leaves.
    a = 64'd3;
    b = 64'd4;
    ctl = 3'b000;
    isword = 1'b0;
    en = 1'b1;
    @(negedge clk);
    en = 1'b0;

    for (int k = 0; k < 90 && !done; k++) @(negedge clk);
    check("second done", done);
    check("second result 12", result == 64'd12);

    $display("MUL_DIV_HOLD checks=%0d errors=%0d", checks, errors);
    $finish;
  end
endmodule
