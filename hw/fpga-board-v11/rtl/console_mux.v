// console_mux.v - one FT231X UART shared by the MultIO 8250 and the SS1
// 2651.  Only one model is active at a time (mon447 uses the 8250, the
// kernel's SS1 profile uses the 2651), so the transmit requests are ORed
// and the received byte is broadcast; the active model acks it.

`default_nettype none

module console_mux (
    input  wire        tx_stb_a,
    input  wire [7:0]  tx_data_a,
    output wire        tx_busy_a,
    output wire [7:0]  rx_data_a,
    output wire        rx_valid_a,
    input  wire        rx_ack_a,

    input  wire        tx_stb_b,
    input  wire [7:0]  tx_data_b,
    output wire        tx_busy_b,
    output wire [7:0]  rx_data_b,
    output wire        rx_valid_b,
    input  wire        rx_ack_b,

    output wire        tx_stb,
    output wire [7:0]  tx_data,
    input  wire        tx_busy,
    input  wire [7:0]  rx_data,
    input  wire        rx_valid,
    output wire        rx_ack
);

    assign tx_stb  = tx_stb_a | tx_stb_b;
    assign tx_data = tx_stb_a ? tx_data_a : tx_data_b;
    assign tx_busy_a = tx_busy;
    assign tx_busy_b = tx_busy;
    assign rx_data_a = rx_data;
    assign rx_data_b = rx_data;
    assign rx_valid_a = rx_valid;
    assign rx_valid_b = rx_valid;
    assign rx_ack = rx_ack_a | rx_ack_b;

endmodule

`default_nettype wire
