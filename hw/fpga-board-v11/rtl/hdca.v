// hdca.v - the Morrow HDCA Winchester controller, backed by the microSD.
//
// Port map (mon447 and sys/hdca.c):
//   0x50  write control      read primary status (PSR)
//   0x51  write command      read secondary status (SSR)
//   0x52  write func/step    read INTCLR (returns 0xFF)
//   0x53  write data         read data
//
// The 1 KB buffer is dpram1k: page 0 (0-511) is the sector, 512-515 the
// four-byte header (head, track, sector, key).  A READSEC moves the
// block into the sector page with the controller's two-byte ring
// rotation (the first two bytes the host reads are the last two of the
// sector - the boot address), hence sd_spi's rot = 2.  A WRITESEC
// writes the page as-is.
//
// The card is a raw image with the M26-like geometry 8 heads x 32
// sectors x 244 tracks.  LBA = ((track*8) + head)*32 + (sector-1).
//
// PSR_OPDONE drives INT_A (op done); a completed step drives INT_B
// (seek done).  Both share the card's VI line.  Reads of the data port
// use page 0, matching the controller model.

`default_nettype none

module hdca (
    input  wire        clk,
    input  wire        reset_n,

    input  wire        cs,
    input  wire [1:0]  addr,
    input  wire        rd_n,
    input  wire        wr_n,
    input  wire [7:0]  din,
    output reg  [7:0]  dout,

    output reg         sd_start,
    output reg  [5:0]  sd_cmd,
    output reg  [31:0] sd_lba,
    output wire [9:0]  sd_rot,
    input  wire        sd_busy,
    input  wire        sd_done,
    input  wire        sd_err,

    output wire [9:0]  buf_addr,
    output wire [7:0]  buf_din,
    output wire        buf_we,
    input  wire [7:0]  buf_dout,

    output reg         int_opdone,
    output reg         int_seekdone
);

    localparam PSR_NTRK0   = 8'h01,
               PSR_OPDONE  = 8'h02,
               PSR_COMPLT  = 8'h04,
               PSR_TIMOUT  = 8'h08,
               PSR_NFAULT  = 8'h10,
               PSR_NREADY  = 8'h20,
               PSR_ILEVEL  = 8'h40,
               PSR_HALT    = 8'h80;
    localparam SSR_SDONE = 8'h01;
    localparam CMD_RAMDATA = 8'd0, CMD_READSEC = 8'd1, CMD_READHDR = 8'd3,
               CMD_WRITESEC = 8'd5, CMD_WRITEHDR = 8'd7,
               CMD_RAMHDR = 8'd8;

    reg [7:0]  control, func, psr, ssr, track;
    reg        step_d, indextoggle, rampage;
    reg [8:0]  ramptr;
    reg        wr_d, rd_d;
    reg        hl_req, hdr_req;
    reg [1:0]  hl_idx, hdr_idx;
    reg [31:0] op_lba;
    reg [5:0]  op_cmd;
    reg        op_wr;

    wire do_wr = cs && !wr_n && !wr_d;
    wire do_rd = cs && !rd_n && !rd_d;

    wire cpu_data_r = do_rd && (addr == 2'd3);
    wire cpu_data_w = do_wr && (addr == 2'd3);
    wire [9:0] cpu_addr = cpu_data_r ? {1'b0, ramptr} : {rampage, ramptr};
    wire [9:0] hl_addr  = 10'd512 + {8'b0, hl_idx};
    wire [9:0] hdr_addr = 10'd512 + {8'b0, hdr_idx};

    assign buf_addr = hl_req ? hl_addr : (hdr_req ? hdr_addr : cpu_addr);
    assign buf_din  = hdr_req ? hdr_byte(hdr_idx) : din;
    assign buf_we   = cpu_data_w || (hdr_req && !hl_req);
    assign sd_rot   = 10'd2;

    function [7:0] hdr_byte;
        input [1:0] i;
        begin
            case (i)
                2'd0: hdr_byte = ((func & 8'hF0) >> 4) ^ 8'h0F;
                2'd1: hdr_byte = track;
                2'd2: hdr_byte = 8'h01;
                default: hdr_byte = 8'h00;
            endcase
        end
    endfunction

    // track after this func write (for NTRK0)
    wire [7:0] track_n = (do_wr && (addr == 2'd2) && din[2] && !step_d)
                       ? (din[3] ? (track != 8'h00 ? track - 8'd1 : track)
                                 : track + 8'd1)
                       : track;

    always @(posedge clk or negedge reset_n) begin
        if (!reset_n) begin
            control <= 8'h00;
            func <= 8'h00;
            track <= 8'h00;
            // The step line idles high (the driver writes FUNC_STEP as
            // its parked state) and a track moves on the rise after a
            // fall, as hwsim/d1/hdca.c models it.  Starting high makes
            // the selector's first parked write (0xFCh) a no-op.
            step_d <= 1'b1;
            wr_d <= 1'b0;
            rd_d <= 1'b0;
            psr <= PSR_HALT | PSR_NFAULT | PSR_COMPLT | PSR_OPDONE;
            ssr <= 8'h00;
            indextoggle <= 1'b1;
            rampage <= 1'b0;
            ramptr <= 9'd0;
            int_opdone <= 1'b0;
            int_seekdone <= 1'b0;
            hl_req <= 1'b0;
            hl_idx <= 2'd0;
            op_lba <= 32'd0;
            op_cmd <= 6'd0;
            op_wr <= 1'b0;
            hdr_req <= 1'b0;
            hdr_idx <= 2'd0;
            sd_start <= 1'b0;
            sd_cmd <= 6'd0;
            sd_lba <= 32'd0;
            dout <= 8'hFF;
        end else begin
            psr <= psr;
            ssr <= ssr;
            sd_start <= 1'b0;
            wr_d <= (cs && !wr_n);
            rd_d <= (cs && !rd_n);

            // ---------------- CPU writes ----------------
            if (do_wr) begin
                case (addr)
                2'd0: control <= din;
                2'd1: begin
                    psr <= psr & ~PSR_OPDONE;
                    int_opdone <= 1'b0;
                    case (din)
                    CMD_RAMDATA: begin rampage <= 1'b0; ramptr <= 9'd0; end
                    CMD_RAMHDR:  begin rampage <= 1'b1; ramptr <= 9'd0; end
                    CMD_READHDR: begin
                        hdr_req <= 1'b1;
                        hdr_idx <= 2'd0;
                        psr <= psr | PSR_OPDONE;
                        int_opdone <= 1'b1;
                    end
                    CMD_WRITEHDR: begin
                        psr <= psr | PSR_OPDONE;
                        int_opdone <= 1'b1;
                    end
                    CMD_READSEC, CMD_WRITESEC: begin
                        hl_req <= 1'b1;
                        hl_idx <= 2'd0;
                        op_cmd <= (din == CMD_WRITESEC) ? 6'd24 : 6'd17;
                        op_wr <= (din == CMD_WRITESEC);
                    end
                    default: ;
                    endcase
                end
                2'd2: begin
                    func <= din;
                    if (din[2] && !step_d) begin
                        track <= track_n;
                        indextoggle <= 1'b1;
                        psr <= (psr | PSR_COMPLT) & ~PSR_NTRK0;
                        ssr <= ssr | SSR_SDONE;
                        int_seekdone <= 1'b1;
                    end else if (!din[2]) begin
                        psr <= psr & ~PSR_COMPLT;
                    end else
                        psr <= psr | PSR_COMPLT;
                    step_d <= din[2];
                end
                2'd3: ramptr <= ramptr + 9'd1;
                endcase
            end

            // NTRK0 follows the arm; set after any track change.
            if (do_wr && (addr == 2'd2)) begin
                if (track_n != 8'h00)
                    psr <= psr | PSR_NTRK0;
                else
                    psr <= psr & ~PSR_NTRK0;
            end

            // ---------------- CPU reads ----------------
            if (do_rd) begin
                case (addr)
                2'd0: begin
                    dout <= psr ^ (indextoggle ? PSR_ILEVEL : 8'h00);
                    if (indextoggle)
                        psr <= psr ^ PSR_ILEVEL;
                end
                2'd1: dout <= ssr;
                2'd2: begin
                    ssr <= ssr & ~SSR_SDONE;
                    int_seekdone <= 1'b0;
                    dout <= 8'hFF;
                end
                2'd3: begin
                    dout <= buf_dout;
                    ramptr <= ramptr + 9'd1;
                end
                endcase
            end

            // ---------------- header latch ----------------
            if (hl_req) begin
                case (hl_idx)
                2'd0: op_lba[31:24] <= buf_dout;    // head
                2'd1: op_lba[23:16] <= buf_dout;    // track
                2'd2: op_lba[15:8]  <= buf_dout;    // sector
                2'd3: begin
                    op_lba[7:0] <= buf_dout;        // key
                    sd_lba <= ({16'b0, op_lba[23:16]} << 8) +
                              ({29'b0, op_lba[26:24]} << 5) +
                              {24'b0, op_lba[15:8]} - 32'd1;
                    sd_cmd <= op_cmd;
                    sd_start <= 1'b1;
                    hl_req <= 1'b0;
                end
                endcase
                if (hl_idx != 2'd3)
                    hl_idx <= hl_idx + 2'd1;
            end

            // ---------------- READHDR deposit ----------------
            if (hdr_req) begin
                if (hdr_idx == 2'd3)
                    hdr_req <= 1'b0;
                else
                    hdr_idx <= hdr_idx + 2'd1;
            end

            // ---------------- SD completion ----------------
            if (sd_done) begin
                if (sd_err) begin
                    psr <= psr | PSR_TIMOUT;
                end else begin
                    psr <= (psr | PSR_OPDONE) & ~PSR_HALT;
                    int_opdone <= 1'b1;
                    rampage <= 1'b0;
                    ramptr <= 9'd0;
                end
            end
        end
    end

endmodule

`default_nettype wire
