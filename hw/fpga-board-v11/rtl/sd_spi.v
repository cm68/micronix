// sd_spi.v - microSD block engine for the HDCA.
//
// SPI mode 0.  Init: 10 dummy bytes, CMD0, CMD8, CMD55/ACMD41 until
// ready, CMD58 (OCR, for CCS/addressing mode).  Then CMD17 (read) or
// CMD24 (write) of 512-byte blocks between the engine and dpram port B.
//
// The card holds a raw HDCA image; the HDCA supplies the LBA.  In byte
// addressing mode (CCS = 0) the 32-bit argument is lba << 9.
//
// CS is deasserted between commands; SCLK/MOSI/MISO go through
// spi_share with the DS1305.

`default_nettype none

module sd_spi (
    input  wire        clk,          // 50 MHz
    input  wire        reset_n,

    // byte engine (spi_share)
    output reg         sd_req,
    output reg  [7:0]  sd_tx,
    input  wire [7:0]  sd_rx,
    input  wire        sd_done,
    output reg         sd_cs,
    output reg         sd_slow,

    // command
    input  wire        cmd_start,
    input  wire [5:0]  cmd,          // 17 or 24
    input  wire [31:0] lba,
    input  wire [9:0]  rot,
    output reg         busy,
    output reg         done,
    output reg         err,

    // buffer page 0 (dpram port B)
    output reg  [9:0]  buf_addr,
    output reg  [7:0]  buf_din,
    output reg         buf_we,
    input  wire [7:0]  buf_dout
);

    localparam S_PWRUP = 6'd0,  S_PWRUP_W = 6'd1,
               S_SETUP = 6'd2,
               S_SEND  = 6'd3,  S_SEND_W  = 6'd4,
               S_R1    = 6'd5,  S_R1_W    = 6'd6,
               S_RD4   = 6'd7,  S_RD4_W   = 6'd8,
               S_READY = 6'd9,
               S_TOKEN = 6'd10, S_TOKEN_W = 6'd11,
               S_XFER  = 6'd12, S_XFER_P  = 6'd13, S_XFER_W = 6'd14,
               S_STORE = 6'd15,
               S_CRC   = 6'd16, S_CRC_W   = 6'd17,
               S_RESP  = 6'd18, S_RESP_W  = 6'd19,
               S_BUSY  = 6'd20, S_BUSY_W  = 6'd21,
               S_TOKW  = 6'd22,
               S_FIN   = 6'd23,
               S_FAIL  = 6'd24;

    reg [5:0]  state;
    reg [5:0]  after;           // return state for S_SEND/S_R1/S_RD4
    reg [7:0]  cmd_buf [0:5];
    reg [2:0]  cidx;
    reg [9:0]  bcnt;
    reg [3:0]  init_step;       // 0 CMD0, 1 CMD8, 2 CMD55, 3 CMD41,
                                // 4 CMD58, 5 ready
    reg [7:0]  r1;
    reg [1:0]  rd4;
    reg        blk_mode;
    reg        wr;
    reg [15:0] retry;
    reg        in_init;

    // ---------------- byte engine handshake ----------------
    reg        bgo, bbusy, bdone;
    reg [7:0]  btx, brx;

    always @(posedge clk or negedge reset_n) begin
        if (!reset_n) begin
            sd_req <= 1'b0;
            sd_tx <= 8'hFF;
            bbusy <= 1'b0;
            bdone <= 1'b0;
            brx <= 8'hFF;
        end else begin
            bdone <= 1'b0;
            if (!bbusy && bgo) begin
                bbusy <= 1'b1;
                sd_tx <= btx;
                sd_req <= 1'b1;
            end else if (bbusy && sd_done) begin
                bbusy <= 1'b0;
                sd_req <= 1'b0;
                brx <= sd_rx;
                bdone <= 1'b1;
            end
        end
    end

    // ---------------- transfer FSM ----------------
    always @(posedge clk or negedge reset_n) begin
        if (!reset_n) begin
            state <= S_PWRUP;
            after <= S_READY;
            cidx <= 3'd0;
            bcnt <= 10'd0;
            init_step <= 4'd0;
            r1 <= 8'hFF;
            rd4 <= 2'd0;
            blk_mode <= 1'b0;
            wr <= 1'b0;
            retry <= 16'd0;
            in_init <= 1'b1;
            sd_cs <= 1'b0;
            sd_slow <= 1'b1;
            busy <= 1'b0;
            done <= 1'b0;
            err <= 1'b0;
            bgo <= 1'b0;
            btx <= 8'hFF;
            buf_addr <= 10'd0;
            buf_din <= 8'h00;
            buf_we <= 1'b0;
            cmd_buf[0] <= 8'h00; cmd_buf[1] <= 8'h00; cmd_buf[2] <= 8'h00;
            cmd_buf[3] <= 8'h00; cmd_buf[4] <= 8'h00; cmd_buf[5] <= 8'hFF;
        end else begin
            done <= 1'b0;
            bgo <= 1'b0;
            buf_we <= 1'b0;

            case (state)
            S_PWRUP: begin
                sd_cs <= 1'b0; sd_slow <= 1'b1;
                bcnt <= 10'd0;
                state <= S_PWRUP_W;
            end
            S_PWRUP_W: begin
                if (bdone) begin
                    bcnt <= bcnt + 10'd1;
                    if (bcnt == 10'd9) begin
                        init_step <= 4'd0;
                        state <= S_SETUP;
                    end
                end else if (!bbusy) begin
                    btx <= 8'hFF; bgo <= 1'b1;
                end
            end

            // Load cmd_buf for the init step, then send it.
            S_SETUP: begin
                sd_cs <= 1'b1;
                sd_slow <= in_init;
                cidx <= 3'd0;
                case (init_step)
                4'd0: begin cmd_buf[0]<=8'h40; cmd_buf[1]<=8'h00;
                            cmd_buf[2]<=8'h00; cmd_buf[3]<=8'h00;
                            cmd_buf[4]<=8'h00; cmd_buf[5]<=8'h95; end
                4'd1: begin cmd_buf[0]<=8'h48; cmd_buf[1]<=8'h00;
                            cmd_buf[2]<=8'h00; cmd_buf[3]<=8'h01;
                            cmd_buf[4]<=8'hAA; cmd_buf[5]<=8'h87; end
                4'd2: begin cmd_buf[0]<=8'h77; cmd_buf[1]<=8'h00;
                            cmd_buf[2]<=8'h00; cmd_buf[3]<=8'h00;
                            cmd_buf[4]<=8'h00; cmd_buf[5]<=8'hFF; end
                4'd3: begin cmd_buf[0]<=8'h69; cmd_buf[1]<=8'h40;
                            cmd_buf[2]<=8'h00; cmd_buf[3]<=8'h00;
                            cmd_buf[4]<=8'h00; cmd_buf[5]<=8'hFF; end
                default: begin cmd_buf[0]<=8'h7A; cmd_buf[1]<=8'h00;
                            cmd_buf[2]<=8'h00; cmd_buf[3]<=8'h00;
                            cmd_buf[4]<=8'h00; cmd_buf[5]<=8'hFF; end
                endcase
                after <= S_R1;
                state <= S_SEND;
            end

            S_SEND: begin
                if (cidx == 3'd6)
                    state <= after;
                else if (!bbusy && !bdone) begin
                    btx <= cmd_buf[cidx];
                    bgo <= 1'b1;
                    state <= S_SEND_W;
                end
            end
            S_SEND_W: begin
                if (bdone) begin
                    cidx <= cidx + 3'd1;
                    state <= S_SEND;
                end
            end

            // Poll until a non-0xFF response byte.
            S_R1: begin
                if (!bbusy && !bdone) begin
                    btx <= 8'hFF; bgo <= 1'b1; state <= S_R1_W;
                end
            end
            S_R1_W: begin
                if (bdone) begin
                    if (brx[7]) begin
                        if (retry == 16'hFFFF) begin
                            state <= S_FAIL;
                        end else begin
                            retry <= retry + 16'd1;
                            state <= S_R1;
                        end
                    end else begin
                        r1 <= brx;
                        if (!in_init)
                            state <= after;
                        else begin
                            retry <= 16'd0;
                            case (init_step)
                            4'd0: begin init_step <= 4'd1; state <= S_SETUP; end
                            4'd1: begin init_step <= 4'd2; after <= S_RD4;
                                        rd4 <= 2'd0; state <= S_RD4; end
                            4'd2: begin init_step <= 4'd3; state <= S_SETUP; end
                            4'd3: begin
                                if (brx[0]) begin
                                    if (retry == 16'hFFFF)
                                        state <= S_FAIL;
                                    else begin
                                        retry <= retry + 16'd1;
                                        init_step <= 4'd2;  // CMD55 again
                                        state <= S_SETUP;
                                    end
                                end else begin
                                    init_step <= 4'd4;
                                    state <= S_SETUP;
                                end
                            end
                            default: begin after <= S_RD4; rd4 <= 2'd0;
                                        state <= S_RD4; end
                            endcase
                        end
                    end
                end
            end

            // Four response bytes; the first is byte 0 of OCR/R7.
            S_RD4: begin
                if (!bbusy && !bdone) begin
                    btx <= 8'hFF; bgo <= 1'b1; state <= S_RD4_W;
                end
            end
            S_RD4_W: begin
                if (bdone) begin
                    if (rd4 == 2'd0)
                        blk_mode <= brx[6];     // CCS = OCR bit 30
                    if (rd4 == 2'd3) begin
                        rd4 <= 2'd0;
                        if (in_init) begin
                            if (init_step == 4'd1) begin
                                init_step <= 4'd2;
                                state <= S_SETUP;
                            end else begin
                                init_step <= 4'd5;
                                in_init <= 1'b0;
                                sd_cs <= 1'b0;
                                state <= S_READY;
                            end
                        end else
                            state <= after;
                    end else begin
                        rd4 <= rd4 + 2'd1;
                        state <= S_RD4;
                    end
                end
            end

            S_READY: begin
                sd_slow <= 1'b0;
                sd_cs <= 1'b0;
                if (cmd_start) begin
                    sd_cs <= 1'b1;
                    busy <= 1'b1;
                    done <= 1'b0;
                    err <= 1'b0;
                    wr <= (cmd == 6'd24);
                    bcnt <= 10'd0;
                    buf_addr <= 10'd0;
                    cidx <= 3'd0;
                    retry <= 16'd0;
                    sd_cs <= 1'b0;
                    cmd_buf[0] <= (cmd == 6'd24) ? 8'h58 : 8'h51;
                    if (blk_mode) begin
                        cmd_buf[1] <= lba[31:24];
                        cmd_buf[2] <= lba[23:16];
                        cmd_buf[3] <= lba[15:8];
                        cmd_buf[4] <= lba[7:0];
                    end else begin
                        cmd_buf[1] <= lba[22:15];
                        cmd_buf[2] <= lba[14:7];
                        cmd_buf[3] <= {lba[6:0], 1'b0};
                        cmd_buf[4] <= 8'h00;
                    end
                    cmd_buf[5] <= 8'hFF;
                    after <= S_TOKEN;
                    state <= S_SEND;
                end
            end

            S_TOKEN: begin
                if (r1 != 8'h00)
                    state <= S_FAIL;
                else if (wr) begin
                    if (!bbusy && !bdone) begin
                        btx <= 8'hFE; bgo <= 1'b1; state <= S_TOKW;
                    end
                end else if (!bbusy && !bdone) begin
                    btx <= 8'hFF; bgo <= 1'b1; state <= S_TOKEN_W;
                end
            end
            S_TOKW: begin
                if (bdone)
                    state <= S_XFER;
            end
            S_TOKEN_W: begin
                if (bdone) begin
                    if (brx == 8'hFE)
                        state <= S_XFER;
                    else if (brx != 8'hFF)
                        state <= S_FAIL;
                    else if (retry == 16'hFFFF)
                        state <= S_FAIL;
                    else begin
                        retry <= retry + 16'd1;
                        state <= S_TOKEN;
                    end
                end
            end

            S_XFER: begin
                if (bcnt == 10'd512) begin
                    bcnt <= 10'd0;
                    state <= S_CRC;
                end else if (wr) begin
                    buf_addr <= bcnt;
                    state <= S_XFER_P;
                end else if (!bbusy && !bdone) begin
                    buf_addr <= {1'b0, (bcnt[8:0] + rot[8:0]) & 9'h1FF};
                    btx <= 8'hFF; bgo <= 1'b1;
                    state <= S_XFER_W;
                end
            end
            S_XFER_P: begin
                btx <= buf_dout;
                bgo <= 1'b1;
                state <= S_XFER_W;
            end
            S_XFER_W: begin
                if (bdone) begin
                    if (!wr) begin
                        buf_din <= brx;
                        state <= S_STORE;
                    end else begin
                        bcnt <= bcnt + 10'd1;
                        state <= S_XFER;
                    end
                end
            end
            S_STORE: begin
                buf_we <= 1'b1;
                bcnt <= bcnt + 10'd1;
                state <= S_XFER;
            end

            S_CRC: begin
                if (bcnt == 10'd2) begin
                    if (wr) begin
                        bcnt <= 10'd0;
                        state <= S_RESP;
                    end else
                        state <= S_FIN;
                end else if (!bbusy && !bdone) begin
                    btx <= 8'hFF; bgo <= 1'b1; state <= S_CRC_W;
                end
            end
            S_CRC_W: begin
                if (bdone) begin
                    bcnt <= bcnt + 10'd1;
                    state <= S_CRC;
                end
            end

            S_RESP: begin
                if (!bbusy && !bdone) begin
                    btx <= 8'hFF; bgo <= 1'b1; state <= S_RESP_W;
                end
            end
            S_RESP_W: begin
                if (bdone) begin
                    if ((brx & 8'h1F) == 8'h05) begin
                        retry <= 16'd0;
                        state <= S_BUSY;
                    end else
                        state <= S_FAIL;
                end
            end

            S_BUSY: begin
                if (!bbusy && !bdone) begin
                    btx <= 8'hFF; bgo <= 1'b1; state <= S_BUSY_W;
                end
            end
            S_BUSY_W: begin
                if (bdone) begin
                    if (brx == 8'hFF || retry == 16'hFFFF)
                        state <= S_FIN;
                    else begin
                        retry <= retry + 16'd1;
                        state <= S_BUSY;
                    end
                end
            end

            S_FIN: begin
                busy <= 1'b0; done <= 1'b1; sd_cs <= 1'b0;
                state <= S_READY;
            end
            S_FAIL: begin
                busy <= 1'b0; err <= 1'b1; done <= 1'b1; sd_cs <= 1'b0;
                state <= S_READY;
            end

            default: state <= S_READY;
            endcase
        end
    end

endmodule

`default_nettype wire
