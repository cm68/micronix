// i2651.v - the SS1's 2651 USART front end.
//
// Registers (SS1 map): 0x7c data, 0x7d status, 0x7e mode, 0x7f command.
// Status: TxRDY 0x01, RxRDY 0x02, TxEMPTY 0x04.  Command: TXEN 0x01,
// RXEN 0x04.  The 2651 has no baud register; the backend (uart.v) runs
// at a fixed rate.
//
// TxRDY/RxRDY are the slave 8259's IR6/IR7 on the SS1.

`default_nettype none

module i2651 (
    input  wire        clk,
    input  wire        reset_n,

    input  wire        cs,
    input  wire [1:0]  addr,
    input  wire        rd_n,
    input  wire        wr_n,
    input  wire [7:0]  din,
    output reg  [7:0]  dout,

    // UART backend
    output reg         tx_stb,
    output reg  [7:0]  tx_data,
    input  wire        tx_busy,
    input  wire [7:0]  rx_data,
    input  wire        rx_valid,
    output reg         rx_ack,

    output wire        irq_tx,
    output wire        irq_rx
);

    reg [7:0] mode, cmd;
    reg       wr_d, rd_d;
    wire do_wr = cs && !wr_n && !wr_d;
    wire do_rd = cs && !rd_n && !rd_d;

    // status bits: TxRDY bit0, RxRDY bit1, TxEMPTY bit2
    wire [7:0] st = {5'b00000,
                     (tx_busy ? 1'b0 : 1'b1) & cmd[0],   // TxEMPTY (bit2)
                     rx_valid & cmd[2],                  // RxRDY  (bit1)
                     (tx_busy ? 1'b0 : 1'b1) & cmd[0]};  // TxRDY  (bit0)

    assign irq_tx = cmd[0] & ~tx_busy;
    assign irq_rx = cmd[2] & rx_valid;

    always @(posedge clk or negedge reset_n) begin
        if (!reset_n) begin
            mode <= 8'h00;
            cmd <= 8'h00;
            wr_d <= 1'b0;
            rd_d <= 1'b0;
            tx_stb <= 1'b0;
            tx_data <= 8'h00;
            rx_ack <= 1'b0;
            dout <= 8'hFF;
        end else begin
            tx_stb <= 1'b0;
            rx_ack <= 1'b0;
            wr_d <= (cs && !wr_n);
            rd_d <= (cs && !rd_n);

            if (do_wr) begin
                case (addr)
                2'd0: begin
                    tx_data <= din;
                    if (cmd[0])
                        tx_stb <= 1'b1;
                end
                2'd2: mode <= din;
                2'd3: cmd <= din;
                default: ;
                endcase
            end

            if (do_rd) begin
                case (addr)
                2'd0: begin
                    dout <= rx_data;
                    if (rx_valid)
                        rx_ack <= 1'b1;
                end
                2'd1: dout <= st;
                2'd2: dout <= mode;
                default: dout <= cmd;
                endcase
            end
        end
    end

endmodule

`default_nettype wire
