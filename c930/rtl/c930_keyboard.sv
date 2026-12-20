// -----------------------------------------------------------------------------
// c930_keyboard.sv
//
// Keyboard event receiver with an AXI4-Lite slave interface. A simulation host
// pushes 32-bit key events into a FIFO; the CPU polls and reads them in order.
//
// Register map (offsets from base address 0x4000_3000):
//   0x00 STATUS  (R)  bit 0: event available, bit 1: FIFO full
//   0x04 DATA    (R)  oldest event, 0 if the FIFO is empty (read pops)
//
// Event format: [7:0] key code, [8] pressed, [9] extended, other bits zero.
// -----------------------------------------------------------------------------
module c930_keyboard #(
  parameter int FIFO_DEPTH = 16
) (
  input  logic        i_clk,
  input  logic        i_rst_n,

  // ---- Host event injection ----
  input  logic        i_key_valid,
  input  logic [31:0] i_key_data,
  output logic        o_key_ready,

  // ---- AXI4-Lite slave ----
  input  logic [31:0] s_axi_awaddr,
  input  logic        s_axi_awvalid,
  output logic        s_axi_awready,
  input  logic [31:0] s_axi_wdata,
  input  logic [3:0]  s_axi_wstrb,
  input  logic        s_axi_wvalid,
  output logic        s_axi_wready,
  output logic [1:0]  s_axi_bresp,
  output logic        s_axi_bvalid,
  input  logic        s_axi_bready,
  input  logic [31:0] s_axi_araddr,
  input  logic        s_axi_arvalid,
  output logic        s_axi_arready,
  output logic [31:0] s_axi_rdata,
  output logic [1:0]  s_axi_rresp,
  output logic        s_axi_rvalid,
  input  logic        s_axi_rready
);

  localparam logic [11:0] ADDR_STATUS = 12'h000;
  localparam logic [11:0] ADDR_DATA   = 12'h004;

  localparam int FIFO_AW = $clog2(FIFO_DEPTH);

  // =========================================================================
  // Event FIFO
  // =========================================================================
  logic [31:0]      fifo_mem [0:FIFO_DEPTH-1];
  logic [FIFO_AW:0] wr_ptr, rd_ptr;
  logic             fifo_full, fifo_empty;
  logic [31:0]      fifo_rdata;
  logic             fifo_re;

  assign fifo_full  = (wr_ptr[FIFO_AW] != rd_ptr[FIFO_AW]) &&
                      (wr_ptr[FIFO_AW-1:0] == rd_ptr[FIFO_AW-1:0]);
  assign fifo_empty = (wr_ptr == rd_ptr);
  assign fifo_rdata = fifo_mem[rd_ptr[FIFO_AW-1:0]];

  assign o_key_ready = !fifo_full;

  always_ff @(posedge i_clk) begin
    if (i_key_valid && !fifo_full)
      fifo_mem[wr_ptr[FIFO_AW-1:0]] <= i_key_data;
  end

  always_ff @(posedge i_clk or negedge i_rst_n) begin
    if (!i_rst_n) begin
      wr_ptr <= '0;
      rd_ptr <= '0;
    end else begin
      if (i_key_valid && !fifo_full)
        wr_ptr <= wr_ptr + 1'b1;
      if (fifo_re && !fifo_empty)
        rd_ptr <= rd_ptr + 1'b1;
    end
  end

  // =========================================================================
  // AXI4-Lite slave
  // =========================================================================
  typedef enum logic [1:0] {
    AXI_IDLE = 2'd0,
    AXI_WR   = 2'd1,
    AXI_RD   = 2'd2
  } axi_state_t;

  axi_state_t axi_state;
  logic [11:0] axi_addr_r;

  assign s_axi_awready = (axi_state == AXI_IDLE);
  assign s_axi_arready = (axi_state == AXI_IDLE) && !s_axi_awvalid;
  assign s_axi_wready  = (axi_state == AXI_WR);

  always_ff @(posedge i_clk or negedge i_rst_n) begin
    if (!i_rst_n) begin
      axi_state    <= AXI_IDLE;
      axi_addr_r   <= '0;
      s_axi_bresp  <= 2'b00;
      s_axi_bvalid <= 1'b0;
      s_axi_rresp  <= 2'b00;
      s_axi_rvalid <= 1'b0;
      s_axi_rdata  <= '0;
      fifo_re      <= 1'b0;
    end else begin
      s_axi_bvalid <= 1'b0;
      s_axi_rvalid <= 1'b0;
      fifo_re      <= 1'b0;

      case (axi_state)
        AXI_IDLE: begin
          if (s_axi_awvalid) begin
            axi_addr_r <= s_axi_awaddr[11:0];
            axi_state  <= AXI_WR;
          end else if (s_axi_arvalid) begin
            axi_addr_r <= s_axi_araddr[11:0];
            axi_state  <= AXI_RD;
          end
        end

        AXI_WR: begin
          if (s_axi_wvalid) begin
            s_axi_bvalid <= 1'b1;
            s_axi_bresp  <= 2'b00;
            axi_state    <= AXI_IDLE;
          end
        end

        AXI_RD: begin
          s_axi_rvalid <= 1'b1;
          s_axi_rresp  <= 2'b00;
          axi_state    <= AXI_IDLE;

          case (axi_addr_r)
            ADDR_STATUS: s_axi_rdata <= {30'd0, fifo_full, !fifo_empty};
            ADDR_DATA: begin
              s_axi_rdata <= fifo_empty ? 32'd0 : fifo_rdata;
              fifo_re     <= !fifo_empty;
            end
            default: s_axi_rdata <= '0;
          endcase
        end

        default: axi_state <= AXI_IDLE;
      endcase
    end
  end

endmodule
