// i8253.v - 8253 programmable interval timer, the SS1's heartbeat.
//
// Three 16-bit down counters fed by a 2 MHz enable (tick2m).  The SS1
// uses counter 0 as a rate generator: 62500 counts = 32 Hz, divided by
// the kernel to the 8 Hz tick.  Modes 0, 2 and 3 are modelled; 1, 4
// and 5 behave as 0 enough for a timer.
//
// Control word D7D6 = counter, D5D4 = access (1 LSB, 2 MSB, 3 both),
// D3D2D1 = mode, D0 = BCD (binary accepted too; Micronix uses binary).

`default_nettype none

module i8253 (
    input  wire        clk,
    input  wire        reset_n,
    input  wire        tick2m,      // 2 MHz enable

    input  wire        cs,
    input  wire [1:0]  addr,
    input  wire        rd_n,
    input  wire        wr_n,
    input  wire [7:0]  din,
    output reg  [7:0]  dout,

    output wire        out0,        // counter 0 output (32 Hz)
    output wire        out1,
    output wire        out2
);

    reg [1:0]  sel;
    reg [7:0]  ctrl [0:2];
    reg [15:0] cnt  [0:2];
    reg [15:0] lat  [0:2];
    reg [15:0] init [0:2];
    reg        rh   [0:2];          // next byte is MSB
    reg        run  [0:2];
    reg        o    [0:2];

    integer i;
    always @(posedge clk or negedge reset_n) begin
        if (!reset_n) begin
            sel <= 2'd0;
            for (i = 0; i < 3; i = i + 1) begin
                ctrl[i] <= 8'h00; cnt[i] <= 16'h0000;
                lat[i] <= 16'h0000; init[i] <= 16'h0000;
                rh[i] <= 1'b0; run[i] <= 1'b0; o[i] <= 1'b1;
            end
            dout <= 8'hFF;
        end else begin
            dout <= dout;
            if (cs && !wr_n) begin
                if (addr == 2'd3) begin
                    sel <= din[7:6];
                    ctrl[din[7:6]] <= din;
                    case (din[5:4])
                    2'd0: begin             // counter latch
                    end
                    2'd1: begin rh[din[7:6]] <= 1'b0; run[din[7:6]] <= 1'b0; end
                    2'd2: begin rh[din[7:6]] <= 1'b1; run[din[7:6]] <= 1'b0; end
                    default: rh[din[7:6]] <= 1'b0;
                    endcase
                end else begin
                    case (ctrl[addr][5:4])
                    2'd1: begin             // LSB only
                        cnt[addr] <= {8'h00, din};
                        init[addr] <= {8'h00, din};
                        run[addr] <= 1'b1; rh[addr] <= 1'b0;
                    end
                    2'd2: begin             // MSB only
                        cnt[addr] <= {din, 8'h00};
                        init[addr] <= {din, 8'h00};
                        run[addr] <= 1'b1; rh[addr] <= 1'b0;
                    end
                    default: begin          // both, LSB then MSB
                        if (!rh[addr]) begin
                            init[addr][7:0] <= din; rh[addr] <= 1'b1;
                        end else begin
                            init[addr][15:8] <= din;
                            cnt[addr] <= {din, init[addr][7:0]};
                            init[addr] <= {din, init[addr][7:0]};
                            rh[addr] <= 1'b0; run[addr] <= 1'b1;
                        end
                    end
                    endcase
                end
            end

            if (cs && !rd_n) begin
                if (addr == 2'd3)
                    dout <= 8'hFF;
                else begin
                    case (ctrl[addr][5:4])
                    2'd1: dout <= lat[addr][7:0];
                    2'd2: dout <= lat[addr][15:8];
                    default: begin
                        if (!rh[addr]) begin
                            dout <= lat[addr][7:0];
                            rh[addr] <= 1'b1;
                        end else begin
                            dout <= lat[addr][15:8];
                            rh[addr] <= 1'b0;
                        end
                    end
                    endcase
                end
            end else if (cs && !wr_n && (addr == 2'd3) && (din[7:6] == 2'd0))
                ; // no-op

            // latch snapshot when the latch command is written
            if (cs && !wr_n && (addr == 2'd3) && (din[5:4] == 2'd0))
                lat[din[7:6]] <= cnt[din[7:6]];

            if (tick2m) begin
                for (i = 0; i < 3; i = i + 1) begin
                    if (run[i]) begin
                        if (cnt[i] <= 16'd1) begin
                            cnt[i] <= init[i];
                            case (ctrl[i][3:1])
                            3'd2: o[i] <= 1'b1;           // rate gen reloads
                            3'd3: o[i] <= ~o[i];          // square
                            default: o[i] <= 1'b0;        // one-shot
                            endcase
                        end else begin
                            cnt[i] <= cnt[i] - 16'd1;
                            if (ctrl[i][3:1] == 3'd2)
                                o[i] <= (cnt[i] == 16'd2) ? 1'b0 : 1'b1;
                        end
                    end
                end
            end

        end
    end

    assign out0 = o[0];
    assign out1 = o[1];
    assign out2 = o[2];

endmodule

`default_nettype wire
