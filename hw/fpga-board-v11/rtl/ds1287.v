// ds1287.v - DS1287/DS12887-compatible RTC bridge for the nwX287 module.
//
// The nwX287 is a 24-pin DIP clone of the Dallas DS1287/DS12887 (and
// BQ3287, OEC12C887, VT82887): Intel-mode multiplexed AD0-AD7, /AS,
// /DS, R/W, /CS, /RST.  The BQ3285ES inside is a 5 V part.
//
// The module's AD bus is wired to the SRAM data nets on the 5 V side of
// U15, so the FPGA reaches it through U15 and the SRAM's /CE//OE//WE
// are the data-bus mux: during an RTC access the SRAM is deselected and
// the module is the only driver.  Because the CPU uses those same data
// nets for the 1 MB SRAM, the bridge holds the CPU (wait_n low) and the
// top gates the SRAM's chip selects off for the duration.
//
// The calendar cache reads the seven time registers once a second after
// checking UIP (0x00 sec, 0x02 min, 0x04 hour, 0x06 day, 0x07 date,
// 0x08 month, 0x09 year) and writes them back on a set-clock with
// register B's SET bit around the sequence.  Register B is left at
// 24-hour BCD.

`default_nettype none

module ds1287 (
    input  wire        clk,
    input  wire        reset_n,

    // the shared P19 data bus (through U15 to the module)
    inout  wire [7:0]  d,
    output wire        d_dir,       // P19_DIR: 1 = FPGA drives the bus
    output wire        busy,        // the bridge owns P19
    input  wire        bus_ok,      // no CPU local-memory cycle

    // the module's control pins
    output wire        as_n,
    output wire        ds_n,
    output wire        rw,
    output wire        cs_n,

    // calendar to the MSM5832 mirror
    output reg         cal_valid,
    output reg  [7:0]  cal_sec,
    output reg  [7:0]  cal_min,
    output reg  [7:0]  cal_hour,
    output reg  [3:0]  cal_wday,
    output reg  [7:0]  cal_day,
    output reg  [7:0]  cal_month,
    output reg  [7:0]  cal_year,

    input  wire [7:0]  wr_sec,
    input  wire [7:0]  wr_min,
    input  wire [7:0]  wr_hour,
    input  wire [3:0]  wr_wday,
    input  wire [7:0]  wr_day,
    input  wire [7:0]  wr_month,
    input  wire [7:0]  wr_year,
    input  wire        wr_stb
);

    // ---------------------------------------------------------------
    // DS1287 Intel-mode bus master
    // ---------------------------------------------------------------
    localparam B_IDLE = 3'd0, B_ADDR = 3'd1, B_ADDR2 = 3'd2,
               B_RD = 3'd3, B_RD2 = 3'd4, B_WR = 3'd5, B_WR2 = 3'd6,
               B_END = 3'd7;

    reg [2:0]  bs;
    reg [3:0]  bc;
    reg [6:0]  ba;
    reg [7:0]  bdi, bdo;
    reg        bw, bdone, bbusy;
    wire       bstart;
    reg [7:0]  drv;
    reg        drv_en;

    assign busy  = bbusy;
    assign d_dir = drv_en;
    assign as_n  = (bs == B_ADDR) ? 1'b0 : 1'b1;
    assign ds_n  = (bs == B_RD || bs == B_RD2 || bs == B_WR ||
                    bs == B_WR2) ? 1'b0 : 1'b1;
    assign rw    = (bs == B_RD || bs == B_RD2) ? 1'b1 : 1'b0;
    assign cs_n  = (bs == B_IDLE || bs == B_END) ? 1'b1 : 1'b0;

    assign d = drv_en ? drv : 8'hzz;

    always @(posedge clk or negedge reset_n) begin
        if (!reset_n) begin
            bs <= B_IDLE;
            bc <= 4'd0;
            ba <= 7'd0;
            bdi <= 8'h00;
            bdo <= 8'h00;
            bw <= 1'b0;
            bdone <= 1'b0;
            bbusy <= 1'b0;
            drv <= 8'h00;
            drv_en <= 1'b0;
        end else begin
            bdone <= 1'b0;

            case (bs)
            B_IDLE: begin
                drv_en <= 1'b0;
                // bus_ok is the T80's T1 (MREQ inactive): no SRAM cycle
                // is using P19.  bbusy then holds the CPU (WAIT) and the
                // top takes the SRAM's chip selects away.
                if (bstart && bus_ok) begin
                    ba <= r_addr;
                    bdi <= r_din;
                    bw <= r_wr;
                    drv <= {1'b0, r_addr};
                    drv_en <= 1'b1;
                    bbusy <= 1'b1;
                    bs <= B_ADDR;
                    bc <= 4'd0;
                end
            end
            B_ADDR: begin
                drv <= {1'b0, ba};
                drv_en <= 1'b1;
                if (bc == 4'd1) begin
                    bs <= B_ADDR2;
                    bc <= 4'd0;
                end else
                    bc <= bc + 4'd1;
            end
            B_ADDR2: begin
                // /AS is high here: the address is latched
                if (bw) begin
                    drv <= bdi;
                    drv_en <= 1'b1;
                    bs <= B_WR;
                end else begin
                    drv_en <= 1'b0;
                    bs <= B_RD;
                end
                bc <= 4'd0;
            end
            B_RD: begin
                drv_en <= 1'b0;
                if (bc == 4'd3) begin
                    bs <= B_RD2;
                    bc <= 4'd0;
                end else
                    bc <= bc + 4'd1;
            end
            B_RD2: begin
                bdo <= d;
                bs <= B_END;
            end
            B_WR: begin
                drv <= bdi;
                drv_en <= 1'b1;
                if (bc == 4'd2) begin
                    bs <= B_WR2;
                    bc <= 4'd0;
                end else
                    bc <= bc + 4'd1;
            end
            B_WR2: begin
                bs <= B_END;
            end
            B_END: begin
                drv_en <= 1'b0;
                bbusy <= 1'b0;
                bdone <= 1'b1;
                bs <= B_IDLE;
            end
            endcase
        end
    end

    // ---------------------------------------------------------------
    // calendar sequencer
    // ---------------------------------------------------------------
    localparam C_INIT = 3'd0, C_IDLE = 3'd1, C_RDA = 3'd2,
               C_UIPW = 3'd3, C_RDT = 3'd4, C_WSET = 3'd5,
               C_WT = 3'd6, C_WEND = 3'd7;

    reg [2:0]  cs;
    reg [2:0]  ci;
    reg [7:0]  tmp [0:6];
    reg [15:0] uipcnt;
    reg        go;
    reg        r_wr;
    reg [6:0]  r_addr;
    reg [7:0]  r_din;
    reg        req_start;
    reg        read_pending, write_pending;
    reg [31:0] hzcnt;
    reg        read_tick;

    assign bstart = req_start;

    function [6:0] taddr;
        input [2:0] i;
        begin
            case (i)
                3'd0: taddr = 7'h00;    // seconds
                3'd1: taddr = 7'h02;    // minutes
                3'd2: taddr = 7'h04;    // hours
                3'd3: taddr = 7'h06;    // day of week
                3'd4: taddr = 7'h07;    // date
                3'd5: taddr = 7'h08;    // month
                default: taddr = 7'h09; // year
            endcase
        end
    endfunction

    function [7:0] wdata;
        input [2:0] i;
        begin
            case (i)
                3'd0: wdata = wr_sec;
                3'd1: wdata = wr_min;
                3'd2: wdata = wr_hour;
                3'd3: wdata = {4'b0000, wr_wday};
                3'd4: wdata = wr_day;
                3'd5: wdata = wr_month;
                default: wdata = wr_year;
            endcase
        end
    endfunction

    // 1 Hz read trigger
    always @(posedge clk or negedge reset_n) begin
        if (!reset_n) begin
            hzcnt <= 32'd0;
            read_tick <= 1'b0;
        end else if (hzcnt == 32'd3999999) begin
            hzcnt <= 32'd0;
            read_tick <= 1'b1;
        end else begin
            hzcnt <= hzcnt + 32'd1;
            read_tick <= 1'b0;
        end
    end

    always @(posedge clk or negedge reset_n) begin
        if (!reset_n) begin
            cs <= C_INIT;
            ci <= 3'd0;
            go <= 1'b0;
            r_wr <= 1'b0;
            r_addr <= 7'd0;
            r_din <= 8'h00;
            req_start <= 1'b0;
            read_pending <= 1'b0;
            write_pending <= 1'b0;
            cal_valid <= 1'b0;
            cal_sec <= 8'h00;
            cal_min <= 8'h00;
            cal_hour <= 8'h00;
            cal_wday <= 4'd1;
            cal_day <= 8'h01;
            cal_month <= 8'h01;
            cal_year <= 8'h00;
        end else begin
            cal_valid <= 1'b0;

            if (read_tick)
                read_pending <= 1'b1;
            if (wr_stb)
                write_pending <= 1'b1;

            if (!go) begin
                case (cs)
                C_INIT: begin
                    r_wr <= 1'b1;
                    r_addr <= 7'h0B;
                    r_din <= 8'h02;         // 24-hour BCD, no interrupts
                    req_start <= 1'b1;
                    go <= 1'b1;
                end
                C_IDLE: begin
                    if (write_pending) begin
                        write_pending <= 1'b0;
                        cs <= C_WSET;
                    end else if (read_pending) begin
                        read_pending <= 1'b0;
                        cs <= C_RDA;
                    end
                end
                C_WSET: begin
                    r_wr <= 1'b1;
                    r_addr <= 7'h0B;
                    r_din <= 8'h82;         // SET | 24-hour | BCD
                    req_start <= 1'b1;
                    go <= 1'b1;
                end
                C_RDA: begin
                    r_wr <= 1'b0;
                    r_addr <= 7'h0A;        // register A, UIP
                    req_start <= 1'b1;
                    go <= 1'b1;
                end
                C_UIPW: begin
                    if (uipcnt == 16'd2000) begin
                        uipcnt <= 16'd0;
                        cs <= C_RDA;
                    end else
                        uipcnt <= uipcnt + 16'd1;
                end
                C_RDT: begin
                    r_wr <= 1'b0;
                    r_addr <= taddr(ci);
                    req_start <= 1'b1;
                    go <= 1'b1;
                end
                C_WT: begin
                    r_wr <= 1'b1;
                    r_addr <= taddr(ci);
                    r_din <= wdata(ci);
                    req_start <= 1'b1;
                    go <= 1'b1;
                end
                default: begin          // C_WEND
                    r_wr <= 1'b1;
                    r_addr <= 7'h0B;
                    r_din <= 8'h02;         // clear SET
                    req_start <= 1'b1;
                    go <= 1'b1;
                end
                endcase
            end else begin
                if (bbusy)
                    req_start <= 1'b0;

                if (bdone) begin
                    go <= 1'b0;
                    case (cs)
                    C_INIT: begin
                        cs <= C_IDLE;
                    end
                    C_WSET: begin
                        ci <= 3'd0;
                        cs <= C_WT;
                    end
                    C_RDA: begin
                        if (bdo[7]) begin
                            uipcnt <= 16'd0;
                            cs <= C_UIPW;
                        end else begin
                            ci <= 3'd0;
                            cs <= C_RDT;
                        end
                    end
                    C_RDT: begin
                        tmp[ci] <= bdo;
                        if (ci == 3'd6) begin
                            cal_sec   <= tmp[0];
                            cal_min   <= tmp[1];
                            cal_hour  <= tmp[2];
                            cal_wday  <= tmp[3][3:0];
                            cal_day   <= tmp[4];
                            cal_month <= tmp[5];
                            cal_year  <= bdo;   // this beat
                            cal_valid <= 1'b1;
                            cs <= C_IDLE;
                        end else begin
                            ci <= ci + 3'd1;
                            cs <= C_RDT;
                        end
                    end
                    C_WT: begin
                        if (ci == 3'd6)
                            cs <= C_WEND;
                        else begin
                            ci <= ci + 3'd1;
                            cs <= C_WT;
                        end
                    end
                    default: begin      // C_WEND
                        cal_sec   <= wr_sec;
                        cal_min   <= wr_min;
                        cal_hour  <= wr_hour;
                        cal_wday  <= wr_wday;
                        cal_day   <= wr_day;
                        cal_month <= wr_month;
                        cal_year  <= wr_year;
                        cal_valid <= 1'b1;
                        cs <= C_IDLE;
                    end
                    endcase
                end
            end
        end
    end

endmodule

`default_nettype wire
