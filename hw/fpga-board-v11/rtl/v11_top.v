// v11_top.v - the S100Computers FPGA Board V1.1a as a Micronix MPZ80.
//
// One board: the T80 + MPZ80 sequencer, 1 MB of local SRAM on the
// onboard RAM0/RAM1 sockets, the mon5.0 level 0 monitor and level 1
// selector, the CompuPro SS1 device set (the cascaded 8259 pair, the
// 8253, the MSM5832 backed by the onboard 24-pin CLOCK0 nwX287, and
// the 2651 console on the onboard USB-C CP2102N Friend), the HD-DMA
// backed by the microSD, and the S-100 bus master.  The onboard SW3
// boot DIP drives P19 through BUF0; SW2 is the diagnostic selector.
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

    output wire        PHLDA,

    input  wire        F_XRDY,
    input  wire        F_RDY,
    input  wire        F_INT_n,
    input  wire        F_HOLD_n,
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
    // RAM address high bits and /OE enter U13 (A1-A4) and emerge
    // buffered on the P65 header (pins 1-4) to RAM0/RAM1.
    output wire [2:0]  P65_A,
    output wire        P65_A_OE_n,
    output wire        RAM_WE_n,
    output wire        RAM_CE0_n,
    output wire        RAM_CE1_n,
    output wire        P15_OE_n,
    output wire        P16_OE_n,
    output wire        P17_OE_n,
    output wire        P12_OE_n,
    output wire        P65_OE_n,
    output wire        P65_DIR,        // U13 direction; high = A->B
    output wire        P19_OE_n,
    output wire        P19_DIR,
    // Shared 5 V-side data bus: U15 B-side to RAM0/RAM1, CLOCK0 and
    // BUF0 (boot DIP).
    inout  wire [7:0]  P19_D,

    input  wire        UART_RX,
    output wire        UART_TX,

    output wire        SD_CLK,
    output wire        SD_MOSI,
    input  wire        SD_MISO,
    output wire        SD_CS_n,

    output wire [7:0]  F_BAR,          // D1-D8, visible debug bar
    output wire        BUZZER,         // P5-2 / JP15, active low
    output wire        DIP_OE_n,       // K15/F_BOARD_ACTIVE*: BUF0 /OE, active low
    output wire [3:0]  MOD_LED,        // the CoreEP4CE10's own LEDs

    output wire        RTC_AS_n,
    output wire        RTC_DS_n,
    output wire        RTC_RW,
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

    wire [15:0] cpu_a;
    wire [7:0]  seq_di, cpu_di, cpu_do;
    wire m1_n, mreq_n, iorq_n, rd_n, wr_n, rfsh_n, halt_n, busak_n;
    wire cpu_wait_n;
    wire t80_int_n, t80_nmi_n;

    wire [9:0]  ram_addr;
    wire        ram_we;
    wire [7:0]  ram_dout, ram_q;
    wire [10:0] rom_addr;
    wire [7:0]  rom_q;
    wire        ext_sel;        // the level 1 selector's 0xFF bank
    wire [7:0]  ext_q;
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
    wire [7:0]  dbg_taskreg, dbg_trapstat, dbg_trapreg;
    wire        int_n, int_req;
    wire        im0_read_sel, im0_write_sel, im0_extra;
    wire [7:0]  im0_read_byte, im0_write_byte;
    wire [7:0]  int_byte, vec_low, vec_high;
    wire        s100_cycle, ready, timeout;
    wire        dma_mode, dma_rd, dma_wr, dma_sel, dir_ok;
    wire [7:0]  sram_dma_q;
    reg  [3:0]  wcnt;
    reg         psync_done;

    // SS1
    wire        ss1_pic_cs, ss1_tmr_cs, ss1_rtc_cs, ss1_uart_cs;
    wire [7:0]  ss1_pic_dout, ss1_tmr_dout, ss1_rtc_dout, ss1_uart_dout;
    wire        ss1_int_req, ss1_timer, ss1_uart_tx_irq, ss1_uart_rx_irq;
    wire [7:0]  ss1_inta_byte, ss1_vec_low, ss1_vec_high;
    wire        ss1_tx_stb, ss1_tx_busy, ss1_rx_valid, ss1_rx_ack;
    wire [7:0]  ss1_tx_data, ss1_rx_data;

    // nwX287 (DS1287/BQ3285) calendar / MSM5832 backing
    wire        cal_valid;
    wire [7:0]  cal_sec, cal_min, cal_hour, cal_day, cal_month, cal_year;
    wire [3:0]  cal_wday;
    wire [7:0]  wr_sec, wr_min, wr_hour, wr_day, wr_month, wr_year;
    wire [3:0]  wr_wday;
    wire        wr_stb;
    wire        rtc_busy, rtc_d_dir, sram_p19_dir;

    // HD-DMA / SD
    wire        hddma_cs, hddma_int;
    wire        hddma_mem_sel, hddma_mem_rd, hddma_mem_wr;
    wire [19:0] hddma_mem_addr;
    wire [7:0]  hddma_mem_din;
    wire        hddma_sd_start;
    wire [5:0]  hddma_sd_cmd;
    wire [31:0] hddma_sd_lba;
    wire [9:0]  hddma_buf_addr, sd_rot;
    wire [7:0]  hddma_buf_din;
    wire        hddma_buf_we;
    wire [7:0]  hddma_buf_dout;
    wire [9:0]  sd_buf_addr;
    wire [7:0]  sd_buf_din, sd_buf_dout;
    wire        sd_buf_we;
    wire        sd_done50, sd_err50, sd_busy50;
    wire        hddma_sd_done_s;
    wire        idma_sel;
    wire        mem_dma_sel, mem_dma_rd, mem_dma_wr;
    wire [19:0] mem_dma_addr;
    wire [7:0]  mem_dma_din;

    reg         sd_start_l;
    reg  [5:0]  sd_cmd_l;
    reg  [31:0] sd_lba_l;
    reg         sd_done_t50;
    reg         sd_done_s1, sd_done_s2, sd_done_s3;

    // SPI (SD only; the RTC is on the local P19 bus)
    wire        spi_sd_req, spi_sd_done;
    wire        spi_sd_slow, spi_sd_cs;
    wire [7:0]  spi_sd_tx, spi_sd_rx;
    wire        spi_sclk, spi_mosi;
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

    // EXT_PTE_BANK = 0: the exact MPZ80, A23-A20 from the task
    // register's high nibble.  mon500's selector copy banks with the
    // task register, and hwsim's mpz80.c translates the same way.
    mpz80_seq #(.EXT_PTE_BANK(0)) seq (
        .clk(clk4), .reset_n(reset_n),
        .a(cpu_a), .cpu_do(cpu_do),
        .m1_n(m1_n), .mreq_n(mreq_n), .iorq_n(iorq_n),
        .rd_n(rd_n), .wr_n(wr_n), .rfsh_n(rfsh_n),
        .cpu_di(seq_di),
        .ram_q(ram_q), .ram_addr(ram_addr), .ram_we(ram_we),
        .ram_dout(ram_dout),
        .rom_q(rom_q), .rom_addr(rom_addr),
        .ext_sel(ext_sel), .ext_q(ext_q),
        .mio_sel(io_sel), .mio_q(io_q),
        .s100_di(mem_sel ? sram_q : F_DI),
        .phys_addr(phys_addr), .local_sel(local_sel), .trap_win(trap_win),
        .bus_enable(bus_enable), .bus_read(bus_read), .bus_write(bus_write),
        .bus_iorq(bus_iorq), .bus_m1(bus_m1), .bus_inta(bus_inta),
        .bus_do(bus_do),
        .int_n(int_n), .switches(switches),
        .t80_int_n(t80_int_n), .t80_nmi_n(t80_nmi_n),
        .taskreg_o(dbg_taskreg), .trapstat_o(dbg_trapstat),
        .trapreg_o(dbg_trapreg));

    ram1k u_local (
        .address(ram_addr), .clock(clk4), .data(ram_dout),
        .wren(ram_we), .q(ram_q));

    rom2k_v11 u_rom (
        .address(rom_addr), .clock(clk4), .data(8'h00),
        .wren(1'b0), .q(rom_q));

    // Level 1 boot selector.  mon500's level 0 monitor copies it from
    // physical 0xFF0000 (bank 15, page 0xF0) and runs it at 0x0F000.
    // The 0xFF bank is served from the block ROM here and never makes
    // an S-100 cycle; the 4 KB image aliases through the bank's low
    // 4 KB.  See mon500.s's ramcode and l1boot.s.
    assign ext_sel = (phys_addr[23:16] == 8'hFF) && !local_sel &&
                     !trap_win && !dma_mode;
    rom4k_sel u_selrom (
        .address(phys_addr[11:0]), .clock(clk4), .q(ext_q));

    // Onboard MPZ80 boot DIP SW3 (8 positions) drives BUF0 A1-A8
    // through the RPDIP pull-ups; BUF0 B1-B8 drives the P19 D0-D7 nets
    // and the P19 bus goes through U15 to P19_D.  BUF0 /OE is DIP_OE_n
    // on K15 (board net F_BOARD_ACTIVE*, also the D9 indicator).
    // Switch ON reads 0 through BUF0/U15 and OFF reads 1, so the
    // MPZ80-negated switch register seen at 0x402, and the boot bits
    // used by the monitor, are:
    //   SW3 position 1 -> bit 0 (unused)
    //   SW3 position 2 -> bit 1 (unused)
    //   SW3 position 3 -> bit 2  0x04 multiuser after idle timeout
    //   SW3 position 4 -> bit 3  0x08 floppy
    //   SW3 position 5 -> bit 4  0x10 hdcdma/disk3
    //   SW3 position 6 -> bit 5  0x20 ide
    //   SW3 position 7 -> bit 6  0x40 scsi
    //   SW3 position 8 -> bit 7  0x80 hdca/disk2
    // ON = 0 (disabled), OFF = 1 (enabled): all switches ON reads 0 and
    // leaves the monitor running; turn the desired boot position OFF,
    // for example SW3 position 5 OFF for the HD-DMA boot (0x10).
    // The FPGA holds the CPU, drives DIP_OE_n low, waits for the RTC
    // bridge to be idle, and samples P19_D before releasing the CPU.
    // SW2 (4-position) on P5-19/21/23/25 is the diagnostic selector.
    reg [3:0]  dip_cnt;
    reg [7:0]  dip_val;
    reg        dip_done;
    always @(posedge clk4) begin
        if (!reset_n) begin
            dip_cnt  <= 4'd0;
            dip_val  <= 8'hFF;
            dip_done <= 1'b0;
        end else if (!dip_done) begin
            if (rtc_busy)
                dip_cnt <= 4'd0;
            else if (dip_cnt != 4'hF)
                dip_cnt <= dip_cnt + 4'd1;
            else begin
                dip_val  <= sram_q;
                dip_done <= 1'b1;
            end
        end
    end
    assign DIP_OE_n = dip_done ? 1'b1 : 1'b0;
    assign switches = ~dip_val;

    // ---------------------------------------------------------------
    // local 1 MB SRAM
    // ---------------------------------------------------------------
    // The RTC bridge owns P19 for its cycle: the SRAM's chip selects
    // go away (mem_sram low) and the CPU is held (cpu_wait_n low), so
    // the module is the only driver on the shared data nets.
    wire mem_sram = mem_sel && !rtc_busy;

    v11_mem u_mem (
        .clk(clk4), .reset_n(reset_n),
        .mem_sel(mem_sram), .addr(phys_addr[19:0]),
        .read(bus_read), .write(bus_write),
        .din(cpu_do), .dout(sram_q),
        .dma_sel(mem_dma_sel), .dma_addr(mem_dma_addr),
        .dma_read(mem_dma_rd), .dma_write(mem_dma_wr),
        .dma_din(mem_dma_din), .dma_dout(sram_dma_q),
        .sram_a({P65_A, P16, P15}),
        .sram_oe_n(P65_A_OE_n), .sram_we_n(RAM_WE_n),
        .sram_ce0_n(RAM_CE0_n), .sram_ce1_n(RAM_CE1_n),
        .p19_dir(sram_p19_dir), .sram_d(P19_D));

    assign P19_DIR = rtc_busy ? rtc_d_dir : sram_p19_dir;

    assign P15_OE_n = 1'b0;
    assign P16_OE_n = 1'b0;
    assign P17_OE_n = 1'b1;     // U22 is unpopulated; its A pins share /WE, /CE
    assign P12_OE_n = 1'b0;     // VI inputs through U32
    assign P65_OE_n = 1'b0;     // U13 enabled: A16-A18 + /OE to P65-1..4
    assign P65_DIR  = 1'b1;     // U13 A (module) -> B (P65 header / RAMs)
    assign P19_OE_n = 1'b0;

    // ---------------------------------------------------------------
    // S-100 bus master
    // ---------------------------------------------------------------
    // ext_sel is local: the selector bank reads the block ROM, so the
    // bus drivers stay off and the cycle does not wait for XRDY/RDY.
    assign s100_cycle = bus_enable && !mem_sel && !ext_sel;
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

    // The RTC bridge holds the CPU for its shared-bus cycle.
    assign cpu_wait_n = rtc_busy ? 1'b0 :
                        hddma_mem_sel ? 1'b0 :
                        (!dip_done ? 1'b0 :
                         ((local_sel || trap_win || mem_sel || ext_sel ||
                           !bus_enable) ? 1'b1 : (ready || timeout)));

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
    // a DMA card.  The FPGA then drives pHLDA (active high) and the board's
    // /DIRECTION to slave (P21 2-4), tri-states its master signals, and
    // serves the card's memory cycles from the local SRAM.  Everything
    // follows busak_n, so the grant and the direction change together.
    // S-100 pHLDA is active high, driven only by the permanent master;
    // the temporary master takes the bus on the rising edge.
    assign PHLDA        = ~busak_n;
    assign F_DIRECTION_SET = busak_n;          // 1 master, 0 slave
    assign dma_mode     = (busak_n == 1'b0);
    assign dir_ok       = (F_DIRECTION == F_DIRECTION_SET);

    wire dma_rd_i = (F_pDBIN == 1'b1) && (F_pWR_n == 1'b1);
    wire dma_wr_i = (F_pWR_n == 1'b0);
    assign dma_rd = dma_mode && dir_ok && dma_rd_i && (F_A[23:20] == 4'h0);
    assign dma_wr = dma_mode && dir_ok && dma_wr_i && (F_A[23:20] == 4'h0);
    assign dma_sel = dma_rd || dma_wr;

    // The HD-DMA's memory port shares the local SRAM with the S-100 DMA
    // slave.  It never runs while the RTC bridge or an external master
    // owns the bus; the CPU is held while it does.
    assign idma_sel = hddma_mem_sel && !rtc_busy && !dma_mode;
    assign mem_dma_sel  = idma_sel | dma_sel;
    assign mem_dma_addr = idma_sel ? hddma_mem_addr : F_A[19:0];
    assign mem_dma_rd   = idma_sel ? hddma_mem_rd : dma_rd;
    assign mem_dma_wr   = idma_sel ? hddma_mem_wr : dma_wr;
    assign mem_dma_din  = idma_sel ? hddma_mem_din : F_DO;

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
             VI[0] | hddma_int}),
        .timer_irq(ss1_timer),
        .uart_tx_irq(ss1_uart_tx_irq), .uart_rx_irq(ss1_uart_rx_irq),
        .inta(mio_inta | im0_extra),
        .int_req(ss1_int_req), .inta_byte(ss1_inta_byte),
        .vec_low_o(ss1_vec_low), .vec_high_o(ss1_vec_high));

    i8253 u_timer (
        .clk(clk4), .reset_n(reset_n), .tick2m(tick2m),
        .cs(ss1_tmr_cs), .addr(cpu_a[1:0]),
        .rd_n(rd_n), .wr_n(wr_n), .din(cpu_do), .dout(ss1_tmr_dout),
        .out0(ss1_timer), .out1(), .out2());

    ds1287 u_rtc (
        .clk(clk4), .reset_n(reset_n),
        .d(P19_D), .d_dir(rtc_d_dir), .busy(rtc_busy),
        .bus_ok(!mem_sel),
        .as_n(RTC_AS_n), .ds_n(RTC_DS_n), .rw(RTC_RW), .cs_n(RTC_CS_n),
        .cal_valid(cal_valid),
        .cal_sec(cal_sec), .cal_min(cal_min), .cal_hour(cal_hour),
        .cal_wday(cal_wday), .cal_day(cal_day), .cal_month(cal_month),
        .cal_year(cal_year),
        .wr_sec(wr_sec), .wr_min(wr_min), .wr_hour(wr_hour),
        .wr_wday(wr_wday), .wr_day(wr_day), .wr_month(wr_month),
        .wr_year(wr_year), .wr_stb(wr_stb));

    msm5832 u_msm (
        .clk(clk4), .reset_n(reset_n),
        .ld_stb(cal_valid),
        .ld_sec(cal_sec), .ld_min(cal_min), .ld_hour(cal_hour),
        .ld_wday(cal_wday), .ld_day(cal_day), .ld_month(cal_month),
        .ld_year(cal_year),
        .cs(ss1_rtc_cs), .addr(cpu_a[1:0]),
        .rd_n(rd_n), .wr_n(wr_n), .din(cpu_do), .dout(ss1_rtc_dout),
        .wr_sec(wr_sec), .wr_min(wr_min), .wr_hour(wr_hour),
        .wr_wday(wr_wday), .wr_day(wr_day), .wr_month(wr_month),
        .wr_year(wr_year), .wr_stb(wr_stb));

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
    // HD-DMA
    // ---------------------------------------------------------------
    assign hddma_cs = (iorq_n == 1'b0) && (rfsh_n == 1'b1) &&
                      (cpu_a[7:1] == 7'h2A);       // 0x54 / 0x55

    hddma u_hddma (
        .clk(clk4), .reset_n(reset_n),
        .cs(hddma_cs), .addr(cpu_a[0]), .wr_n(wr_n), .din(cpu_do),
        .mem_busy(rtc_busy || dma_mode), .mem_dout(sram_dma_q),
        .mem_sel(hddma_mem_sel), .mem_addr(hddma_mem_addr),
        .mem_rd(hddma_mem_rd), .mem_wr(hddma_mem_wr),
        .mem_din(hddma_mem_din),
        .sd_start(hddma_sd_start), .sd_cmd(hddma_sd_cmd),
        .sd_lba(hddma_sd_lba), .sd_rot(sd_rot),
        .sd_done(hddma_sd_done_s), .sd_err(sd_err50),
        .buf_addr(hddma_buf_addr), .buf_din(hddma_buf_din),
        .buf_we(hddma_buf_we), .buf_dout(hddma_buf_dout),
        .int_req(hddma_int));

    always @(posedge clk4) begin
        if (!reset_n) begin
            sd_start_l <= 1'b0;
            sd_cmd_l <= 6'd0;
            sd_lba_l <= 32'd0;
        end else if (hddma_sd_start && !sd_start_l) begin
            sd_start_l <= 1'b1;
            sd_cmd_l <= hddma_sd_cmd;
            sd_lba_l <= hddma_sd_lba;
        end else if (hddma_sd_done_s)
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
    assign hddma_sd_done_s = sd_done_s2 ^ sd_done_s3;

    // ---------------------------------------------------------------
    // SPI, SD engine, console
    // ---------------------------------------------------------------
    // The SPI bus is the SD card's alone; the RTC is on the local bus.
    spi_share u_spi (
        .clk(CLK_50), .reset_n(reset_n),
        .rtc_req(1'b0), .rtc_tx(16'h0000),
        .rtc_rx(), .rtc_done(), .rtc_cs_n(),
        .sd_req(spi_sd_req), .sd_tx(spi_sd_tx), .sd_slow(spi_sd_slow),
        .sd_rx(spi_sd_rx), .sd_done(spi_sd_done),
        .sd_cs(spi_sd_cs), .sd_cs_n(SD_CS_n),
        .sclk(spi_sclk), .mosi(spi_mosi), .miso(SD_MISO));

    assign SD_CLK  = spi_sclk;
    assign SD_MOSI = spi_mosi;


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
        .clk_a(clk4), .addr_a(hddma_buf_addr), .din_a(hddma_buf_din),
        .we_a(hddma_buf_we), .dout_a(hddma_buf_dout),
        .clk_b(CLK_50), .addr_b(sd_buf_addr), .din_b(sd_buf_din),
        .we_b(sd_buf_we), .dout_b(sd_buf_dout));

    // The 2651 is the console: the onboard CP2102N Friend (USB-C at the
    // top edge, TXD -> P6-12/R8, RXD -> P6-10/R9) is wired straight to
    // it, with no second front end to arbitrate.
    uart #(.CLOCK_DIVIDE(108)) u_usb (
        .clk(CLK_50), .rst(~reset_n),
        .rx(UART_RX), .tx(UART_TX),
        .transmit(ss1_tx_stb), .tx_byte(ss1_tx_data),
        .received(), .rx_byte(ss1_rx_data),
        .is_receiving(), .is_transmitting(ss1_tx_busy),
        .recv_error(), .data_ready(ss1_rx_valid),
        .data_read(ss1_rx_ack));

    // ---------------------------------------------------------------
    // Debug: the LED bar, the buzzer and the switch register
    // ---------------------------------------------------------------
    // F_BAR0-7 are D1-D8 (anodes to 3.3 V through RR1), so the bar is
    // active low; the values below are positive logic (a 1 lights an
    // LED).  Before the first task register write the bar shows the
    // monitor's status byte.  At that write the bar becomes the source
    // the board's SW2 diagnostic selector picks.  The MPZ80 switch
    // register is the separate 0x402 strap above.
    //
    // The monitor writes its status to the FPU hole of the local page,
    // 0C00h, which is local to task 0 from anywhere in the 64K and
    // never makes an S-100 cycle.  The task register decode is the
    // sequencer's: lsel 2, a[1:0] = 2.
    wire dbg_wr = local_sel && (wr_n == 1'b0) && (cpu_a[11:0] == 12'hC00);
    wire tsk_wr = local_sel && (wr_n == 1'b0) &&
                  (cpu_a[11:9] == 3'd2) && (cpu_a[1:0] == 2'd2);

    reg  [7:0] dbg_status;
    reg  [7:0] dbg_char;
    reg        dbg_char_mode;     // 1 after the first task register write
    reg        dbg_char_seen;     // 1 after the first console character

    always @(posedge clk4) begin
        if (!reset_n) begin
            dbg_status    <= 8'hA5;   // FPGA configured, CPU not yet running
            dbg_char      <= 8'h00;
            dbg_char_mode <= 1'b0;
            dbg_char_seen <= 1'b0;
        end else begin
            if (dbg_wr)
                dbg_status <= cpu_do;
            if (ss1_tx_stb) begin
                dbg_char      <= ss1_tx_data;
                dbg_char_seen <= 1'b1;
            end
            if (tsk_wr)
                dbg_char_mode <= 1'b1;
        end
    end

    // Display sources.  sel is the on-board SW2 diagnostic selector
    // with ON = 1, so all four ON is F.
    wire [3:0] dbg_sel = ~SW[3:0];

    // The module's own four LEDs show the SW2 setting, live.  The LED
    // pins and the switch contacts are both active low, so the value
    // displays directly: SW2 all on (F) lights all four.
    assign MOD_LED = SW[3:0];
    wire [7:0] dbg_auto = dbg_char_seen ? dbg_char : dbg_status;
    wire [7:0] dbg_bus  = {~m1_n, ~mreq_n, ~iorq_n, ~rd_n,
                           ~wr_n, ~rfsh_n, ~halt_n, ~busak_n};
    wire [7:0] dbg_int  = {ss1_int_req, ss1_timer, ss1_uart_tx_irq,
                           ss1_uart_rx_irq, hddma_int, 1'b0,
                           trap_win, 1'b1};
    wire [7:0] dbg_sd   = {sd_busy50, sd_err50, spi_sd_cs, 5'b0};

    reg [7:0] dbg_src;
    always @* begin
        case (dbg_sel)
            4'hF: dbg_src = dbg_auto;      // console / status
            4'hE: dbg_src = dbg_taskreg;   // task + bank
            4'hD: dbg_src = dbg_auto;      // floppy boot pattern
            4'hC: dbg_src = dbg_trapstat;  // last trap type
            4'hB: dbg_src = dbg_auto;      // hdcdma boot pattern
            4'hA: dbg_src = dbg_bus;       // CPU bus state
            4'h9: dbg_src = phys_addr[23:16];
            4'h8: dbg_src = 8'hAA;         // lamp test
            4'h7: dbg_src = dbg_auto;      // HD-DMA boot pattern
            4'h6: dbg_src = dbg_trapreg;   // trap address
            4'h5: dbg_src = ss1_rx_data;   // last console receive byte
            4'h4: dbg_src = dbg_int;       // interrupt state
            4'h3: dbg_src = ~switches;        // MPZ80 switch register
            4'h2: dbg_src = {4'b0, ~SW[3:0]}; // raw DIPs, ON = 1
            4'h1: dbg_src = dbg_sd;        // SD state
            default: dbg_src = 8'h00;      // all LEDs on
        endcase
    end

    wire [7:0] dbg_disp = dbg_char_mode ? dbg_src : dbg_status;
    assign F_BAR = ~dbg_disp;

    // The buzzer plays a 200 ms tone on every task register write.  It
    // is not switch-conditioned: pull JP15 to silence it.  The tone is
    // chosen by the task nibble of the value written, so the sixteen
    // tasks get sixteen pitches (C4..D#5 chromatic), constant duration.
    reg [13:0] tone_div;
    reg        tone_phase;
    reg [19:0] tone_len;
    reg        tone_active;
    reg [13:0] tone_half;

    function [13:0] half_period;
        input [3:0] n;
        begin
            case (n)
                4'd0:  half_period = 14'd7645;  // 261.6 Hz
                4'd1:  half_period = 14'd7216;  // 277.2
                4'd2:  half_period = 14'd6812;  // 293.7
                4'd3:  half_period = 14'd6430;  // 311.1
                4'd4:  half_period = 14'd6070;  // 329.6
                4'd5:  half_period = 14'd5729;  // 349.2
                4'd6:  half_period = 14'd5408;  // 370.0
                4'd7:  half_period = 14'd5104;  // 392.0
                4'd8:  half_period = 14'd4818;  // 415.3
                4'd9:  half_period = 14'd4547;  // 440.0
                4'd10: half_period = 14'd4292;  // 466.2
                4'd11: half_period = 14'd4051;  // 493.9
                4'd12: half_period = 14'd3824;  // 523.3
                4'd13: half_period = 14'd3609;  // 554.4
                4'd14: half_period = 14'd3407;  // 587.3
                default: half_period = 14'd3216; // 622.3
            endcase
        end
    endfunction

    always @(posedge clk4) begin
        if (!reset_n) begin
            tone_div    <= 14'd0;
            tone_phase  <= 1'b0;
            tone_len    <= 20'd0;
            tone_active <= 1'b0;
            tone_half   <= 14'd0;
        end else if (tsk_wr) begin
            tone_half   <= half_period(cpu_do[3:0]);
            tone_div    <= 14'd0;
            tone_phase  <= 1'b0;
            tone_len    <= 20'd800000;   // 200 ms at 4 MHz
            tone_active <= 1'b1;
        end else if (tone_active) begin
            if (tone_div >= tone_half - 14'd1) begin
                tone_div   <= 14'd0;
                tone_phase <= ~tone_phase;
            end else
                tone_div <= tone_div + 14'd1;
            if (tone_len == 20'd0)
                tone_active <= 1'b0;
            else
                tone_len <= tone_len - 20'd1;
        end
    end
    assign BUZZER = ~(tone_active & tone_phase);   // active low into Q1


    // ---------------------------------------------------------------
    // interrupts and IM0
    // ---------------------------------------------------------------
    assign int_req  = ss1_int_req;
    assign int_byte = ss1_inta_byte;
    assign vec_low  = ss1_vec_low;
    assign vec_high = ss1_vec_high;

    im0_call u_im0 (
        .clk(clk4), .reset_n(reset_n),
        .m1_n(m1_n), .mreq_n(mreq_n), .rd_n(rd_n), .wr_n(wr_n), .a(cpu_a),
        .inta_level(mio_inta), .inta_byte(int_byte),
        .vec_low(vec_low), .vec_high(vec_high),
        .read_sel(im0_read_sel), .read_byte(im0_read_byte),
        .write_sel(im0_write_sel), .write_byte(im0_write_byte),
        .inta_extra(im0_extra));

    assign cpu_di = im0_read_sel ? im0_read_byte : seq_di;

    assign int_n = int_req ? 1'b0 : F_INT_n;

    // ---------------------------------------------------------------
    // I/O decode
    // ---------------------------------------------------------------
    assign io_sel = ss1_pic_cs || ss1_tmr_cs || ss1_rtc_cs || ss1_uart_cs ||
                    hddma_cs || mio_inta;

    assign io_q = mio_inta    ? int_byte :
                  hddma_cs    ? 8'hFF :
                  ss1_pic_cs  ? ss1_pic_dout :
                  ss1_tmr_cs  ? ss1_tmr_dout :
                  ss1_rtc_cs  ? ss1_rtc_dout :
                  ss1_uart_cs ? ss1_uart_dout : 8'hFF;

endmodule

`default_nettype wire
