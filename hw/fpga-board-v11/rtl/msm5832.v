// msm5832.v - the SS1's MSM5832 real-time clock, 13 BCD digits.
//
// Ports: 0x7a = digit address (low nibble), 0x7b = digit data (low
// nibble).  Digits 0-12: 1s/10s seconds, 1s/10s minutes, 1s/10s hours,
// day of week, 1s/10s day, 1s/10s month, 1s/10s year.
//
// The calendar ticks from the 1 Hz enable and starts at 2026-01-01
// (Thursday).  It is self-contained; the DS1305 calendar in the
// Wunderbus path is separate.  Guest writes set a digit directly.

`default_nettype none

module msm5832 (
    input  wire        clk,
    input  wire        reset_n,
    input  wire        tick1s,

    input  wire        cs,
    input  wire [1:0]  addr,
    input  wire        rd_n,
    input  wire        wr_n,
    input  wire [7:0]  din,
    output reg  [7:0]  dout
);

    reg [3:0]  sel;
    reg [3:0]  s1, s10, m1, m10, h1, h10, wk, d1, d10, mo1, mo10,
               y1, y10;
    reg        wr_d, rd_d;

    function [7:0] two;
        input [3:0] t;
        input [3:0] o;
        begin
            two = ({4'b0, t} * 8'd10) + {4'b0, o};
        end
    endfunction

    // days in the current month
    function [4:0] dmax;
        input [3:0] mo1, mo10, y1, y10;
        begin
            if (two(mo10, mo1) == 8'd2)
                dmax = (two(y10, y1) % 8'd4 == 8'd0) ? 5'd29 : 5'd28;
            else if (two(mo10, mo1) == 8'd4 ||
                     two(mo10, mo1) == 8'd6 ||
                     two(mo10, mo1) == 8'd9 ||
                     two(mo10, mo1) == 8'd11)
                dmax = 5'd30;
            else
                dmax = 5'd31;
        end
    endfunction

    wire [7:0] sec  = two(s10, s1);
    wire [7:0] mins = two(m10, m1);
    wire [7:0] hrs  = two(h10, h1);
    wire [7:0] day  = two(d10, d1);
    wire [7:0] mon  = two(mo10, mo1);
    wire [7:0] yr   = two(y10, y1);

    // increment a two-digit field; returns the carry
    function carry2;            // 1 when the field wraps
        input [3:0] t;
        input [3:0] limit10;
        begin
            carry2 = (t == limit10);
        end
    endfunction

    task advance_date;
        begin
            if (wk == 4'd7) wk <= 4'd1; else wk <= wk + 4'd1;
            if (day == dmax(mo1, mo10, y1, y10)) begin
                d1 <= 4'd1; d10 <= 4'd0;
                if (mon == 8'd12) begin
                    mo1 <= 4'd1; mo10 <= 4'd0;
                    if (yr == 8'd99) begin
                        y1 <= 4'd0; y10 <= 4'd0;
                    end else if (y1 == 4'd9) begin
                        y1 <= 4'd0; y10 <= y10 + 4'd1;
                    end else
                        y1 <= y1 + 4'd1;
                end else if (mo1 == 4'd9) begin
                    mo1 <= 4'd0; mo10 <= mo10 + 4'd1;
                end else
                    mo1 <= mo1 + 4'd1;
            end else if (d1 == 4'd9) begin
                d1 <= 4'd0; d10 <= d10 + 4'd1;
            end else
                d1 <= d1 + 4'd1;
        end
    endtask

    always @(posedge clk or negedge reset_n) begin
        if (!reset_n) begin
            sel <= 4'd0; wr_d <= 1'b0; rd_d <= 1'b0;
            s1 <= 4'd0; s10 <= 4'd0;
            m1 <= 4'd0; m10 <= 4'd0;
            h1 <= 4'd0; h10 <= 4'd0;
            wk <= 4'd4;
            d1 <= 4'd1; d10 <= 4'd0;
            mo1 <= 4'd1; mo10 <= 4'd0;
            y1 <= 4'd6; y10 <= 4'd2;
            dout <= 8'hFF;
        end else begin
            wr_d <= (cs && !wr_n);
            rd_d <= (cs && !rd_n);

            if (cs && !wr_n && !wr_d) begin
                if (!addr[0])
                    sel <= din[3:0];
                else begin
                    case (sel)
                    4'd0: s1 <= din[3:0];   4'd1: s10 <= din[3:0];
                    4'd2: m1 <= din[3:0];   4'd3: m10 <= din[3:0];
                    4'd4: h1 <= din[3:0];   4'd5: h10 <= din[3:0];
                    4'd6: wk <= din[3:0];
                    4'd7: d1 <= din[3:0];   4'd8: d10 <= din[3:0];
                    4'd9: mo1 <= din[3:0];  4'd10: mo10 <= din[3:0];
                    4'd11: y1 <= din[3:0];  4'd12: y10 <= din[3:0];
                    default: ;
                    endcase
                end
            end

            if (cs && !rd_n && !rd_d) begin
                if (!addr[0])
                    dout <= {4'hF, sel};
                else begin
                    case (sel)
                    4'd0: dout <= {4'hF, s1};  4'd1: dout <= {4'hF, s10};
                    4'd2: dout <= {4'hF, m1};  4'd3: dout <= {4'hF, m10};
                    4'd4: dout <= {4'hF, h1};  4'd5: dout <= {4'hF, h10};
                    4'd6: dout <= {4'hF, wk};
                    4'd7: dout <= {4'hF, d1};  4'd8: dout <= {4'hF, d10};
                    4'd9: dout <= {4'hF, mo1}; 4'd10: dout <= {4'hF, mo10};
                    4'd11: dout <= {4'hF, y1}; 4'd12: dout <= {4'hF, y10};
                    default: dout <= 8'hFF;
                    endcase
                end
            end

            if (tick1s) begin
                if (s1 == 4'd9) begin
                    s1 <= 4'd0;
                    if (s10 == 4'd5) begin
                        s10 <= 4'd0;
                        if (m1 == 4'd9) begin
                            m1 <= 4'd0;
                            if (m10 == 4'd5) begin
                                m10 <= 4'd0;
                                if (hrs == 8'd23) begin
                                    h10 <= 4'd0;
                                    h1  <= 4'd0;
                                    advance_date;
                                end else if (h1 == 4'd9) begin
                                    h1  <= 4'd0;
                                    h10 <= h10 + 4'd1;
                                end else
                                    h1 <= h1 + 4'd1;
                            end else
                                m10 <= m10 + 4'd1;
                        end else
                            m1 <= m1 + 4'd1;
                    end else
                        s10 <= s10 + 4'd1;
                end else
                    s1 <= s1 + 4'd1;
            end
        end
    end

endmodule

`default_nettype wire
