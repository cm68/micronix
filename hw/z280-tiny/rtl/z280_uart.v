// z280_uart.v - Z280 on-chip UART and C/T1 clock source
//
// The UART registers live in I/O page FEh at byte ports 10h, 12h, 14h,
// 16h and 18h.  C/T1 (the clock source for UART CS=1) is implemented at
// E8h/E9h (byte configuration and command/status) and EAh/EBh (word time
// constant and count-time) using the timer-mode down-counter that the
// monitor's z280con bring-up programs.
//
// UART register bits follow the Z280 manual:
//   Configuration (10h): BC[7:6] P[5] EO[4] CS[3] CR[2:1] LB[0]
//   Tx ctrl/stat (12h): EN[7] IE[6] 0[5] SB[4] BRK[3] FRC[2] VAL[1] BE[0]
//   Rx ctrl/stat (14h): EN[7] IE[6] 0[5] CA[4] FE[3] PE[2] OVE[1] ERR[0]
//   Rx data (16h), Tx data (18h)
//
// The serial pins are asynchronous to clk; the UART samples and shifts
// on the C/T1 output pulse, divided by CR (x1/x16/x32/x64).

`default_nettype none

module z280_uart (
    input  wire        clk,
    input  wire        reset_n,

    input  wire        reg_we,
    input  wire        reg_re,
    input  wire        reg_word,
    input  wire [7:0]  reg_addr,
    input  wire [15:0] reg_wdata,
    output reg  [15:0] reg_rdata,

    input  wire        uart_rx,
    output wire        uart_tx,
    output wire        irq_rx,
    output wire        irq_tx
);

    // ------------------------------------------------------------------
    // C/T1 timer (clock source for the UART when CS=1)
    // ------------------------------------------------------------------
    reg [7:0]  ct_cfg;
    reg        ct_en, ct_gt, ct_tr;
    reg        ct_cip, ct_cc, ct_cor;
    reg [15:0] ct_tc, ct_cnt;
    reg [1:0]  ct_div;
    reg        ct_pulse;
    reg        ct_running;

    // Timer mode counts the processor clock / 4.  The output pulse is
    // generated at terminal count.  In continuous mode (C/S=1) the
    // counter reloads immediately, giving one pulse every time-constant
    // count inputs (the monitor's 3 MHz / 10 = 300 kHz UART clock).
    always @(posedge clk or negedge reset_n) begin
        if (!reset_n) begin
            ct_cfg <= 8'h00;
            ct_en <= 1'b0;
            ct_gt <= 1'b0;
            ct_tr <= 1'b0;
            ct_cip <= 1'b0;
            ct_cc <= 1'b0;
            ct_cor <= 1'b0;
            ct_tc <= 16'h0000;
            ct_cnt <= 16'h0000;
            ct_div <= 2'd0;
            ct_pulse <= 1'b0;
            ct_running <= 1'b0;
        end else begin
            ct_pulse <= 1'b0;
            ct_div <= ct_div + 2'd1;

            if (ct_div == 2'd3) begin
                if (ct_running && ct_en && ct_gt && !ct_cfg[2]) begin
                    if (ct_cnt <= 16'd1) begin
                        ct_pulse <= 1'b1;
                        ct_cc <= 1'b1;
                        if (ct_cc)
                            ct_cor <= 1'b1;
                        if (ct_cfg[7] && (ct_tc != 16'd0)) begin
                            ct_cnt <= ct_tc;
                        end else begin
                            ct_cnt <= 16'd0;
                            ct_running <= 1'b0;
                            ct_cip <= 1'b0;
                        end
                    end else begin
                        ct_cnt <= ct_cnt - 16'd1;
                    end
                end
            end

            if (reg_we) begin
                if (!reg_word && (reg_addr == 8'he8)) begin
                    ct_cfg <= reg_wdata[7:0];
                    if (!ct_en)
                        ct_cnt <= ct_tc;
                end else if (!reg_word && (reg_addr == 8'he9)) begin
                    // Command/status: EN[7], GT[6], TR[5], read-as-1
                    // [4:3], CIP[2], CC[1], COR[0].
                    ct_cc <= reg_wdata[1];
                    ct_cor <= reg_wdata[0];
                    if (!reg_wdata[7]) begin
                        ct_running <= 1'b0;
                        ct_cip <= 1'b0;
                        ct_cnt <= ct_tc;
                    end
                    if (reg_wdata[7] && reg_wdata[5] && (!ct_tr || !ct_en)) begin
                        ct_cnt <= ct_tc;
                        ct_running <= 1'b1;
                        ct_cip <= 1'b1;
                    end
                    ct_en <= reg_wdata[7];
                    ct_gt <= reg_wdata[6];
                    ct_tr <= reg_wdata[5];
                end else if (reg_word && (reg_addr == 8'hea)) begin
                    ct_tc <= reg_wdata;
                    if (!ct_en)
                        ct_cnt <= reg_wdata;
                end
            end
        end
    end

    // ------------------------------------------------------------------
    // UART configuration and transmit/receive state
    // ------------------------------------------------------------------
    reg [7:0] uart_cfg;

    function [7:0] bit_mask;
        input [3:0] n;
        begin
            case (n)
            4'd5: bit_mask = 8'h1f;
            4'd6: bit_mask = 8'h3f;
            4'd7: bit_mask = 8'h7f;
            default: bit_mask = 8'hff;
            endcase
        end
    endfunction

    wire [3:0] uart_nbits = 4'd5 + {2'b00, uart_cfg[7:6]};
    wire       uart_parity = uart_cfg[5];
    wire       uart_even = uart_cfg[4];
    wire       uart_loopback = uart_cfg[0];
    wire [6:0] bit_period = (uart_cfg[2:1] == 2'b00) ? 7'd1 :
                            (uart_cfg[2:1] == 2'b01) ? 7'd16 :
                            (uart_cfg[2:1] == 2'b10) ? 7'd32 : 7'd64;

    always @(posedge clk or negedge reset_n) begin
        if (!reset_n) begin
            uart_cfg <= 8'h00;
        end else if (reg_we && !reg_word && (reg_addr == 8'h10)) begin
            uart_cfg <= reg_wdata[7:0];
        end
    end

    // ------------------------------------------------------------------
    // Transmitter
    // ------------------------------------------------------------------
    reg        tx_en, tx_ie, tx_sb, tx_brk, tx_frc, tx_val;
    reg        tx_hold_valid;
    reg [7:0]  tx_data_hold;
    reg [7:0]  tx_shift;
    reg        tx_parity_bit;
    reg [3:0]  tx_bits_left;
    reg [2:0]  tx_state;
    reg [6:0]  tx_div;
    reg [3:0]  tx_frc_left;
    reg        tx_out;

    localparam [2:0] TX_IDLE = 3'd0, TX_START = 3'd1, TX_DATA = 3'd2,
                     TX_PAR = 3'd3, TX_STOP = 3'd4, TX_FRC = 3'd5;

    wire tx_tick = ct_pulse && (tx_div >= (bit_period - 7'd1));
    wire [7:0] tx_masked = tx_data_hold & bit_mask(uart_nbits);
    wire tx_par_calc = (^tx_masked) ^ (uart_even ? 1'b0 : 1'b1);
    wire tx_serial_int = tx_brk ? 1'b0 :
                         (tx_state == TX_IDLE) ? 1'b1 : tx_out;

    assign uart_tx = tx_serial_int;

    always @(posedge clk or negedge reset_n) begin
        if (!reset_n) begin
            tx_en <= 1'b0;
            tx_ie <= 1'b0;
            tx_sb <= 1'b0;
            tx_brk <= 1'b0;
            tx_frc <= 1'b0;
            tx_val <= 1'b0;
            tx_hold_valid <= 1'b0;
            tx_data_hold <= 8'h00;
            tx_shift <= 8'h00;
            tx_parity_bit <= 1'b0;
            tx_bits_left <= 4'd0;
            tx_state <= TX_IDLE;
            tx_div <= 7'd0;
            tx_frc_left <= 4'd0;
            tx_out <= 1'b1;
        end else begin
            if (ct_pulse) begin
                if (tx_div >= (bit_period - 7'd1))
                    tx_div <= 7'd0;
                else
                    tx_div <= tx_div + 7'd1;
            end

            if (reg_we && !reg_word && (reg_addr == 8'h12)) begin
                tx_en <= reg_wdata[7];
                tx_ie <= reg_wdata[6];
                tx_sb <= reg_wdata[4];
                tx_brk <= reg_wdata[3];
                tx_frc <= reg_wdata[2];
                tx_val <= reg_wdata[1];
            end else if (reg_we && !reg_word && (reg_addr == 8'h18)) begin
                tx_data_hold <= reg_wdata[7:0];
                tx_hold_valid <= 1'b1;
            end

            if (tx_tick) begin
                case (tx_state)
                TX_IDLE: begin
                    tx_out <= 1'b1;
                    if (tx_en && tx_hold_valid) begin
                        tx_hold_valid <= 1'b0;
                        if (tx_frc) begin
                            // FRC: hold VAL/break for the character time
                            // (start + data + parity + stop bits).
                            tx_frc_left <= 4'd1 + uart_nbits +
                                           (uart_parity ? 4'd1 : 4'd0) +
                                           (tx_sb ? 4'd2 : 4'd1);
                            tx_out <= tx_val;
                            tx_state <= TX_FRC;
                        end else begin
                            tx_shift <= tx_masked;
                            tx_parity_bit <= tx_par_calc;
                            tx_bits_left <= uart_nbits;
                            tx_out <= 1'b0;             // start bit
                            tx_state <= TX_START;
                        end
                    end
                end
                TX_START: begin
                    tx_out <= tx_shift[0];
                    tx_shift <= {1'b0, tx_shift[7:1]};
                    tx_bits_left <= tx_bits_left - 4'd1;
                    tx_state <= TX_DATA;
                end
                TX_DATA: begin
                    if (tx_bits_left != 4'd0) begin
                        tx_out <= tx_shift[0];
                        tx_shift <= {1'b0, tx_shift[7:1]};
                        tx_bits_left <= tx_bits_left - 4'd1;
                    end else if (uart_parity) begin
                        tx_out <= tx_parity_bit;
                        tx_state <= TX_PAR;
                    end else begin
                        tx_out <= 1'b1;
                        tx_state <= TX_STOP;
                        tx_bits_left <= tx_sb ? 4'd2 : 4'd1;
                    end
                end
                TX_PAR: begin
                    tx_out <= 1'b1;
                    tx_state <= TX_STOP;
                    tx_bits_left <= tx_sb ? 4'd2 : 4'd1;
                end
                TX_STOP: begin
                    if (tx_bits_left > 4'd1) begin
                        tx_bits_left <= tx_bits_left - 4'd1;
                    end else begin
                        tx_out <= 1'b1;
                        tx_state <= TX_IDLE;
                    end
                end
                TX_FRC: begin
                    if (tx_frc_left > 4'd1) begin
                        tx_frc_left <= tx_frc_left - 4'd1;
                    end else begin
                        tx_out <= 1'b1;
                        tx_state <= TX_IDLE;
                    end
                end
                default: tx_state <= TX_IDLE;
                endcase
            end
        end
    end

    assign irq_tx = tx_en && tx_ie && !tx_hold_valid;

    // ------------------------------------------------------------------
    // Receiver
    // ------------------------------------------------------------------
    reg        rx_en, rx_ie;
    reg [7:0]  rx_data;
    reg        rx_ca, rx_fe, rx_pe, rx_ove;
    reg [2:0]  rx_state;
    reg [6:0]  rx_phase;
    reg [3:0]  rx_bits;
    reg [7:0]  rx_shift;
    reg        rx_par_bit;
    reg        rx_s1, rx_s2;

    localparam [2:0] RX_IDLE = 3'd0, RX_START = 3'd1, RX_DATA = 3'd2,
                     RX_PAR = 3'd3, RX_STOP = 3'd4;

    wire rx_err = rx_fe | rx_pe | rx_ove;
    wire rx_line = uart_loopback ? tx_serial_int : rx_s2;
    wire [7:0] rx_mask = bit_mask(uart_nbits);
    wire [7:0] rx_char = (uart_nbits == 4'd8) ? rx_shift :
        ((rx_shift & rx_mask) |
         (uart_parity ? ({7'b0, rx_par_bit} << uart_nbits) : 8'h00) |
         (8'hff << (uart_nbits + (uart_parity ? 4'd1 : 4'd0))));
    wire rx_par_expected = (^ (rx_shift & rx_mask)) ^
                           (uart_even ? 1'b0 : 1'b1);

    always @(posedge clk or negedge reset_n) begin
        if (!reset_n) begin
            rx_s1 <= 1'b1;
            rx_s2 <= 1'b1;
        end else begin
            rx_s1 <= uart_rx;
            rx_s2 <= rx_s1;
        end
    end

    always @(posedge clk or negedge reset_n) begin
        if (!reset_n) begin
            rx_en <= 1'b0;
            rx_ie <= 1'b0;
            rx_data <= 8'h00;
            rx_ca <= 1'b0;
            rx_fe <= 1'b0;
            rx_pe <= 1'b0;
            rx_ove <= 1'b0;
            rx_state <= RX_IDLE;
            rx_phase <= 7'd0;
            rx_bits <= 4'd0;
            rx_shift <= 8'h00;
            rx_par_bit <= 1'b0;
        end else begin
            if (reg_we && !reg_word && (reg_addr == 8'h14)) begin
                rx_en <= reg_wdata[7];
                rx_ie <= reg_wdata[6];
                // PE/OVE are software-clearable latches.
                rx_pe <= reg_wdata[2];
                rx_ove <= reg_wdata[1];
            end
            if (reg_re && !reg_word && (reg_addr == 8'h16)) begin
                rx_ca <= 1'b0;
            end

            if (ct_pulse) begin
                case (rx_state)
                RX_IDLE: begin
                    if (rx_en && !rx_line) begin
                        rx_state <= RX_START;
                        rx_phase <= 7'd0;
                    end
                end
                RX_START: begin
                    if (rx_phase + 7'd1 >= (bit_period >> 1)) begin
                        rx_phase <= 7'd0;
                        if (!rx_line) begin
                            rx_state <= RX_DATA;
                            rx_bits <= 4'd0;
                            rx_shift <= 8'h00;
                        end else begin
                            rx_state <= RX_IDLE;
                        end
                    end else begin
                        rx_phase <= rx_phase + 7'd1;
                    end
                end
                RX_DATA: begin
                    if (rx_phase + 7'd1 >= bit_period) begin
                        rx_phase <= 7'd0;
                        rx_shift[rx_bits] <= rx_line;
                        if (rx_bits + 4'd1 >= uart_nbits) begin
                            rx_bits <= 4'd0;
                            rx_state <= uart_parity ? RX_PAR : RX_STOP;
                        end else begin
                            rx_bits <= rx_bits + 4'd1;
                        end
                    end else begin
                        rx_phase <= rx_phase + 7'd1;
                    end
                end
                RX_PAR: begin
                    if (rx_phase + 7'd1 >= bit_period) begin
                        rx_phase <= 7'd0;
                        rx_par_bit <= rx_line;
                        if (rx_line != rx_par_expected)
                            rx_pe <= 1'b1;
                        rx_state <= RX_STOP;
                    end else begin
                        rx_phase <= rx_phase + 7'd1;
                    end
                end
                RX_STOP: begin
                    if (rx_phase + 7'd1 >= bit_period) begin
                        rx_phase <= 7'd0;
                        rx_fe <= ~rx_line;
                        if (rx_ca)
                            rx_ove <= 1'b1;
                        rx_data <= rx_char;
                        rx_ca <= 1'b1;
                        rx_state <= RX_IDLE;
                    end else begin
                        rx_phase <= rx_phase + 7'd1;
                    end
                end
                default: rx_state <= RX_IDLE;
                endcase
            end
        end
    end

    assign irq_rx = rx_en && rx_ie && (rx_ca || rx_err);

    // ------------------------------------------------------------------
    // Register read mux
    // ------------------------------------------------------------------
    always @* begin
        reg_rdata = 16'h0000;
        if (reg_word && (reg_addr == 8'hea)) begin
            reg_rdata = ct_tc;
        end else if (reg_word && (reg_addr == 8'heb)) begin
            reg_rdata = ct_cnt;
        end else begin
            case (reg_addr)
            8'h10: reg_rdata = {8'h00, uart_cfg};
            8'h12: reg_rdata = {8'h00, tx_en, tx_ie, 1'b0, tx_sb,
                                 tx_brk, tx_frc, tx_val, !tx_hold_valid};
            8'h14: reg_rdata = {8'h00, rx_en, rx_ie, 1'b0, rx_ca,
                                 rx_fe, rx_pe, rx_ove, rx_err};
            8'h16: reg_rdata = {8'h00, rx_data};
            8'h18: reg_rdata = {8'h00, tx_data_hold};
            8'he8: reg_rdata = {8'h00, ct_cfg};
            8'he9: reg_rdata = {8'h00, ct_en, ct_gt, ct_tr,
                                 1'b1, 1'b1, ct_cip, ct_cc, ct_cor};
            default: reg_rdata = 16'h0000;
            endcase
        end
    end

endmodule

`default_nettype wire
