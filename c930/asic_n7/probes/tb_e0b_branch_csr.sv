// Focused E0b branch/CSR check after the dead alignment-check removal.
//
// The branch unit no longer has target or mismatch ports, and the top ties
// i_csr_unit_instr_addr_misaligned to 1'b0.  This test:
//   1. checks every branch funct3, enable off, edge operands and 500 random
//      operand pairs against a reference;
//   2. checks the CSR trap causes for ebreak, ecall, illegal instruction and
//      instruction-address-misaligned;
//   3. builds the old condition (taken && target[0]) in the testbench, drives
//      the CSR misaligned input with 0 as the top does, and checks that no
//      trap is taken;
//   4. drives the CSR misaligned input with 1 to show the CSR trap logic
//      itself still produces cause 0.
//
// Run from c930/asic_n7:
//   iverilog -g2012 -o build/tb_e0b_branch_csr.vvp \
//       probes/tb_e0b_branch_csr.sv \
//       ../../rv64imac/RTL/riscv_core_branch_unit.sv \
//       ../../rv64imac/RTL/riscv_core_csr_unit.sv
//   vvp build/tb_e0b_branch_csr.vvp

`timescale 1ns/1ps

module tb_e0b_branch_csr;

  logic clk = 1'b0;
  logic rst_n = 1'b0;
  always #5 clk = ~clk;

  // Branch unit: only the five ports that remain.
  logic [63:0] br_a = 64'd0;
  logic [63:0] br_b = 64'd0;
  logic [2:0]  br_f3 = 3'b000;
  logic        br_en = 1'b0;
  wire         br_taken;

  riscv_core_branch_unit #(.XLEN(64)) u_branch (
    .i_branch_unit_srcA(br_a),
    .i_branch_unit_srcB(br_b),
    .i_branch_unit_funct3(br_f3),
    .i_branch_unit_enable(br_en),
    .o_branch_unit_istaken(br_taken)
  );

  // CSR unit, same connections as tb_csr_trap_after_mret.
  logic [63:0] pc = 64'h0;
  logic        mem_wen = 1'b0;
  logic [63:0] fault_addr = 64'h0;
  logic [31:0] instr = 32'h0;
  logic        mexternal = 1'b0;
  logic        sexternal = 1'b0;
  logic        ack;
  logic        csr_wen = 1'b0;
  logic [1:0]  op = 2'b00;
  logic [63:0] src = 64'h0;
  logic [11:0] csr_addr = 12'h0;
  logic [28:0] csr_sel = 29'h0;
  logic [63:0] rdata;
  logic [63:0] irq_handler;
  logic [63:0] rtrn_addr;
  logic        addr_ctrl;
  logic        mux1;
  logic        mret_wb = 1'b0;
  logic        return_exe = 1'b0;
  logic        return_mem = 1'b0;
  logic        redirect_exe = 1'b0;
  logic        ecall = 1'b0;
  logic        ebreak = 1'b0;
  logic        sret = 1'b0;
  logic        illegal_id = 1'b0;
  logic        illegal_exe = 1'b0;
  logic        misaligned = 1'b0;
  logic        lw_fault = 1'b0;
  logic        sw_fault = 1'b0;
  logic        if_flush, id_flush, exe_flush, mem_flush;

  riscv_core_csr_unit u_csr (
    .i_csr_unit_clk(clk), .i_csr_unit_rst_n(rst_n),
    .i_csr_unit_pc(pc), .i_csr_unit_mem_wen(mem_wen),
    .i_csr_unit_fault_addr(fault_addr), .i_csr_unit_instr(instr),
    .i_csr_unit_mexternal(mexternal), .i_csr_unit_sexternal(sexternal),
    .o_csr_unit_ack(ack),
    .i_csr_unit_csr_wen(csr_wen), .i_csr_unit_op(op), .i_csr_unit_src(src),
    .i_csr_unit_csr_addr(csr_addr), .i_csr_unit_csr_sel(csr_sel),
    .o_csr_unit_csr_rdata(rdata), .o_csr_unit_irq_handler(irq_handler),
    .o_csr_unit_rtrn_addr(rtrn_addr), .o_csr_unit_addr_ctrl(addr_ctrl),
    .o_csr_unit_mux1(mux1),
    .i_csr_unit_mret_wb(mret_wb), .i_csr_unit_return_exe(return_exe),
    .i_csr_unit_return_mem(return_mem), .i_csr_unit_redirect_exe(redirect_exe),
    .i_csr_unit_ecall(ecall), .i_csr_unit_ebreak(ebreak), .i_csr_unit_sret(sret),
    .i_csr_unit_illegal_instr_id(illegal_id),
    .i_csr_unit_illegal_instr_exe(illegal_exe),
    .i_csr_unit_instr_addr_misaligned(misaligned),
    .i_csr_unit_lw_access_fault(lw_fault),
    .i_csr_unit_sw_access_fault(sw_fault),
    .o_csr_unit_if_flush(if_flush), .o_csr_unit_id_flush(id_flush),
    .o_csr_unit_exe_flush(exe_flush), .o_csr_unit_mem_flush(mem_flush)
  );

  int checks = 0;
  int failures = 0;

  function automatic logic branch_ref(input logic [63:0] x,
                                      input logic [63:0] y,
                                      input logic [2:0] f,
                                      input logic e);
    if (!e) return 1'b0;
    case (f)
      3'b000: return (x == y);
      3'b001: return (x != y);
      3'b100: return ($signed(x) < $signed(y));
      3'b101: return ($signed(x) >= $signed(y));
      3'b110: return (x < y);
      3'b111: return (x >= y);
      default: return 1'b0;
    endcase
  endfunction

  task automatic check_bit(input string what, input logic got, input logic want);
    checks++;
    if (got !== want) begin
      failures++;
      $display("FAIL %s got=%b want=%b", what, got, want);
    end
  endtask

  task automatic check64(input string what, input logic [63:0] got,
                         input logic [63:0] want);
    checks++;
    if (got !== want) begin
      failures++;
      $display("FAIL %s got=%h want=%h", what, got, want);
    end
  endtask

  task automatic check_branch(input logic [63:0] x, input logic [63:0] y,
                              input logic [2:0] f, input logic e,
                              input string what);
    logic expected;
    br_a = x;
    br_b = y;
    br_f3 = f;
    br_en = e;
    #1;
    checks++;
    expected = branch_ref(x, y, f, e);
    if (br_taken !== expected) begin
      failures++;
      $display("FAIL branch %s a=%h b=%h f3=%b en=%b got=%b want=%b",
               what, x, y, f, e, br_taken, expected);
    end
  endtask

  task automatic do_trap(input logic [63:0] pc_v, input logic [31:0] instr_v,
                         input logic eb, input logic ec, input logic il,
                         input logic ma, input logic [63:0] cause,
                         input string what);
    pc = pc_v;
    instr = instr_v;
    ebreak = eb;
    ecall = ec;
    illegal_exe = il;
    misaligned = ma;
    @(posedge clk); #1;
    ebreak = 1'b0;
    ecall = 1'b0;
    illegal_exe = 1'b0;
    misaligned = 1'b0;
    instr = 32'h0;
    repeat (4) @(posedge clk);

    checks++;
    if (u_csr.mcause[62:0] !== cause) begin
      failures++;
      $display("FAIL %s mcause got=%h want=%h", what, u_csr.mcause[62:0], cause);
    end
    checks++;
    if (u_csr.mepc !== pc_v) begin
      failures++;
      $display("FAIL %s mepc got=%h want=%h", what, u_csr.mepc, pc_v);
    end
    checks++;
    if (u_csr.mtval !== 64'h0) begin
      failures++;
      $display("FAIL %s mtval got=%h want=0", what, u_csr.mtval);
    end
    checks++;
    if (u_csr.current_state != 0) begin
      failures++;
      $display("FAIL %s did not return to idle", what);
    end
  endtask

  logic target_lsb;

  initial begin
    repeat (4) @(posedge clk);
    rst_n = 1'b1;
    repeat (2) @(posedge clk);

    // mtvec <- 0x100
    csr_addr = 12'h305;
    op = 2'b01;
    src = 64'h100;
    csr_wen = 1'b1;
    instr = 32'h30529073;
    @(posedge clk); #1;
    csr_wen = 1'b0;
    instr = 32'h0;
    repeat (2) @(posedge clk);
    check64("mtvec", irq_handler, 64'h100);

    // Branch decisions: all funct3, enable off, edges, random.
    check_branch(64'd0, 64'd0, 3'b000, 1'b1, "beq equal");
    check_branch(64'd0, 64'd1, 3'b000, 1'b1, "beq not equal");
    check_branch(64'd0, 64'd1, 3'b001, 1'b1, "bne");
    check_branch(64'hffff_ffff_ffff_ffff, 64'd0, 3'b100, 1'b1, "blt -1<0");
    check_branch(64'd0, 64'hffff_ffff_ffff_ffff, 3'b100, 1'b1, "blt 0<-1 false");
    check_branch(64'h8000_0000_0000_0000, 64'h7fff_ffff_ffff_ffff, 3'b100, 1'b1, "blt min<max");
    check_branch(64'h7fff_ffff_ffff_ffff, 64'h8000_0000_0000_0000, 3'b101, 1'b1, "bge max>=min");
    check_branch(64'd0, 64'hffff_ffff_ffff_ffff, 3'b110, 1'b1, "bltu 0<max");
    check_branch(64'hffff_ffff_ffff_ffff, 64'd0, 3'b111, 1'b1, "bgeu max>=0");
    check_branch(64'd5, 64'd5, 3'b101, 1'b1, "bge equal");
    check_branch(64'd5, 64'd5, 3'b111, 1'b1, "bgeu equal");
    check_branch(64'd5, 64'd5, 3'b010, 1'b1, "invalid f3");
    for (int f = 0; f < 8; f++)
      check_branch(64'd5, 64'd5, f[2:0], 1'b0, "disabled");

    for (int i = 0; i < 500; i++) begin
      logic [63:0] x;
      logic [63:0] y;
      x = {$urandom(), $urandom()};
      y = {$urandom(), $urandom()};
      for (int f = 0; f < 8; f++)
        check_branch(x, y, f[2:0], 1'b1, "random");
      check_branch(x, y, 3'b000, 1'b0, "random disabled");
    end

    // CSR traps: ebreak, ecall, illegal.
    do_trap(64'h40, 32'h0010_0073, 1'b1, 1'b0, 1'b0, 1'b0, 64'd3, "ebreak");
    do_trap(64'h50, 32'h0000_0073, 1'b0, 1'b1, 1'b0, 1'b0, 64'd11, "ecall");
    do_trap(64'h60, 32'h0000_0000, 1'b0, 1'b0, 1'b1, 1'b0, 64'd2, "illegal");

    // The old check would have fired for this taken branch with target[0]=1.
    // The top ties the CSR input to 0, so no trap may be taken.  The previous
    // trap was illegal (cause 2, mepc 0x60), so an unchanged pair is a real
    // no-trap check.
    br_a = 64'd5;
    br_b = 64'd5;
    br_f3 = 3'b000;
    br_en = 1'b1;
    target_lsb = 1'b1;
    #1;
    check_bit("old mismatch condition", br_taken && target_lsb, 1'b1);
    misaligned = 1'b0;
    #1;
    check_bit("no pending exception", u_csr.pending_exception, 1'b0);
    check_bit("no IF flush", u_csr.o_csr_unit_if_flush, 1'b0);
    check64("mepc unchanged", u_csr.mepc, 64'h60);
    check64("mcause unchanged", u_csr.mcause[62:0], 64'd2);

    // If the old check were still connected, the same branch would trap.
    // Drive the CSR input from the old condition and check cause 0.
    misaligned = br_taken && target_lsb;
    pc = 64'h80;
    instr = 32'h0000_0013;
    @(posedge clk); #1;
    misaligned = 1'b0;
    instr = 32'h0;
    repeat (4) @(posedge clk);
    check64("old connection mcause", u_csr.mcause[62:0], 64'd0);
    check64("old connection mepc", u_csr.mepc, 64'h80);
    check_bit("old connection idle", u_csr.current_state == 0, 1'b1);

    // The CSR misaligned input itself still produces cause 0.
    do_trap(64'h70, 32'h0000_0013, 1'b0, 1'b0, 1'b0, 1'b1, 64'd0, "misaligned");

    if (failures == 0) begin
      $display("BRANCH_CSR_PASS checks=%0d", checks);
    end else begin
      $display("BRANCH_CSR_FAIL checks=%0d failures=%0d", checks, failures);
      $fatal(1);
    end
    $finish;
  end

endmodule
