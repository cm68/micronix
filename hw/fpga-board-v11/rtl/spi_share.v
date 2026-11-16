// spi_share.v - one SPI bus, two users: the microSD and the DS1305.
//
// SCLK/MOSI/MISO are shared (P6-2/6/4 on the V1.1, wired to the P20 SD
// adaptor and to the DS1305 module in the proto area).  Each device has
// its own chip select: SD on F_BAR3 (P6-24), DS1305 on F_BAR7 (P6-32).
//
// The SD engine owns its CS as a level for a whole command/data phase,
// so the RTC is only served while the SD's CS is deasserted.  Within a
// command the SD's byte requests win (the RTC waits a few microseconds).
// Mode 0.  The RTC's 16-bit transfer runs at the fast rate (2 MHz);
// the SD engine may ask for the slow rate (390 kHz) during its init.
//
// An F_BAR pin drives an LED through 1k to VCC, so a line the card
// drives low sinks about 1 mA into the LED; harmless.

`default_nettype none

module spi_share (
    input  wire        clk,          // 50 MHz
    input  wire        reset_n,

    // DS1305 (16-bit transfer)
    input  wire        rtc_req,
    input  wire [15:0] rtc_tx,
    output reg  [15:0] rtc_rx,
    output reg         rtc_done,
    output wire        rtc_cs_n,

    // microSD (byte transfers; CS is a level)
    input  wire        sd_req,
    input  wire [7:0]  sd_tx,
    input  wire        sd_slow,
    output reg  [7:0]  sd_rx,
    output reg         sd_done,
    input  wire        sd_cs,        // 1 = card selected, held by the engine
    output wire        sd_cs_n,

    // pins
    output reg         sclk,
    output reg         mosi,
    input  wire        miso
);

    localparam S_IDLE = 3'd0,
               S_LOW  = 3'd1,       // SCLK low, MOSI driven
               S_HIGH = 3'd2,       // SCLK high, sample near the end
               S_HOLD = 3'd3,       // drop SCLK, deassert CS
               S_DONE = 3'd4;

    reg [2:0]  state;
    reg        owner;               // 0 = rtc, 1 = sd
    reg [15:0] tx;
    reg [15:0] rx;
    reg [4:0]  left;                // bits still to shift
    reg [7:0]  halfcnt;
    reg [7:0]  half;                // half-period in clk
    reg        cs_rtc, cs_sd;

    wire use_sd = sd_cs | (sd_req & ~owner & ~cs_rtc);
    assign rtc_cs_n = ~cs_rtc;
    assign sd_cs_n  = ~sd_cs;

    always @(posedge clk or negedge reset_n) begin
        if (!reset_n) begin
            state <= S_IDLE;
            owner <= 1'b1;
            tx <= 16'h0000;
            rx <= 16'h0000;
            rtc_rx <= 16'h0000;
            sd_rx <= 8'h00;
            rtc_done <= 1'b0;
            sd_done <= 1'b0;
            left <= 5'd0;
            halfcnt <= 8'd0;
            half <= 8'd12;
            cs_rtc <= 1'b0;
            cs_sd <= 1'b0;
            sclk <= 1'b0;
            mosi <= 1'b1;
        end else begin
            rtc_done <= 1'b0;
            sd_done <= 1'b0;

            case (state)
            S_IDLE: begin
                sclk <= 1'b0;
                cs_rtc <= 1'b0;
                cs_sd <= 1'b0;
                if (rtc_req && !sd_cs && !sd_req) begin
                    owner <= 1'b0;
                    cs_rtc <= 1'b1;
                    tx <= rtc_tx;
                    left <= 5'd16;
                    half <= 8'd12;
                    halfcnt <= 8'd0;
                    mosi <= rtc_tx[15];
                    state <= S_LOW;
                end else if (sd_req) begin
                    owner <= 1'b1;
                    cs_sd <= 1'b1;
                    tx <= {sd_tx, 8'h00};
                    left <= 5'd8;
                    half <= sd_slow ? 8'd64 : 8'd12;
                    halfcnt <= 8'd0;
                    mosi <= sd_tx[7];
                    state <= S_LOW;
                end
            end

            S_LOW: begin
                // MOSI has been valid since the falling edge.
                if (halfcnt == half - 8'd1) begin
                    halfcnt <= 8'd0;
                    sclk <= 1'b1;
                    state <= S_HIGH;
                end else
                    halfcnt <= halfcnt + 8'd1;
            end

            S_HIGH: begin
                if (halfcnt == half - 8'd1) begin
                    // Sample just before the falling edge.
                    rx <= {rx[14:0], miso};
                    halfcnt <= 8'd0;
                    sclk <= 1'b0;
                    tx <= {tx[14:0], 1'b0};
                    mosi <= tx[14];
                    left <= left - 5'd1;
                    if (left == 5'd1)
                        state <= S_HOLD;
                    else
                        state <= S_LOW;
                end else
                    halfcnt <= halfcnt + 8'd1;
            end

            S_HOLD: begin
                // One more half period with SCLK low, then release.
                if (halfcnt == half - 8'd1) begin
                    halfcnt <= 8'd0;
                    cs_rtc <= 1'b0;
                    cs_sd <= 1'b0;
                    if (owner == 1'b0) begin
                        rtc_rx <= rx;
                        rtc_done <= 1'b1;
                    end else begin
                        sd_rx <= rx[7:0];
                        sd_done <= 1'b1;
                    end
                    state <= S_IDLE;
                end else
                    halfcnt <= halfcnt + 8'd1;
            end

            default: state <= S_IDLE;
            endcase
        end
    end

endmodule

`default_nettype wire
