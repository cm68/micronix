// msm5832.v - the SS1's MSM5832 RTC digit port, backed by the DS1305.
//
// Ports: 0x7a = digit address (low nibble), 0x7b = digit data (low
// nibble).  Digits 0-12: 1s/10s seconds, 1s/10s minutes, 1s/10s hours,
// day of week, 1s/10s day, 1s/10s month, 1s/10s year.
//
// The DS1305 is the calendar: ld_stb loads the thirteen digits from it
// (and, the first time, the write-back shadows), and the module does
// not count time itself.  A guest write to a digit updates the live
// digit and the shadow, then pulses wr_stb so the DS1305 is written
// with the full time.  The ghost write shadows are kept separately so
// a 1 Hz load cannot clobber a set-clock sequence in progress.
//
// The hour-tens digit's 0x08 is the 24-hour flag the kernel writes; the
// digit read keeps it (the kernel masks with 0x03) and the write-back
// strips it.

`default_nettype none

module msm5832 (
    input  wire        clk,
    input  wire        reset_n,

    input  wire        ld_stb,
    input  wire [7:0]  ld_sec,
    input  wire [7:0]  ld_min,
    input  wire [7:0]  ld_hour,
    input  wire [3:0]  ld_wday,
    input  wire [7:0]  ld_day,
    input  wire [7:0]  ld_month,
    input  wire [7:0]  ld_year,

    input  wire        cs,
    input  wire [1:0]  addr,
    input  wire        rd_n,
    input  wire        wr_n,
    input  wire [7:0]  din,
    output reg  [7:0]  dout,

    output wire [7:0]  wr_sec,
    output wire [7:0]  wr_min,
    output wire [7:0]  wr_hour,
    output wire [3:0]  wr_wday,
    output wire [7:0]  wr_day,
    output wire [7:0]  wr_month,
    output wire [7:0]  wr_year,
    output reg         wr_stb
);

    reg [3:0]  sel;
    reg [3:0]  s1, s10, m1, m10, h1, h10, wk, d1, d10, mo1, mo10, y1, y10;
    reg        wr_d, rd_d;

    // the write-back shadows, in BCD bytes
    reg [7:0]  wsec, wmin, whour, wdate, wmon, wyear;
    reg [3:0]  wday;
    reg        loaded;              // the first DS1305 load has happened

    assign wr_sec   = wsec;
    assign wr_min   = wmin;
    assign wr_hour  = whour;
    assign wr_wday  = wday;
    assign wr_day   = wdate;
    assign wr_month = wmon;
    assign wr_year  = wyear;

    always @(posedge clk or negedge reset_n) begin
        if (!reset_n) begin
            sel <= 4'd0;
            wr_d <= 1'b0;
            rd_d <= 1'b0;
            wr_stb <= 1'b0;
            loaded <= 1'b0;
            s1 <= 4'd0; s10 <= 4'd0;
            m1 <= 4'd0; m10 <= 4'd0;
            h1 <= 4'd0; h10 <= 4'd8;
            wk <= 4'd4;
            d1 <= 4'd1; d10 <= 4'd0;
            mo1 <= 4'd1; mo10 <= 4'd0;
            y1 <= 4'd6; y10 <= 4'd2;
            wsec <= 8'h00; wmin <= 8'h00; whour <= 8'h00;
            wday <= 4'd1; wdate <= 8'h01; wmon <= 8'h01; wyear <= 8'h26;
            dout <= 8'hFF;
        end else begin
            wr_d <= (cs && !wr_n);
            rd_d <= (cs && !rd_n);
            wr_stb <= 1'b0;

            // the DS1305 calendar load
            if (ld_stb) begin
                s1 <= ld_sec[3:0];    s10 <= ld_sec[7:4];
                m1 <= ld_min[3:0];    m10 <= ld_min[7:4];
                h1 <= ld_hour[3:0];   h10 <= ld_hour[7:4] | 4'h8;
                wk <= ld_wday;
                d1 <= ld_day[3:0];    d10 <= ld_day[7:4];
                mo1 <= ld_month[3:0]; mo10 <= ld_month[7:4];
                y1 <= ld_year[3:0];   y10 <= ld_year[7:4];
                if (!loaded) begin
                    loaded <= 1'b1;
                    wsec <= ld_sec;  wmin <= ld_min;  whour <= ld_hour;
                    wday <= ld_wday; wdate <= ld_day; wmon <= ld_month;
                    wyear <= ld_year;
                end
            end

            // destination register: command on 0x7a, data on 0x7b
            if (cs && !wr_n && !wr_d) begin
                if (!addr[0])
                    sel <= din[3:0];
                else begin
                    case (sel)
                    4'd0:  begin s1  <= din[3:0]; wsec[3:0]  <= din[3:0]; end
                    4'd1:  begin s10 <= din[3:0]; wsec[7:4]  <= din[3:0]; end
                    4'd2:  begin m1  <= din[3:0]; wmin[3:0]  <= din[3:0]; end
                    4'd3:  begin m10 <= din[3:0]; wmin[7:4]  <= din[3:0]; end
                    4'd4:  begin h1  <= din[3:0]; whour[3:0] <= din[3:0]; end
                    4'd5:  begin h10 <= din[3:0]; whour[7:4] <= din[1:0]; end
                    4'd6:  begin wk  <= din[3:0]; wday       <= din[3:0]; end
                    4'd7:  begin d1  <= din[3:0]; wdate[3:0] <= din[3:0]; end
                    4'd8:  begin d10 <= din[3:0]; wdate[7:4] <= din[3:0]; end
                    4'd9:  begin mo1 <= din[3:0]; wmon[3:0]  <= din[3:0]; end
                    4'd10: begin mo10 <= din[3:0]; wmon[7:4] <= din[3:0]; end
                    4'd11: begin y1  <= din[3:0]; wyear[3:0] <= din[3:0]; end
                    4'd12: begin y10 <= din[3:0]; wyear[7:4] <= din[3:0]; end
                    default: ;
                    endcase
                    wr_stb <= 1'b1;
                end
            end

            if (cs && !rd_n && !rd_d) begin
                if (!addr[0])
                    dout <= {4'hF, sel};
                else case (sel)
                    4'd0:  dout <= {4'hF, s1};
                    4'd1:  dout <= {4'hF, s10};
                    4'd2:  dout <= {4'hF, m1};
                    4'd3:  dout <= {4'hF, m10};
                    4'd4:  dout <= {4'hF, h1};
                    4'd5:  dout <= {4'hF, h10};
                    4'd6:  dout <= {4'hF, wk};
                    4'd7:  dout <= {4'hF, d1};
                    4'd8:  dout <= {4'hF, d10};
                    4'd9:  dout <= {4'hF, mo1};
                    4'd10: dout <= {4'hF, mo10};
                    4'd11: dout <= {4'hF, y1};
                    4'd12: dout <= {4'hF, y10};
                    default: dout <= 8'hFF;
                endcase
            end
        end
    end

endmodule

`default_nettype wire
