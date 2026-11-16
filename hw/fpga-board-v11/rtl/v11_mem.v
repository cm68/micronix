// v11_mem.v - the V1.1's 1 MB local main memory.
//
// Two 512Kx8 SRAMs on the prototype area, wired to the group headers:
//   A0-A15   P15/P16          (U33/U34, DIR strapped out)
//   A16-A18  P11-2/4/6        (R12/R13/R14, raw balls)
//   /OE      P11-8            (R16)
//   /WE      P5-16            (C8)
//   /CE0     P5-27            (B9)   U1, A19 = 0
//   /CE1     P5-29            (B8)   U2, A19 = 1
//   D0-D7    P19-1..8         (N9,D14,C16,T7,T6,T5,T4,T3, through U15)
//
// The data bus goes through U15 because the SRAMs are 5 V and the raw
// FPGA balls are not 5 V tolerant.  U15's DIR is /FPGA_P19_DIR: 1 drives
// the SRAM (a write), 0 reads it.  The SRAMs are 25 ns parts, so the
// path is combinational; at the 4 MHz CPU clock the cycle has ~250 ns.
//
// Only the CPU port is implemented here.  The S-100 DMA port (a bus
// master reading or writing this memory while the FPGA has granted the
// bus) reuses the same pins through dma_*; it is inert until the board's
// /DIRECTION handshake (P21/K2) is verified on hardware.

`default_nettype none

module v11_mem (
    input  wire        clk,
    input  wire        reset_n,

    // CPU port, from the MPZ80 sequencer's bus cycle
    input  wire        mem_sel,     // a translated memory cycle in 0-1MB
    input  wire [19:0] addr,
    input  wire        read,        // bus_read
    input  wire        write,       // bus_write
    input  wire [7:0]  din,         // cpu_do
    output wire [7:0]  dout,        // cpu_di

    // DMA port (bus slave); see the header
    input  wire        dma_sel,
    input  wire [19:0] dma_addr,
    input  wire        dma_read,
    input  wire        dma_write,
    input  wire [7:0]  dma_din,
    output wire [7:0]  dma_dout,

    // Pins (3.3 V balls)
    output wire [18:0] sram_a,
    output wire        sram_oe_n,
    output wire        sram_we_n,
    output wire        sram_ce0_n,
    output wire        sram_ce1_n,
    output wire        p19_dir,
    inout  wire [7:0]  sram_d
);

    wire sel_rd = (mem_sel & read) | (dma_sel & dma_read);
    wire sel_wr = (mem_sel & write) | (dma_sel & dma_write);
    wire [19:0] a = dma_sel ? dma_addr : addr;

    // Read data: the SRAM (through U15 when DIR = 0).
    assign dout     = sram_d;
    assign dma_dout = sram_d;

    // Write data: drive the ball; U15 passes it to the SRAM.
    assign sram_d = sel_wr ? (dma_sel ? dma_din : din) : 8'hzz;

    assign sram_a    = a[18:0];
    assign sram_oe_n = ~(sel_rd | sel_wr);
    assign sram_we_n = ~sel_wr;
    assign sram_ce0_n = ~((sel_rd | sel_wr) & ~a[19]);
    assign sram_ce1_n = ~((sel_rd | sel_wr) &  a[19]);
    assign p19_dir   = sel_wr;

endmodule

`default_nettype wire
