// Directed regression: trap, mret, trap again.
//
// A trap taken after an mret used to fall through every `case (current_mode)`
// arm, because an mret clears mstatus_mpp to 2'b00 (the encoding of mode 00)
// and only `m_mode (11) and `s_mode (01) had arms. The trap was taken -- the
// FSM ran and fetch redirected -- but mcause, mepc, mtval and mstatus_mpp kept
// the previous trap's values.
//
// Runs against the CSR unit alone; no memory model, no core, no PDK.
//
//   iverilog -g2012 -o tb_csr_trap_after_mret.vvp -s tb_csr_trap_after_mret \
//       c930/tb/tb_csr_trap_after_mret.sv rv64imac/RTL/riscv_core_csr_unit.sv
//   vvp tb_csr_trap_after_mret.vvp
//
// (iverilog 11 warns "constant selects in always_* processes are not currently
// supported" for the CSR read mux at line ~312; that is a tool limitation and
// does not affect the trap FSM this test drives.)

`timescale 1ns/1ps

module tb_csr_trap_after_mret;

  logic clk = 1'b0;
  logic rst_n = 1'b0;
  always #5 clk = ~clk;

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

  riscv_core_csr_unit dut (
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

  integer failures = 0;

  task check(input string what, input logic [63:0] got, input logic [63:0] want);
    if (got !== want) begin
      $display("FAIL  %-34s got 0x%0h, want 0x%0h", what, got, want);
      failures = failures + 1;
    end else begin
      $display("ok    %-34s 0x%0h", what, got);
    end
  endtask

  task check_bit(input string what, input logic got, input logic want);
    if (got !== want) begin
      $display("FAIL  %-34s got %b, want %b", what, got, want);
      failures = failures + 1;
    end else begin
      $display("ok    %-34s %b", what, got);
    end
  endtask

  initial begin
    repeat (4) @(posedge clk);
    rst_n = 1'b1;
    repeat (2) @(posedge clk);

    // mtvec <- 0x100
    csr_addr = 12'h305; op = 2'b01; src = 64'h100;
    csr_wen = 1'b1; instr = 32'h30529073;
    @(posedge clk); #1;
    csr_wen = 1'b0; instr = 32'h0;
    repeat (2) @(posedge clk);
    check("mtvec", irq_handler, 64'h100);

    // First trap: ebreak at pc=0x40, taken from M (cause 3).
    pc = 64'h40; ebreak = 1'b1; instr = 32'h00100073;
    @(posedge clk); #1;
    ebreak = 1'b0; instr = 32'h0;
    repeat (3) @(posedge clk);
    check("trap 1: mcause", dut.mcause[62:0], 64'd3);
    check("trap 1: mepc", dut.mepc, 64'h40);
    check("trap 1: mstatus_mpp", dut.mstatus_mpp, 2'b11);
    check("trap 1: mtval", dut.mtval, 64'h0);

    // mret: the core asserts csr_wen for any SYSTEM opcode, so MPP clears to 00.
    pc = 64'h44; mret_wb = 1'b1; csr_wen = 1'b1; instr = 32'h30200073;
    @(posedge clk); #1;
    mret_wb = 1'b0; csr_wen = 1'b0; instr = 32'h0;
    repeat (3) @(posedge clk);
    check("after mret: mstatus_mpp", dut.mstatus_mpp, 2'b00);
    check("after mret: current_mode", dut.current_mode, 2'b00);

    // Second trap: illegal instruction at pc=0x80, from mode 00. Before the
    // mode-00 arm existed this left mcause=3 and mepc=0x40 untouched.
    pc = 64'h80; illegal_exe = 1'b1; instr = 32'h00000000;
    @(posedge clk); #1;
    illegal_exe = 1'b0; instr = 32'h0;
    repeat (3) @(posedge clk);
    check("trap 2: mcause", dut.mcause[62:0], 64'd2);
    check("trap 2: mepc", dut.mepc, 64'h80);
    check("trap 2: mtval", dut.mtval, 64'h0);
    check("trap 2: mtinst", dut.mtinst, 64'h0);
    check("trap 2: mstatus_mpp", dut.mstatus_mpp, 2'b00);
    check_bit("trap 2: back in idle", dut.current_state == 0, 1'b1);

    if (failures == 0) $display("PASS  tb_csr_trap_after_mret");
    else               $display("FAIL  tb_csr_trap_after_mret (%0d checks)", failures);
    $finish;
  end

endmodule
