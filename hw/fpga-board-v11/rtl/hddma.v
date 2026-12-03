// hddma.v - the Morrow HD-DMA (HDC-DMA) Winchester controller, backed by
// the microSD.
//
// Port map (mon375/mon447 and sys/mw.c):
//   0x54  write reset
//   0x55  write attention (run the channel command at the current link)
//
// The card is a bus master in the real machine: the command block is in
// memory, it carries the 24-bit DMA address, and the controller moves a
// whole sector between the drive and memory without the Z80 touching the
// bytes.  This implementation keeps that interface and uses the local
// 1 MB SRAM as the memory side of the transfer; the CPU is held only
// while the command block or a sector is actually on the memory bus.
//
// The card is a raw image with the HD-DMA's m40 geometry: 8 heads,
// 17 sectors/track.  LBA = (track * 136) + (head * 17) + sector.  The
// SD engine and its 1 KB dual-port buffer are shared with the old HDCA
// design: port A is the local DMA side, port B is the SD block engine.

`default_nettype none

module hddma (
    input  wire        clk,
    input  wire        reset_n,

    input  wire        cs,
    input  wire        addr,          // 0 = reset, 1 = attention
    input  wire        wr_n,
    input  wire [7:0]  din,

    // local memory port (through v11_mem's DMA port)
    input  wire        mem_busy,      // RTC bridge or an external DMA master owns the bus
    input  wire [7:0]  mem_dout,
    output reg         mem_sel,
    output reg  [19:0] mem_addr,
    output reg         mem_rd,
    output reg         mem_wr,
    output reg  [7:0]  mem_din,

    // SD block engine
    output reg         sd_start,
    output reg  [5:0]  sd_cmd,
    output reg  [31:0] sd_lba,
    output wire [9:0]  sd_rot,
    input  wire        sd_done,
    input  wire        sd_err,

    // 1 KB dual-port buffer, port A (local side)
    output reg  [9:0]  buf_addr,
    output reg  [7:0]  buf_din,
    output reg         buf_we,
    input  wire [7:0]  buf_dout,

    output reg         int_req
);

    localparam OP_READ  = 8'd0,
               OP_WRITE = 8'd1,
               OP_RHEAD = 8'd2,
               OP_FMT   = 8'd3,
               OP_SPEC  = 8'd4,
               OP_SENSE = 8'd5,
               OP_NOP   = 8'd6;

    localparam GOOD   = 8'hFF,
               BADCMD = 8'hA0,
               NODATA = 8'h05,
               NOHDR  = 8'h04;

    localparam SS_DONE = 8'hE0,
               SS_WFLT = 8'h02,
               SS_RDY  = 8'h04,
               SS_TRK0 = 8'h01;

    localparam [4:0] S_IDLE   = 5'd0,
                     S_RST_A  = 5'd1,
                     S_RST_B  = 5'd2,
                     S_FET_A  = 5'd3,
                     S_FET_B  = 5'd4,
                     S_EXEC   = 5'd5,
                     S_SD_R   = 5'd6,
                     S_CR_A   = 5'd7,
                     S_CR_B   = 5'd8,
                     S_CR_C   = 5'd9,
                     S_CR_D   = 5'd10,
                     S_CW_A   = 5'd11,
                     S_CW_B   = 5'd12,
                     S_CW_C   = 5'd13,
                     S_SD_W   = 5'd14,
                     S_HDR_A  = 5'd15,
                     S_HDR_B  = 5'd16,
                     S_STAT_A = 5'd17,
                     S_STAT_B = 5'd18;

    reg [4:0]  state;
    reg [7:0]  cmd [0:15];
    reg [7:0]  hdr [0:7];
    reg [7:0]  status;
    reg [7:0]  curtrk [0:3];
    reg [4:0]  nexthdr [0:3];
    reg [23:0] channel;
    reg        channel_reset;
    reg        enable_intr;
    reg        drv_ok;
    reg        wr_d;
    reg [4:0]  idx;
    reg [9:0]  bidx;
    reg [23:0] dma_work;
    reg [31:0] lba_work;

    wire do_wr = cs && !wr_n && !wr_d;

    wire [1:0]  drv     = cmd[0][1:0];
    wire [15:0] steps   = {cmd[2], cmd[1]};
    wire [15:0] trk_now = {8'b0, curtrk[drv]};
    wire [15:0] trk_new = cmd[0][4]
                        ? (trk_now > steps ? trk_now - steps : 16'd0)
                        : trk_now + steps;
    wire [31:0] lba_new = ({16'b0, trk_new[7:0]} << 7) +
                          ({16'b0, trk_new[7:0]} << 3) +
                          ({24'b0, cmd[9]} << 4) +
                          {24'b0, cmd[9]} + {24'b0, cmd[10]};
    wire [7:0]  head_sel = (((cmd[3] & 8'h1C) >> 2) ^ 8'h07) |
                           ((cmd[3] & 8'h40) ? 8'h00 : 8'h08);
    wire [23:0] dma_addr = {cmd[6], cmd[5], cmd[4]};
    wire [23:0] link_addr = {cmd[15], cmd[14], cmd[13]};
    wire [7:0]  hdr_sector = {3'b0, nexthdr[drv]};

    assign sd_rot = 10'd0;

    integer i;

    always @(posedge clk or negedge reset_n) begin
        if (!reset_n) begin
            state <= S_IDLE;
            channel <= 24'h000000;
            channel_reset <= 1'b1;
            enable_intr <= 1'b0;
            drv_ok <= 1'b0;
            wr_d <= 1'b0;
            idx <= 5'd0;
            bidx <= 10'd0;
            mem_sel <= 1'b0;
            mem_addr <= 20'd0;
            mem_rd <= 1'b0;
            mem_wr <= 1'b0;
            mem_din <= 8'h00;
            sd_start <= 1'b0;
            sd_cmd <= 6'd0;
            sd_lba <= 32'd0;
            buf_addr <= 10'd0;
            buf_din <= 8'h00;
            buf_we <= 1'b0;
            int_req <= 1'b0;
            status <= GOOD;
            dma_work <= 24'd0;
            lba_work <= 32'd0;
            for (i = 0; i < 4; i = i + 1) begin
                curtrk[i] <= 8'd0;
                nexthdr[i] <= 5'd0;
            end
        end else begin
            mem_sel <= 1'b0;
            mem_rd <= 1'b0;
            mem_wr <= 1'b0;
            sd_start <= 1'b0;
            buf_we <= 1'b0;
            wr_d <= cs && !wr_n;

            if (do_wr) begin
                if (!addr) begin
                    channel_reset <= 1'b1;
                end else begin
                    int_req <= 1'b0;
                    idx <= 5'd0;
                    bidx <= 10'd0;
                    if (channel_reset) begin
                        channel_reset <= 1'b0;
                        state <= S_RST_A;
                    end else
                        state <= S_FET_A;
                end
            end

            case (state)
            S_IDLE: ;

            // The reset pointer: 0x50..0x52 hold the first command
            // block's 24-bit address, low byte first.
            S_RST_A: begin
                mem_sel <= 1'b1;
                if (!mem_busy) begin
                    mem_rd <= 1'b1;
                    mem_addr <= 20'h00050 + {15'b0, idx};
                    state <= S_RST_B;
                end
            end
            S_RST_B: begin
                mem_sel <= 1'b1;
                if (!mem_busy) begin
                    case (idx)
                    5'd0: channel[7:0]   <= mem_dout;
                    5'd1: channel[15:8]  <= mem_dout;
                    5'd2: channel[23:16] <= mem_dout;
                    endcase
                    if (idx == 5'd2) begin
                        idx <= 5'd0;
                        state <= S_FET_A;
                    end else begin
                        idx <= idx + 5'd1;
                        state <= S_RST_A;
                    end
                end
            end

            // Fetch the 16-byte command block at the channel address.
            S_FET_A: begin
                mem_sel <= 1'b1;
                if (!mem_busy) begin
                    mem_rd <= 1'b1;
                    mem_addr <= channel[19:0] + {15'b0, idx};
                    state <= S_FET_B;
                end
            end
            S_FET_B: begin
                mem_sel <= 1'b1;
                if (!mem_busy) begin
                    cmd[idx] <= mem_dout;
                    if (idx == 5'd15) begin
                        idx <= 5'd0;
                        state <= S_EXEC;
                    end else begin
                        idx <= idx + 5'd1;
                        state <= S_FET_A;
                    end
                end
            end

            // Decode and start the command.  The drive's track counter
            // moves by the step count in every command, as the 8x300
            // does, including sense and specify.
            S_EXEC: begin
                dma_work  <= dma_addr;
                lba_work  <= lba_new;

                if (drv != 2'd0) begin
                    // Only the SD card is fitted: unit 0.  The others
                    // answer not-ready to sense and bad-command to the
                    // rest, and never interrupt.
                    drv_ok <= 1'b0;
                    if (cmd[11] == OP_SENSE)
                        status <= SS_DONE | SS_WFLT | SS_RDY;
                    else
                        status <= BADCMD;
                    state <= S_STAT_A;
                end else begin
                    drv_ok <= 1'b1;
                    curtrk[drv] <= trk_new[7:0];

                    case (cmd[11])
                    OP_READ: begin
                        sd_lba <= lba_new;
                        sd_cmd <= 6'd17;        // CMD17
                        sd_start <= 1'b1;
                        state <= S_SD_R;
                    end
                    OP_WRITE: begin
                        bidx <= 10'd0;
                        state <= S_CW_A;
                    end
                    OP_RHEAD: begin
                        hdr[0] <= 8'hA1;
                        hdr[1] <= 8'hFE;
                        hdr[2] <= trk_new[7:0];
                        hdr[3] <= 8'h00;
                        hdr[4] <= head_sel;
                        hdr[5] <= hdr_sector;
                        hdr[6] <= 8'h00;
                        hdr[7] <= 8'h00;
                        nexthdr[drv] <= (nexthdr[drv] == 5'd16)
                            ? 5'd0 : nexthdr[drv] + 5'd1;
                        idx <= 5'd0;
                        state <= S_HDR_A;
                    end
                    OP_FMT: begin
                        // A prepared SD image is not formatted in the
                        // guest yet; report the command good and leave
                        // the sector data alone.
                        status <= GOOD;
                        state <= S_STAT_A;
                    end
                    OP_SPEC: begin
                        enable_intr <= cmd[8][7];
                        status <= GOOD;
                        state <= S_STAT_A;
                    end
                    OP_SENSE: begin
                        status <= SS_DONE | SS_WFLT |
                            (trk_new[7:0] != 8'd0 ? SS_TRK0 : 8'h00);
                        state <= S_STAT_A;
                    end
                    OP_NOP: begin
                        status <= GOOD;
                        state <= S_STAT_A;
                    end
                    default: begin
                        status <= BADCMD;
                        state <= S_STAT_A;
                    end
                    endcase
                end
            end

            // Read: the SD engine fills the buffer, then we move it to
            // memory.  A failed block read is data-not-found.
            S_SD_R: begin
                if (sd_done) begin
                    if (sd_err) begin
                        status <= NODATA;
                        state <= S_STAT_A;
                    end else begin
                        bidx <= 10'd0;
                        state <= S_CR_A;
                    end
                end
            end
            S_CR_A: begin
                mem_sel <= 1'b1;
                if (!mem_busy) begin
                    buf_addr <= bidx;
                    state <= S_CR_B;
                end
            end
            S_CR_B: begin
                mem_sel <= 1'b1;
                if (!mem_busy)
                    state <= S_CR_C;
            end
            S_CR_C: begin
                mem_sel <= 1'b1;
                if (!mem_busy) begin
                    mem_wr <= 1'b1;
                    mem_addr <= dma_work[19:0] + {4'b0, bidx};
                    mem_din <= buf_dout;
                    state <= S_CR_D;
                end
            end
            S_CR_D: begin
                mem_sel <= 1'b1;
                if (!mem_busy) begin
                    if (bidx == 10'd511) begin
                        status <= GOOD;
                        state <= S_STAT_A;
                    end else begin
                        bidx <= bidx + 10'd1;
                        state <= S_CR_A;
                    end
                end
            end

            // Write: memory to the buffer, then one SD block write.
            S_CW_A: begin
                mem_sel <= 1'b1;
                if (!mem_busy) begin
                    mem_rd <= 1'b1;
                    mem_addr <= dma_work[19:0] + {4'b0, bidx};
                    state <= S_CW_B;
                end
            end
            S_CW_B: begin
                mem_sel <= 1'b1;
                if (!mem_busy) begin
                    buf_addr <= bidx;
                    buf_din <= mem_dout;
                    buf_we <= 1'b1;
                    state <= S_CW_C;
                end
            end
            S_CW_C: begin
                mem_sel <= 1'b1;
                if (!mem_busy) begin
                    if (bidx == 10'd511) begin
                        sd_lba <= lba_work;
                        sd_cmd <= 6'd24;        // CMD24
                        sd_start <= 1'b1;
                        state <= S_SD_W;
                    end else begin
                        bidx <= bidx + 10'd1;
                        state <= S_CW_A;
                    end
                end
            end
            S_SD_W: begin
                if (sd_done) begin
                    status <= sd_err ? NODATA : GOOD;
                    state <= S_STAT_A;
                end
            end

            // Read-header deposit: eight bytes at the DMA address.
            S_HDR_A: begin
                mem_sel <= 1'b1;
                if (!mem_busy) begin
                    mem_wr <= 1'b1;
                    mem_addr <= dma_work[19:0] + {15'b0, idx};
                    mem_din <= hdr[idx[2:0]];
                    state <= S_HDR_B;
                end
            end
            S_HDR_B: begin
                mem_sel <= 1'b1;
                if (!mem_busy) begin
                    if (idx == 5'd7) begin
                        status <= GOOD;
                        state <= S_STAT_A;
                    end else begin
                        idx <= idx + 5'd1;
                        state <= S_HDR_A;
                    end
                end
            end

            // Write the status byte back into the command block and
            // follow its link.
            S_STAT_A: begin
                mem_sel <= 1'b1;
                if (!mem_busy) begin
                    mem_wr <= 1'b1;
                    mem_addr <= channel[19:0] + 20'd12;
                    mem_din <= status;
                    state <= S_STAT_B;
                end
            end
            S_STAT_B: begin
                mem_sel <= 1'b1;
                if (!mem_busy) begin
                    channel <= link_addr;
                    if (enable_intr && drv_ok)
                        int_req <= 1'b1;
                    state <= S_IDLE;
                end
            end
            endcase
        end
    end

endmodule

`default_nettype wire
