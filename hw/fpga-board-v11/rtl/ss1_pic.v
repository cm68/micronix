// ss1_pic.v - the CompuPro SS1's two CAS-cascaded 8259s.
//
// Master at 0x70/0x71, slave at 0x72/0x73.  Master IR0-6 are the S-100
// VI0-VI6; master IR7 is the slave's INT (the cascade).  Slave IR0 is
// VI7, IR1 the 8253 heartbeat, IR6/IR7 the 2651 transmitter/receiver.
//
// The vectoring follows the CAS pair: when the master acknowledges IR7
// the slave supplies the byte (and skips the first INTA).

`default_nettype none

module ss1_pic (
    input  wire        clk,
    input  wire        reset_n,

    input  wire        cs,          // 0x70-0x73
    input  wire [1:0]  addr,        // A1 selects the chip, A0 the register
    input  wire        rd_n,
    input  wire        wr_n,
    input  wire [7:0]  din,
    output wire [7:0]  dout,

    input  wire [7:0]  vi,
    input  wire        timer_irq,
    input  wire        uart_tx_irq,
    input  wire        uart_rx_irq,

    input  wire        inta,
    output wire        int_req,
    output wire [7:0]  inta_byte,
    output wire [7:0]  vec_low_o, vec_high_o
);

    wire master_cs = cs && !addr[1];
    wire slave_cs  = cs &&  addr[1];

    wire        master_int, slave_int;
    wire [7:0]  master_dout, slave_dout;
    wire [7:0]  master_byte, slave_byte;
    wire [3:0]  master_svc, slave_svc;
    wire [7:0]  slave_icw2;
    wire [1:0]  master_ista;
    wire [7:0]  master_vec_low, master_vec_high;
    wire [7:0]  slave_vec_low, slave_vec_high;

    // master IR0-6 = VI0-6, IR7 = cascade
    wire [7:0] master_ir = {slave_int, vi[6:0]};

    // slave IR0 = VI7, IR1 = 8253, IR6 = uart tx, IR7 = uart rx
    wire [7:0] slave_ir = {uart_rx_irq, uart_tx_irq, 1'b0, 1'b0,
                           1'b0, timer_irq, 1'b0, vi[7]};

    wire delegate = (master_svc == 4'd7) && (slave_icw2 != 8'h00);
    reg  delegate_l;
    wire dsel = (master_ista == 2'd0) ? delegate : delegate_l;

    always @(posedge clk or negedge reset_n) begin
        if (!reset_n)
            delegate_l <= 1'b0;
        else if (master_ista == 2'd0)
            delegate_l <= delegate;
    end

    i8259 master (
        .clk(clk), .reset_n(reset_n),
        .cs(master_cs), .a0(addr[0]), .rd_n(rd_n), .wr_n(wr_n),
        .din(din), .dout(master_dout),
        .ir(master_ir),
        .int_req(master_int),
        .inta(inta), .skip(dsel),
        .inta_byte(master_byte),
        .service_level(master_svc),
        .icw2_o(),
        .inta_state_o(master_ista),
        .vec_low_o(master_vec_low), .vec_high_o(master_vec_high)
    );

    i8259 slave (
        .clk(clk), .reset_n(reset_n),
        .cs(slave_cs), .a0(addr[0]), .rd_n(rd_n), .wr_n(wr_n),
        .din(din), .dout(slave_dout),
        .ir(slave_ir),
        .int_req(slave_int),
        .inta(inta && dsel), .skip(dsel),
        .inta_byte(slave_byte),
        .service_level(slave_svc),
        .icw2_o(slave_icw2),
        .inta_state_o(),
        .vec_low_o(slave_vec_low), .vec_high_o(slave_vec_high)
    );

    assign dout = slave_cs ? slave_dout : master_dout;
    assign int_req = master_int;
    assign inta_byte = dsel ? slave_byte : master_byte;
    assign vec_low_o  = dsel ? slave_vec_low  : master_vec_low;
    assign vec_high_o = dsel ? slave_vec_high : master_vec_high;

endmodule

`default_nettype wire
