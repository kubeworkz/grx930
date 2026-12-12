module tb_booth_prefix;
  logic clk = 0;
  logic rstn = 0;
  logic en = 0;
    logic [63:0] a, b;
  logic signed_mode = 0;

  wire done;
  wire [127:0] p;

  riscv_core_booth dut (
    .i_booth_multiplicand(a),
    .i_booth_multilpier(b),
    .i_booth_signed(signed_mode),
    .i_booth_en(en),
    .i_booth_clk(clk),
    .i_booth_rstn(rstn),
    .o_booth_done(done),
    .o_booth_product(p)
  );

  always #5 clk = ~clk;

  int errors = 0;
  int checks = 0;

  task automatic run(input logic [63:0] x, input logic [63:0] y);
    logic [127:0] want;
    while (done) @(negedge clk);
    @(negedge clk);
    a = x;
    b = y;
    en = 1'b1;
    @(negedge clk);
    en = 1'b0;
    while (!done) @(negedge clk);
    want = x * y;  // 128-bit unsigned product, same as the unit's datapath
    checks++;
    if (p !== want) begin
      errors++;
      if (errors < 10) $display("FAIL a=%h b=%h got=%h want=%h", x, y, p, want);
    end
    @(negedge clk);
  endtask

  task automatic run_signed(input logic [63:0] x, input logic [63:0] y,
                            input logic [127:0] want);
    while (done) @(negedge clk);
    @(negedge clk);
    a = x;
    b = y;
    en = 1'b1;
    @(negedge clk);
    en = 1'b0;
    while (!done) @(negedge clk);
    checks++;
    if (p !== want) begin
      errors++;
      if (errors < 10) $display("FAIL a=%h b=%h got=%h want=%h", x, y, p, want);
    end
    @(negedge clk);
  endtask

  initial begin
    int c0, e0;
    repeat (2) @(negedge clk);
    rstn = 1'b1;
    signed_mode = 1'b0;
    run(64'd0, 64'd0);
    run(64'd1, 64'hffff_ffff_ffff_ffff);
    run(64'hffff_ffff_ffff_ffff, 64'hffff_ffff_ffff_ffff);
    run(64'h8000_0000_0000_0000, 64'h8000_0000_0000_0000);
    run(64'hffff_ffff_ffff_ffff, 64'd1);
    run(64'h1234_5678_9abc_def0, 64'h0fed_cba9_8765_4321);
    for (int i = 0; i < 200; i++)
      run($urandom(), $urandom());
    $display("BOOTH_PREFIX checks=%0d errors=%0d", checks, errors);
    c0 = checks;
    e0 = errors;
    signed_mode = 1'b1;
    run_signed(64'hffff_ffff_ffff_ffff, 64'hffff_ffff_ffff_ffff,
               128'hffff_ffff_ffff_ffff_0000_0000_0000_0001);
    run_signed(64'h8000_0000_0000_0000, 64'hffff_ffff_ffff_ffff,
               128'h8000_0000_0000_0000_8000_0000_0000_0000);
    run_signed(64'hffff_ffff_ffff_ffff, 64'h7fff_ffff_ffff_ffff,
               128'hffff_ffff_ffff_ffff_8000_0000_0000_0001);
    $display("BOOTH_SIGNED_PREFIX checks=%0d errors=%0d", checks - c0, errors - e0);
    $finish;
  end
endmodule
