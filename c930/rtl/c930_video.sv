// -----------------------------------------------------------------------------
// c930_video.sv
//
// Virtual display controller with an AXI4-Lite slave interface. It stores the
// display geometry and DRAM pointers; a simulation host reads the status
// outputs and renders pixels from DRAM.
//
// Register map (offsets from base address 0x4000_2000):
//   0x00 CTRL          (R/W) bit 0: enable
//   0x04 STATUS        (R)   bit 0: enable
//   0x08 FB_BASE       (R/W) framebuffer base address in DRAM
//   0x0C PALETTE_BASE  (R/W) palette base address in DRAM
//   0x10 WIDTH         (R/W) display width in pixels (default 320)
//   0x14 HEIGHT        (R/W) display height in pixels (default 200)
//   0x18 STRIDE        (R/W) framebuffer row stride in bytes (default 320)
//   0x1C FRAME         (R/W) write: increment frame count; read: frame count
//
// Framebuffer bytes are 8-bit palette indices. Each palette entry is a 32-bit
// little-endian 0x00RRGGBB word in DRAM.
// -----------------------------------------------------------------------------
module c930_video (
  input  logic        i_clk,
  input  logic        i_rst_n,

  // ---- Status for the simulation host ----
  output logic        o_video_enable,
  output logic [31:0] o_video_fb_base,
  output logic [31:0] o_video_palette_base,
  output logic [15:0] o_video_width,
  output logic [15:0] o_video_height,
  output logic [15:0] o_video_stride,
  output logic [31:0] o_video_frame_count,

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

  localparam logic [11:0] ADDR_CTRL         = 12'h000;
  localparam logic [11:0] ADDR_STATUS       = 12'h004;
  localparam logic [11:0] ADDR_FB_BASE      = 12'h008;
  localparam logic [11:0] ADDR_PALETTE_BASE = 12'h00C;
  localparam logic [11:0] ADDR_WIDTH        = 12'h010;
  localparam logic [11:0] ADDR_HEIGHT       = 12'h014;
  localparam logic [11:0] ADDR_STRIDE       = 12'h018;
  localparam logic [11:0] ADDR_FRAME        = 12'h01C;

  logic        enable;
  logic [31:0] fb_base;
  logic [31:0] palette_base;
  logic [15:0] width;
  logic [15:0] height;
  logic [15:0] stride;
  logic [31:0] frame_count;

  assign o_video_enable       = enable;
  assign o_video_fb_base      = fb_base;
  assign o_video_palette_base = palette_base;
  assign o_video_width        = width;
  assign o_video_height       = height;
  assign o_video_stride       = stride;
  assign o_video_frame_count  = frame_count;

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
      enable       <= 1'b0;
      fb_base      <= 32'd0;
      palette_base <= 32'd0;
      width        <= 16'd320;
      height       <= 16'd200;
      stride       <= 16'd320;
      frame_count  <= 32'd0;
    end else begin
      s_axi_bvalid <= 1'b0;
      s_axi_rvalid <= 1'b0;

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

            case (axi_addr_r)
              ADDR_CTRL: begin
                if (s_axi_wstrb[0])
                  enable <= s_axi_wdata[0];
              end
              ADDR_FB_BASE: begin
                if (s_axi_wstrb[0]) fb_base[7:0]   <= s_axi_wdata[7:0];
                if (s_axi_wstrb[1]) fb_base[15:8]  <= s_axi_wdata[15:8];
                if (s_axi_wstrb[2]) fb_base[23:16] <= s_axi_wdata[23:16];
                if (s_axi_wstrb[3]) fb_base[31:24] <= s_axi_wdata[31:24];
              end
              ADDR_PALETTE_BASE: begin
                if (s_axi_wstrb[0]) palette_base[7:0]   <= s_axi_wdata[7:0];
                if (s_axi_wstrb[1]) palette_base[15:8]  <= s_axi_wdata[15:8];
                if (s_axi_wstrb[2]) palette_base[23:16] <= s_axi_wdata[23:16];
                if (s_axi_wstrb[3]) palette_base[31:24] <= s_axi_wdata[31:24];
              end
              ADDR_WIDTH: begin
                if (s_axi_wstrb[0]) width[7:0]  <= s_axi_wdata[7:0];
                if (s_axi_wstrb[1]) width[15:8] <= s_axi_wdata[15:8];
              end
              ADDR_HEIGHT: begin
                if (s_axi_wstrb[0]) height[7:0]  <= s_axi_wdata[7:0];
                if (s_axi_wstrb[1]) height[15:8] <= s_axi_wdata[15:8];
              end
              ADDR_STRIDE: begin
                if (s_axi_wstrb[0]) stride[7:0]  <= s_axi_wdata[7:0];
                if (s_axi_wstrb[1]) stride[15:8] <= s_axi_wdata[15:8];
              end
              ADDR_FRAME: begin
                if (s_axi_wstrb[0])
                  frame_count <= frame_count + 32'd1;
              end
              default: ;
            endcase
          end
        end

        AXI_RD: begin
          s_axi_rvalid <= 1'b1;
          s_axi_rresp  <= 2'b00;
          axi_state    <= AXI_IDLE;

          case (axi_addr_r)
            ADDR_CTRL:         s_axi_rdata <= {31'd0, enable};
            ADDR_STATUS:       s_axi_rdata <= {31'd0, enable};
            ADDR_FB_BASE:      s_axi_rdata <= fb_base;
            ADDR_PALETTE_BASE: s_axi_rdata <= palette_base;
            ADDR_WIDTH:        s_axi_rdata <= {16'd0, width};
            ADDR_HEIGHT:       s_axi_rdata <= {16'd0, height};
            ADDR_STRIDE:       s_axi_rdata <= {16'd0, stride};
            ADDR_FRAME:        s_axi_rdata <= frame_count;
            default:           s_axi_rdata <= '0;
          endcase
        end

        default: axi_state <= AXI_IDLE;
      endcase
    end
  end

endmodule
