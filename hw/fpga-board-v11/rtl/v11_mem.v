// v11_mem.v - the V1.1's 1 MB local main memory.
//
// Two 512Kx8 SRAMs in the onboard RAM0/RAM1 sockets (JEDEC DIP-32):
//   A0-A7    P15-1..8         (U33 B -> U33 A balls D16,F13,F11,J11,J12,L11,L14,M12)
//   A8-A15   P16-1..8         (U34 B -> U34 A balls R7,R6,J16,G15,F15,M10,N13,N14)
//   A16-A18  P65-1..3         (U13 B; U13 A1-A3 = B11,D9,D8)
//   /OE      P65-4            (U13 B4; U13 A4 = E9)
//   /WE      P5-16 / U22-9    (C8)  -> RAM0-29 and RAM1-29
//   /CE0     P5-27 / U22-6    (B9)  -> RAM0-22, A19 = 0
//   /CE1     P5-29 / U22-7    (B8)  -> RAM1-22, A19 = 1
//   D0-D7    P19-1..8         (N9,D14,C16,B14,E11,A14,A13,A12, through U15);
//             shared with the onboard CLOCK0 nwX287 AD0-AD7 and BUF0
//             boot-DIP buffer B1-B8.
//
// U13 is enabled A->B (P65_OE_n = 0, P65_DIR = 1).  U22 is left
// unpopulated; its A pins carry the same /WE, /CE0, /CE1 nets.
//
// The data bus goes through U15 because the SRAMs are 5 V and the raw
// FPGA balls are not 5 V tolerant.  U15's DIR is /FPGA_P19_DIR: 1 drives
// the SRAM (a write), 0 reads it.  The SRAMs are 25 ns parts, so the
// path is combinational; at the 4 MHz CPU clock the cycle has ~250 ns.
//
// The S-100 DMA port (a bus master reading or writing this memory while
// the FPGA has granted the bus) reuses the same pins through dma_*; the
// board's /DIRECTION handshake (P21/K2) still needs hardware proof.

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
