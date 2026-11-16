// v11_top.v - the S100Computers FPGA Board V1.1a as a Micronix MPZ80.
//
// One board: the T80 + MPZ80 sequencer, 1 MB of local SRAM in the
// prototype area, the 2 KB monitor ROM, the Wunderbus/MultIO interrupt
// pair and console UART (what mon447 speaks), the CompuPro SS1 device
// set (so the kernel's SS1 probe also attaches), the HDCA backed by the
// microSD, and the S-100 bus master.
//
// Pin names are the V1.1a board nets; the ball for each is in v11.qsf.
// Clocks: PLL c0 = 4 MHz CPU (the S-100 PHI via F_FPGA_PHI), c1 = 2 MHz
// for the 8253.  S-100 CLOCK (pin 49) is the board's 2 MHz can.

`default_nettype none

module v11_top (
    input  wire        CLK_50,
    input  wire        F_BOARD_RESET_n,

    inout  wire [23:0] F_A,
    inout  wire [7:0]  F_DO,
    inout  wire [7:0]  F_DI,

    inout  wire        F_pSYNC,
    inout  wire        F_pSTVAL_n,
    inout  wire        F_pWR_n,
    inout  wire        F_pDBIN,
    inout  wire        F_sMEMR,
    inout  wire        F_sWO_n,
    inout  wire        F_sINP,
    inout  wire        F_sOUT,
    inout  wire        F_sM1,
    inout  wire        F_sHLTA,
    inout  wire        F_MWRT,

    output wire        PHLDA_n,

    input  wire        F_XRDY,
    input  wire        F_RDY,
    input  wire        F_INT_n,
    input  wire        F_HOLD_n,
    input  wire        F_pHLDA,
    input  wire        F_S100_PHI,
    input  wire        F_TMAx,
    input  wire        F_SIXTN_n,
    input  wire        F_DIRECTION,

    output wire        F_ADD_OE_n,
    output wire        F_BUS_CTL_OE_n,
    output wire        F_BUS_STATUS_OE_n,
    output wire        F_DATA_HIGH_OE_n,
    output wire        F_DATA_HIGH_DIR,
    output wire        F_DATA_LOW_OE_n,
    output wire        F_DATA_LOW_DIR,
    output wire        F_DIRECTION_SET,
    output wire        F_FPGA_MASTER_OE_n,
    output wire        F_FPGA_PHI,

    output wire [7:0]  P15,
    output wire [7:0]  P16,
    output wire [2:0]  P11_HA,
    output wire        P11_OE_n,
    output wire        P5_WE_n,
    output wire        P5_CE0_n,
    output wire        P5_CE1_n,
    output wire        P15_OE_n,
    output wire        P16_OE_n,
    output wire        P17_OE_n,
    output wire        P12_OE_n,
    output wire        P65_OE_n,
    output wire        P19_OE_n,
    output wire        P19_DIR,
    inout  wire [7:0]  P19_D,

    input  wire        UART_RX,
    output wire        UART_TX,

    output wire        SD_CLK,
    output wire        SD_MOSI,
    input  wire        SD_MISO,
    output wire        SD_CS_n,
    output wire        RTC_CS_n,

    input  wire [7:0]  VI,
    input  wire [3:0]  SW
);

    // ---------------------------------------------------------------
    // declarations
    // ---------------------------------------------------------------
    wire clk4, clk2, c10, c25;
    reg [4:0] rstcnt;
    wire reset_n;

    reg t2;
    wire tick2m;
    reg [20:0] hz;
    reg tick1s;

    wire [15:0] cpu_a;
    wire [7:0]  seq_di, cpu_di, cpu_do, seq_do;
    wire m1_n, mreq_n, iorq_n, rd_n, wr_n, rfsh_n, halt_n, busak_n;
    wire cpu_wait_n;
    wire t80_int_n, t80_nmi_n;

    wire [9:0]  ram_addr;
    wire        ram_we;
    wire [7:0]  ram_dout, ram_q;
    wire [10:0] rom_addr;
    wire [7:0]  rom_q;
    wire [23:0] phys_addr;
    wire        local_sel, trap_win;
    wire        bus_enable, bus_read, bus_write, bus_iorq, bus_m1, bus_inta;
    wire [7:0]  bus_do;

    wire        io_sel;
    wire [7:0]  io_q;
    wire        mem_sel;
    wire [7:0]  sram_q;
    wire        mio_inta;
    wire [7:0]  switches;
    wire        int_n, int_req, use_ss1;
    wire        im0_read_sel, im0_write_sel, im0_extra;
    wire [7:0]  im0_read_byte, im0_write_byte;
    wire [7:0]  int_byte, vec_low, vec_high;
    wire        s100_cycle, ready, timeout;
    wire        dma_mode, dma_rd, dma_wr, dma_sel, dir_ok;
    wire [7:0]  sram_dma_q;
    reg  [3:0]  wcnt;
    reg         psync_done;

    // Wunderbus
    wire [1:0]  mio_group;
    wire        mio_pic_sel, mio_int_req;
    wire [7:0]  mio_pic_dout, mio_inta_byte, mio_vec_low, mio_vec_high;
    wire        uart1_cs, upd_cs, mio_sw_cs;
    wire [7:0]  uart1_dout, upd_dout;
    wire        uart1_int, upd_int;
    wire [7:0]  uart1_tx_data, uart1_rx_data;
    wire        uart1_tx_stb, uart1_tx_busy, uart1_rx_valid, uart1_rx_ack;
    wire [7:0]  cal_sec, cal_min, cal_hour, cal_day;
    wire [3:0]  cal_month;
    wire [2:0]  cal_wday;
    wire [7:0]  wr_sec, wr_min, wr_hour, wr_day;
    wire [3:0]  wr_month;
    wire [2:0]  wr_wday;
    wire        cal_set;

    // SS1
    wire        ss1_pic_cs, ss1_tmr_cs, ss1_rtc_cs, ss1_uart_cs;
    wire [7:0]  ss1_pic_dout, ss1_tmr_dout, ss1_rtc_dout, ss1_uart_dout;
    wire        ss1_int_req, ss1_timer, ss1_uart_tx_irq, ss1_uart_rx_irq;
    wire [7:0]  ss1_inta_byte, ss1_vec_low, ss1_vec_high;
    wire        ss1_tx_stb, ss1_tx_busy, ss1_rx_valid, ss1_rx_ack;
    wire [7:0]  ss1_tx_data, ss1_rx_data;

    // HDCA / SD
    wire        hdca_cs, hdca_int, hdca_int_op, hdca_int_seek;
    wire [7:0]  hdca_dout;
    wire        hdca_sd_start;
    wire [5:0]  hdca_sd_cmd;
    wire [31:0] hdca_sd_lba;
    wire [9:0]  hdca_buf_addr, sd_rot;
    wire [7:0]  hdca_buf_din;
    wire        hdca_buf_we;
    wire [7:0]  hdca_buf_dout;
    wire [9:0]  sd_buf_addr;
    wire [7:0]  sd_buf_din, sd_buf_dout;
    wire        sd_buf_we;
    wire        sd_done50, sd_err50, sd_busy50;
    wire        hdca_sd_done_s;

    reg         sd_start_l;
    reg  [5:0]  sd_cmd_l;
    reg  [31:0] sd_lba_l;
    reg         sd_done_t50;
    reg         sd_done_s1, sd_done_s2, sd_done_s3;

    // SPI
    wire        spi_rtc_req, spi_rtc_done, spi_sd_req, spi_sd_done;
    wire        spi_sd_slow, spi_sd_cs;
    wire [15:0] spi_rtc_tx, spi_rtc_rx;
    wire [7:0]  spi_sd_tx, spi_sd_rx;
    wire        spi_sclk, spi_mosi;
    wire        rtc_enable, rtc_busy;
    wire [15:0] rtc_tx, rtc_rx_lat;
    reg         rtc_req_l, rtc_done_t50;
    reg         rtc_done_s1, rtc_done_s2, rtc_done_s3;
    reg  [15:0] rtc_rx_q;
    wire        spi_rtc_done_s;

    // console
    wire        uart_tx_stb, uart_tx_busy, uart_rx_valid, uart_rx_ack;
    wire [7:0]  uart_tx_data, uart_rx_data;

    // ---------------------------------------------------------------
    // clocks and reset
    // ---------------------------------------------------------------
    PLL01_50 pll (
        .inclk0(CLK_50),
        .c0(clk4), .c1(clk2), .c2(c10), .c3(c25));

    always @(posedge clk4) begin
        if (!F_BOARD_RESET_n)
            rstcnt <= 5'h1F;
        else if (rstcnt != 5'h00)
            rstcnt <= rstcnt - 5'd1;
    end
    assign reset_n = (rstcnt == 5'h00);

    always @(posedge clk4)
        t2 <= ~t2;
    assign tick2m = t2;

    always @(posedge clk4) begin
        if (tick2m) begin
            if (hz == 21'd1999999) begin
                hz <= 21'd0;
                tick1s <= 1'b1;
            end else begin
                hz <= hz + 21'd1;
                tick1s <= 1'b0;
            end
        end else
            tick1s <= 1'b0;
    end

    // ---------------------------------------------------------------
    // CPU and sequencer
    // ---------------------------------------------------------------
    assign mem_sel = bus_enable && !bus_iorq && (phys_addr[23:20] == 4'h0);
    assign mio_inta = (m1_n == 1'b0) && (iorq_n == 1'b0) && (rfsh_n == 1'b1);

    t80_wrap cpu (
        .reset_n(reset_n), .clk(clk4), .wait_n(cpu_wait_n),
        .int_n(t80_int_n), .nmi_n(t80_nmi_n),
        .busrq_n(F_HOLD_n),
        .m1_n(m1_n), .mreq_n(mreq_n), .iorq_n(iorq_n), .rd_n(rd_n),
        .wr_n(wr_n), .rfsh_n(rfsh_n), .halt_n(halt_n), .busak_n(busak_n),
        .a(cpu_a), .di(cpu_di), .do(cpu_do));

    mpz80_seq seq (
        .clk(clk4), .reset_n(reset_n),
        .a(cpu_a), .cpu_do(cpu_do),
        .m1_n(m1_n), .mreq_n(mreq_n), .iorq_n(iorq_n),
        .rd_n(rd_n), .wr_n(wr_n), .rfsh_n(rfsh_n),
        .cpu_di(seq_di),
        .ram_q(ram_q), .ram_addr(ram_addr), .ram_we(ram_we),
        .ram_dout(ram_dout),
        .rom_q(rom_q), .rom_addr(rom_addr),
        .ext_sel(1'b0), .ext_q(8'hFF),
        .mio_sel(io_sel), .mio_q(io_q),
        .s100_di(mem_sel ? sram_q : F_DI),
        .phys_addr(phys_addr), .local_sel(local_sel), .trap_win(trap_win),
        .bus_enable(bus_enable), .bus_read(bus_read), .bus_write(bus_write),
        .bus_iorq(bus_iorq), .bus_m1(bus_m1), .bus_inta(bus_inta),
        .bus_do(bus_do),
        .int_n(int_n), .switches(switches),
        .t80_int_n(t80_int_n), .t80_nmi_n(t80_nmi_n));

    ram1k u_local (
        .address(ram_addr), .clock(clk4), .data(ram_dout),
        .wren(ram_we), .q(ram_q));

    rom2k_v11 u_rom (
        .address(rom_addr), .clock(clk4), .data(8'h00),
        .wren(1'b0), .q(rom_q));

    // register = ~switches.  The top five register bits are forced to
    // 0 (switches[7:3] = 1) so mon447's tstsw always selects boothd;
    // SW1-SW3 land in the low bits for the future.
    assign switches = {5'b11111, ~SW[2], ~SW[1], ~SW[0]};

    // ---------------------------------------------------------------
    // local 1 MB SRAM
    // ---------------------------------------------------------------
    v11_mem u_mem (
        .clk(clk4), .reset_n(reset_n),
        .mem_sel(mem_sel), .addr(phys_addr[19:0]),
        .read(bus_read), .write(bus_write),
        .din(cpu_do), .dout(sram_q),
        .dma_sel(dma_sel), .dma_addr(F_A[19:0]), .dma_read(dma_rd),
        .dma_write(dma_wr), .dma_din(F_DO), .dma_dout(sram_dma_q),
        .sram_a({P11_HA, P16, P15}),
        .sram_oe_n(P11_OE_n), .sram_we_n(P5_WE_n),
        .sram_ce0_n(P5_CE0_n), .sram_ce1_n(P5_CE1_n),
        .p19_dir(P19_DIR), .sram_d(P19_D));

    assign P15_OE_n = 1'b0;
    assign P16_OE_n = 1'b0;
    assign P17_OE_n = 1'b1;     // U22 shares the /WE and /CE balls
    assign P12_OE_n = 1'b0;     // VI inputs through U32
    assign P65_OE_n = 1'b1;     // U13 shares the P19/P17 balls
    assign P19_OE_n = 1'b0;

    // ---------------------------------------------------------------
    // S-100 bus master
    // ---------------------------------------------------------------
    assign s100_cycle = bus_enable && !mem_sel;
    assign ready = F_XRDY | F_RDY;

    always @(posedge clk4) begin
        if (!reset_n)
            wcnt <= 4'd0;
        else if (!s100_cycle || ready)
            wcnt <= 4'd0;
        else if (wcnt != 4'hF)
            wcnt <= wcnt + 4'd1;
    end
    assign timeout = (wcnt == 4'hF);

    assign cpu_wait_n = (local_sel || trap_win || mem_sel || !bus_enable)
                        ? 1'b1 : (ready || timeout);

    always @(posedge clk4) begin
        if (!reset_n)
            psync_done <= 1'b0;
        else if (!s100_cycle)
            psync_done <= 1'b0;
        else if (!psync_done)
            psync_done <= 1'b1;
    end

    // ---------------------------------------------------------------
    // HOLD/HLDA and the DMA slave
    // ---------------------------------------------------------------
    // The T80 grants BUSAK (busak_n low) after F_HOLD_n is pulled low by
    // a DMA card.  The FPGA then drives pHLDA* and the board's
    // /DIRECTION to slave (P21 2-4), tri-states its master signals, and
    // serves the card's memory cycles from the local SRAM.  Everything
    // follows busak_n, so the grant and the direction change together.
    assign PHLDA_n      = busak_n;
    assign F_DIRECTION_SET = busak_n;          // 1 master, 0 slave
    assign dma_mode     = (busak_n == 1'b0);
    assign dir_ok       = (F_DIRECTION == F_DIRECTION_SET);

    wire dma_rd_i = (F_pDBIN == 1'b1) && (F_pWR_n == 1'b1);
    wire dma_wr_i = (F_pWR_n == 1'b0);
    assign dma_rd = dma_mode && dir_ok && dma_rd_i && (F_A[23:20] == 4'h0);
    assign dma_wr = dma_mode && dir_ok && dma_wr_i && (F_A[23:20] == 4'h0);
    assign dma_sel = dma_rd || dma_wr;

    // Master outputs: driven except while the DMA master owns the bus.
    assign F_pSYNC    = dma_mode ? 1'bz : (s100_cycle && !psync_done);
    assign F_pSTVAL_n = dma_mode ? 1'bz : !s100_cycle;
    assign F_pDBIN    = dma_mode ? 1'bz : bus_read;
    assign F_pWR_n    = dma_mode ? 1'bz : !bus_write;
    assign F_sMEMR    = dma_mode ? 1'bz : (s100_cycle && !mreq_n && !rd_n && !bus_inta);
    assign F_sWO_n    = dma_mode ? 1'bz : !(s100_cycle && !mreq_n && !wr_n);
    assign F_sINP     = dma_mode ? 1'bz : (s100_cycle && !iorq_n && !rd_n && !bus_inta);
    assign F_sOUT     = dma_mode ? 1'bz : (s100_cycle && !iorq_n && !wr_n);
    assign F_sM1      = dma_mode ? 1'bz : bus_m1;
    assign F_sHLTA    = dma_mode ? 1'bz : !halt_n;
    assign F_MWRT     = dma_mode ? 1'bz : 1'b0;

    assign F_A        = dma_mode ? 24'hzz : phys_addr;
    assign F_DO       = (!dma_mode && bus_write) ? bus_do : 8'hzz;
    assign F_DI       = dma_rd ? sram_dma_q : 8'hzz;

    // Buffers: enabled for bus cycles and while the DMA master owns the
    // bus; the data lanes reverse in slave mode (U3 drives DI, U4 reads
    // DO).  U3/U4 are enabled only while they are actually driving.
    assign F_ADD_OE_n        = !(s100_cycle || dma_mode);
    assign F_BUS_CTL_OE_n    = !(s100_cycle || dma_mode);
    assign F_BUS_STATUS_OE_n = !(s100_cycle || dma_mode);
    assign F_DATA_HIGH_OE_n  = !(dma_rd ||
                                 (!dma_mode && s100_cycle && (bus_read || bus_inta)));
    assign F_DATA_HIGH_DIR   = dma_mode ? 1'b1 : 1'b0;
    assign F_DATA_LOW_OE_n   = !(dma_wr ||
                                 (!dma_mode && s100_cycle && bus_write));
    assign F_DATA_LOW_DIR    = dma_mode ? 1'b0 : 1'b1;
    assign F_FPGA_MASTER_OE_n = 1'b0;
    assign F_FPGA_PHI        = clk4;

    // ---------------------------------------------------------------
    // Wunderbus / MultIO
    // ---------------------------------------------------------------
    assign uart1_cs = (iorq_n == 1'b0) && (rfsh_n == 1'b1) &&
                      (mio_group == 2'd1) && (cpu_a[7:3] == 5'b01001) &&
                      (cpu_a[2:0] != 3'd7);
    assign upd_cs   = (iorq_n == 1'b0) && (rfsh_n == 1'b1) &&
                      (mio_group == 2'd0) && (cpu_a[7:0] == 8'h4A);
    assign mio_sw_cs = (iorq_n == 1'b0) && (rfsh_n == 1'b1) &&
                       (mio_group == 2'd0) && (cpu_a[7:0] == 8'h49);

    i8250 u_uart1 (
        .clk(clk4), .reset_n(reset_n),
        .cs(uart1_cs), .a(cpu_a[2:0]), .rd_n(rd_n), .wr_n(wr_n),
        .din(cpu_do), .dout(uart1_dout),
        .tx_data(uart1_tx_data), .tx_stb(uart1_tx_stb),
        .tx_busy(uart1_tx_busy),
        .rx_data(uart1_rx_data), .rx_valid(uart1_rx_valid),
        .rx_ack(uart1_rx_ack), .int_req(uart1_int));

    upd1990 u_clock (
        .clk(clk4), .reset_n(reset_n),
        .cs(upd_cs), .rd_n(rd_n), .wr_n(wr_n), .din(cpu_do), .dout(upd_dout),
        .int_req(upd_int),
        .cal_sec(cal_sec), .cal_min(cal_min), .cal_hour(cal_hour),
        .cal_day(cal_day), .cal_month(cal_month), .cal_wday(cal_wday),
        .cal_set(cal_set),
        .wr_sec(wr_sec), .wr_min(wr_min), .wr_hour(wr_hour),
        .wr_day(wr_day), .wr_month(wr_month), .wr_wday(wr_wday));

    ds1305 u_rtc (
        .clk(clk4), .reset_n(reset_n),
        .spi_enable(rtc_enable), .spi_tx(rtc_tx),
        .spi_busy(rtc_busy), .spi_rx(rtc_rx_lat),
        .cal_sec(cal_sec), .cal_min(cal_min), .cal_hour(cal_hour),
        .cal_day(cal_day), .cal_month(cal_month), .cal_wday(cal_wday),
        .wr_sec(wr_sec), .wr_min(wr_min), .wr_hour(wr_hour),
        .wr_day(wr_day), .wr_month(wr_month), .wr_wday(wr_wday),
        .wr_stb(cal_set));

    // ---------------------------------------------------------------
    // SS1
    // ---------------------------------------------------------------
    assign ss1_pic_cs  = (iorq_n == 1'b0) && (rfsh_n == 1'b1) &&
                         (cpu_a[7:2] == 6'h1C);
    assign ss1_tmr_cs  = (iorq_n == 1'b0) && (rfsh_n == 1'b1) &&
                         (cpu_a[7:2] == 6'h1D);
    assign ss1_rtc_cs  = (iorq_n == 1'b0) && (rfsh_n == 1'b1) &&
                         (cpu_a[7:1] == 7'h3D);
    assign ss1_uart_cs = (iorq_n == 1'b0) && (rfsh_n == 1'b1) &&
                         (cpu_a[7:2] == 6'h1F);

    ss1_pic u_ss1pic (
        .clk(clk4), .reset_n(reset_n),
        .cs(ss1_pic_cs), .addr(cpu_a[1:0]),
        .rd_n(rd_n), .wr_n(wr_n), .din(cpu_do), .dout(ss1_pic_dout),
        .vi({VI[7], VI[6], VI[5], VI[4], VI[3], VI[2], VI[1],
             VI[0] | hdca_int}),
        .timer_irq(ss1_timer),
        .uart_tx_irq(ss1_uart_tx_irq), .uart_rx_irq(ss1_uart_rx_irq),
        .inta(mio_inta | (use_ss1 ? im0_extra : 1'b0)),
        .int_req(ss1_int_req), .inta_byte(ss1_inta_byte),
        .vec_low_o(ss1_vec_low), .vec_high_o(ss1_vec_high));

    i8253 u_timer (
        .clk(clk4), .reset_n(reset_n), .tick2m(tick2m),
        .cs(ss1_tmr_cs), .addr(cpu_a[1:0]),
        .rd_n(rd_n), .wr_n(wr_n), .din(cpu_do), .dout(ss1_tmr_dout),
        .out0(ss1_timer), .out1(), .out2());

    msm5832 u_msm (
        .clk(clk4), .reset_n(reset_n), .tick1s(tick1s),
        .cs(ss1_rtc_cs), .addr(cpu_a[1:0]),
        .rd_n(rd_n), .wr_n(wr_n), .din(cpu_do), .dout(ss1_rtc_dout));

    i2651 u_2651 (
        .clk(clk4), .reset_n(reset_n),
        .cs(ss1_uart_cs), .addr(cpu_a[1:0]),
        .rd_n(rd_n), .wr_n(wr_n), .din(cpu_do), .dout(ss1_uart_dout),
        .tx_stb(ss1_tx_stb), .tx_data(ss1_tx_data),
        .tx_busy(ss1_tx_busy),
        .rx_data(ss1_rx_data), .rx_valid(ss1_rx_valid),
        .rx_ack(ss1_rx_ack),
        .irq_tx(ss1_uart_tx_irq), .irq_rx(ss1_uart_rx_irq));

    // ---------------------------------------------------------------
    // HDCA
    // ---------------------------------------------------------------
    assign hdca_cs = (iorq_n == 1'b0) && (rfsh_n == 1'b1) &&
                     (cpu_a[7:2] == 6'h14);
    assign hdca_int = hdca_int_op | hdca_int_seek;

    hdca u_hdca (
        .clk(clk4), .reset_n(reset_n),
        .cs(hdca_cs), .addr(cpu_a[1:0]),
        .rd_n(rd_n), .wr_n(wr_n), .din(cpu_do), .dout(hdca_dout),
        .sd_start(hdca_sd_start), .sd_cmd(hdca_sd_cmd),
        .sd_lba(hdca_sd_lba), .sd_rot(sd_rot),
        .sd_busy(sd_busy50), .sd_done(hdca_sd_done_s),
        .sd_err(sd_err50),
        .buf_addr(hdca_buf_addr), .buf_din(hdca_buf_din),
        .buf_we(hdca_buf_we), .buf_dout(hdca_buf_dout),
        .int_opdone(hdca_int_op), .int_seekdone(hdca_int_seek));

    always @(posedge clk4) begin
        if (!reset_n) begin
            sd_start_l <= 1'b0;
            sd_cmd_l <= 6'd0;
            sd_lba_l <= 32'd0;
        end else if (hdca_sd_start && !sd_start_l) begin
            sd_start_l <= 1'b1;
            sd_cmd_l <= hdca_sd_cmd;
            sd_lba_l <= hdca_sd_lba;
        end else if (hdca_sd_done_s)
            sd_start_l <= 1'b0;
    end

    always @(posedge CLK_50) begin
        if (!reset_n)
            sd_done_t50 <= 1'b0;
        else if (sd_done50)
            sd_done_t50 <= ~sd_done_t50;
    end

    always @(posedge clk4) begin
        if (!reset_n) begin
            sd_done_s1 <= 1'b0;
            sd_done_s2 <= 1'b0;
            sd_done_s3 <= 1'b0;
        end else begin
            sd_done_s1 <= sd_done_t50;
            sd_done_s2 <= sd_done_s1;
            sd_done_s3 <= sd_done_s2;
        end
    end
    assign hdca_sd_done_s = sd_done_s2 ^ sd_done_s3;

    // ---------------------------------------------------------------
    // SPI, SD engine, console
    // ---------------------------------------------------------------
    spi_share u_spi (
        .clk(CLK_50), .reset_n(reset_n),
        .rtc_req(spi_rtc_req), .rtc_tx(spi_rtc_tx),
        .rtc_rx(spi_rtc_rx), .rtc_done(spi_rtc_done),
        .rtc_cs_n(RTC_CS_n),
        .sd_req(spi_sd_req), .sd_tx(spi_sd_tx), .sd_slow(spi_sd_slow),
        .sd_rx(spi_sd_rx), .sd_done(spi_sd_done),
        .sd_cs(spi_sd_cs), .sd_cs_n(SD_CS_n),
        .sclk(spi_sclk), .mosi(spi_mosi), .miso(SD_MISO));

    assign SD_CLK  = spi_sclk;
    assign SD_MOSI = spi_mosi;

    always @(posedge clk4) begin
        if (!reset_n) begin
            rtc_req_l <= 1'b0;
            rtc_rx_q <= 16'h0000;
            rtc_done_s1 <= 1'b0;
            rtc_done_s2 <= 1'b0;
            rtc_done_s3 <= 1'b0;
        end else begin
            rtc_done_s1 <= rtc_done_t50;
            rtc_done_s2 <= rtc_done_s1;
            rtc_done_s3 <= rtc_done_s2;
            if (rtc_enable)
                rtc_req_l <= 1'b1;
            if (spi_rtc_done_s) begin
                rtc_rx_q <= spi_rtc_rx;
                rtc_req_l <= 1'b0;
            end
        end
    end
    assign spi_rtc_done_s = rtc_done_s2 ^ rtc_done_s3;
    assign spi_rtc_req = rtc_req_l;
    assign spi_rtc_tx  = rtc_tx;
    assign rtc_busy    = rtc_req_l;
    assign rtc_rx_lat  = rtc_rx_q;

    always @(posedge CLK_50) begin
        if (!reset_n)
            rtc_done_t50 <= 1'b0;
        else if (spi_rtc_done)
            rtc_done_t50 <= ~rtc_done_t50;
    end


    sd_spi u_sd (
        .clk(CLK_50), .reset_n(reset_n),
        .sd_req(spi_sd_req), .sd_tx(spi_sd_tx), .sd_rx(spi_sd_rx),
        .sd_done(spi_sd_done), .sd_cs(spi_sd_cs), .sd_slow(spi_sd_slow),
        .cmd_start(sd_start_l), .cmd(sd_cmd_l), .lba(sd_lba_l),
        .rot(sd_rot),
        .busy(sd_busy50), .done(sd_done50), .err(sd_err50),
        .buf_addr(sd_buf_addr), .buf_din(sd_buf_din), .buf_we(sd_buf_we),
        .buf_dout(sd_buf_dout));

    dpram1k u_buf (
        .clk_a(clk4), .addr_a(hdca_buf_addr), .din_a(hdca_buf_din),
        .we_a(hdca_buf_we), .dout_a(hdca_buf_dout),
        .clk_b(CLK_50), .addr_b(sd_buf_addr), .din_b(sd_buf_din),
        .we_b(sd_buf_we), .dout_b(sd_buf_dout));

    console_mux u_cons (
        .tx_stb_a(uart1_tx_stb), .tx_data_a(uart1_tx_data),
        .tx_busy_a(uart1_tx_busy),
        .rx_data_a(uart1_rx_data), .rx_valid_a(uart1_rx_valid),
        .rx_ack_a(uart1_rx_ack),
        .tx_stb_b(ss1_tx_stb), .tx_data_b(ss1_tx_data),
        .tx_busy_b(ss1_tx_busy),
        .rx_data_b(ss1_rx_data), .rx_valid_b(ss1_rx_valid),
        .rx_ack_b(ss1_rx_ack),
        .tx_stb(uart_tx_stb), .tx_data(uart_tx_data),
        .tx_busy(uart_tx_busy),
        .rx_data(uart_rx_data), .rx_valid(uart_rx_valid),
        .rx_ack(uart_rx_ack));

    uart #(.CLOCK_DIVIDE(108)) u_usb (
        .clk(CLK_50), .rst(~reset_n),
        .rx(UART_RX), .tx(UART_TX),
        .transmit(uart_tx_stb), .tx_byte(uart_tx_data),
        .received(), .rx_byte(uart_rx_data),
        .is_receiving(), .is_transmitting(uart_tx_busy),
        .recv_error(), .data_ready(uart_rx_valid),
        .data_read(uart_rx_ack));

    // ---------------------------------------------------------------
    // interrupts and IM0
    // ---------------------------------------------------------------
    assign use_ss1 = ss1_int_req;
    assign int_req = mio_int_req | ss1_int_req;
    assign int_byte = use_ss1 ? ss1_inta_byte : mio_inta_byte;
    assign vec_low  = use_ss1 ? ss1_vec_low   : mio_vec_low;
    assign vec_high = use_ss1 ? ss1_vec_high  : mio_vec_high;

    im0_call u_im0 (
        .clk(clk4), .reset_n(reset_n),
        .m1_n(m1_n), .mreq_n(mreq_n), .rd_n(rd_n), .wr_n(wr_n), .a(cpu_a),
        .inta_level(mio_inta), .inta_byte(int_byte),
        .vec_low(vec_low), .vec_high(vec_high),
        .read_sel(im0_read_sel), .read_byte(im0_read_byte),
        .write_sel(im0_write_sel), .write_byte(im0_write_byte),
        .inta_extra(im0_extra));

    assign cpu_di = im0_read_sel ? im0_read_byte : seq_di;
    assign seq_do = im0_write_sel ? im0_write_byte : cpu_do;

    mio_pic #(.CASCADE(1), .SLAVE_PRESENT(1)) u_pic (
        .clk(clk4), .reset_n(reset_n),
        .addr(cpu_a[7:0]), .iorq(iorq_n == 1'b0),
        .rd_n(rd_n), .wr_n(wr_n),
        .din(cpu_do), .dout(mio_pic_dout), .sel(mio_pic_sel),
        .group_o(mio_group),
        .vi({VI[4], VI[3], VI[1], VI[0] | hdca_int}),
        .onboard({5'b00000, 1'b0, 1'b0, 1'b0, upd_int, 1'b0, 1'b0,
                  uart1_int}),
        .int_req(mio_int_req),
        .inta(mio_inta | (use_ss1 ? 1'b0 : im0_extra)),
        .inta_byte(mio_inta_byte),
        .vec_low_o(mio_vec_low), .vec_high_o(mio_vec_high));

    assign int_n = int_req ? 1'b0 : F_INT_n;

    // ---------------------------------------------------------------
    // I/O decode
    // ---------------------------------------------------------------
    assign io_sel = mio_pic_sel || uart1_cs || upd_cs || mio_sw_cs ||
                    ss1_pic_cs || ss1_tmr_cs || ss1_rtc_cs || ss1_uart_cs ||
                    hdca_cs || mio_inta;

    assign io_q = mio_inta       ? int_byte :
                  hdca_cs        ? hdca_dout :
                  ss1_pic_cs     ? ss1_pic_dout :
                  ss1_tmr_cs     ? ss1_tmr_dout :
                  ss1_rtc_cs     ? ss1_rtc_dout :
                  ss1_uart_cs    ? ss1_uart_dout :
                  mio_pic_sel    ? mio_pic_dout :
                  uart1_cs       ? uart1_dout :
                  upd_cs         ? upd_dout :
                  mio_sw_cs      ? 8'hFF : 8'hFF;

endmodule

`default_nettype wire
