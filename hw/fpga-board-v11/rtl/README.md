# FPGA Board V1.1a - the FPGA design

The Quartus Prime project that makes the V1.1a a Micronix MPZ80: the
T80 CPU with the MPZ80 sequencer, 1 MB of local SRAM in the prototype
area, the 2 KB monitor ROM, the interrupt controllers and console, the
HDCA on the microSD, and the S-100 bus master.

    make                # quartus_sh --flow compile v11 -> output_files/v11.sof
    make program        # USB Blaster

Project files: `v11.qpf`, `v11.qsf` (all pin assignments), `v11.sdc`,
`mon447.mif` (the monitor image), `GNUmakefile`.

## The machine

The monitor in the ROM is **mon447**, the stock MPZ80/Wunderbus monitor.
Its ports are the Wunderbus set - group select 0x4F, the PIC from the
0x44/0x4C groups, the console as 8250 UART1, the uPD1990 clock at 0x4A,
and the HDCA at 0x50-0x53.  The plan's earlier SS1 section is therefore
*in addition to*, not instead of, the Wunderbus set: `mon447` cannot
talk to an SS1 port map.  Both sets are implemented, so:

- the ROM monitor boots and loads the kernel from the HDCA through the
  Wunderbus console and disk;
- once the kernel runs, its CompuPro SS1 probe also finds the SS1 pair
  at 0x70-0x73, the 8253 at 0x74/0x77, the MSM5832 at 0x7a/0x7b and the
  2651 at 0x7c-0x7f, and can use that profile.

The two 8259 pairs are independent; the CPU's INT is either one, and the
INTA vector is taken from the SS1 pair when it is asserting (the
unused pair stays masked after reset).  The 8250 (Wunderbus) and the
2651 (SS1) share the one FT231X.

Everything on the board runs from the module's 50 MHz oscillator.  The
PLL makes 4 MHz for the CPU (which is also the S-100 PHI via
`F_FPGA_PHI`); the S-100 CLOCK (pin 49) is the board's own 2 MHz can
through JP4 and is not driven by the FPGA.

## Files

| file | contents |
|---|---|
| `rtl/v11_top.v` | top level: clocks, CPU, sequencer, buses, device wiring |
| `rtl/v11_mem.v` | the 1 MB SRAM interface (P15/P16/P19/P11/P5/P8) |
| `rtl/hdca.v` | HDCA controller at 0x50-0x53, 1 KB buffer, seeks |
| `rtl/sd_spi.v` | microSD SPI block engine (CMD0/8/55/41/58, 17/24) |
| `rtl/spi_share.v` | shared SCLK/MOSI/MISO arbiter for the SD and DS1305 |
| `rtl/i8253.v` | SS1 8253 timer (32 Hz heartbeat) |
| `rtl/i2651.v` | SS1 2651 USART front end |
| `rtl/msm5832.v` | SS1 MSM5832 RTC, 13 BCD digits |
| `rtl/ss1_pic.v` | SS1 cascaded 8259 pair |
| `rtl/console_mux.v` | one UART backend for the 8250 and the 2651 |
| `rtl/dpram1k.vhd` | HDCA buffer, two clocks |
| `rtl/rom2k_v11.vhd` | 2 KB monitor ROM (mon447.mif) |

Shared with the V1.6 SBC tree (`../fpga-sbc/rtl`): `mpz80_seq.v`,
`i8259.v`, `mio_pic.v`, `i8250.v`, `upd1990.v`, `ds1305.v`,
`im0_call.v`, `uart.v`, `pll_4m.v`, `ram1k.vhd`, `t80_wrap.vhd`, and
the T80 core.

## Pin plan

All assignments are in `v11.qsf`; the ball map was verified against the
V1.1a netlist, the module's P1/P2 pinout, and the S100Computers demo
projects.  The S-100 interface uses the board's own `74LVC245` buffers:

- `F_A0-23` through U5/U6/U7, `F_D0-7` out through U4, `F_D8-15` in
  through U3, control through U20, status through U14;
- `F_DATA_HIGH_DIR = 0` (U3 reads the bus), `F_DATA_LOW_DIR = 1` (U4
  drives the bus), `F_DIRECTION_SET = 1` with the P21/K2 2-4 jumper
  fitted (master), `F_FPGA_MASTER_OE_n = 0`;
- `F_pHLDA`, `F_sINTA`, `F_S100_PHI`, `F_TMAx`, `F_SIXTN_n` are inputs
  on this board (U11 is a fixed B-to-A buffer); the FPGA does not drive
  them.  DMA into the local memory is therefore not enabled yet.

The prototype-area memory uses P15/P16 (addresses), P19 (data, through
U15) and the raw balls on P11/P5/P8; see `../README.md` for the wiring.

- SD: `SD_CLK`/`SD_MOSI`/`SD_MISO` are F_BAR0/1/2 and `SD_CS_n` is
  F_BAR3.  The microSD adaptor's nets are on P6 pins 2/4/6/8, so jumper
  P6-2..8 to P6-18/20/22/24.
- DS1305: shares the same three wires and uses F_BAR7 (P6-32) as /CS.
  The module is 3.3 V powered; wire it to P6-2/4/6 and P6-32.
- Console: the FT231X TXO/RXI to P6-12 (R8) / P6-10 (R9).
- VI0-VI7: P12 pins 1-8 (the U32 group).  The MultIO pair uses VI0/1/3/4;
  the SS1 pair uses all eight.

## Switches and boot

The switch register's top five bits are forced to 0 (the MPZ80 sense is
inverted), so mon447's `tstsw` always reaches `boothd` - the HDCA - as
the plan requires.  SW1-SW3 land in the low bits for future use; SW4 is
not in the register.  The pins have weak pull-ups.  The F_V0/F_V1
straps are not part of this design.

## The disk image

The HDCA is a raw image on the SD, M26-like geometry: 8 heads, 32
sectors/track, 244 tracks, 512-byte sectors.  Sector header
(head, track, sector, key) -> LBA = ((track*8) + head)*32 +
(sector - 1).  The controller's two-byte ring rotation on read is
reproduced (the boot address is the last two bytes of sector 0).
SDHC/SDXC cards use block addressing (CCS from CMD58), SDSC cards byte
addressing.  Format/mkfs on the card in the guest is not supported yet;
write a prepared image to the card.

## First bring-up

1. Build and program; watch the FT231X at 115200 8N1.
2. The monitor should banner immediately (the local page and ROM need
   no disk).  If not, check the 50 MHz ball (E16), B16 reset polarity
   and the console jumper.
3. The board's reset must be released; `F_BOARD_RESET_n` is B16.
4. The monitor's HDCA boot needs the SD jumpers and a card that
   initialises; the SD engine starts at 390 kHz and switches to 2 MHz.
5. LED bar: F_BAR0-3 and F_BAR7 carry the SD/RTC chip selects, so the
   bar flickers with disk activity.  That is expected.

## Resource use and known limits

The design fits the EP4CE10 with **no headroom**: 9,966 / 10,320 logic
elements (97%), 5,630 registers, 128 pins.  The T80 and the MPZ80
sequencer are most of it.  Further logic needs something removed or a
bigger device.

- Quartus reports "inferred latch" notes for `hdca.v`'s `psr`/`ssr`;
  the fitter places no latch cells and the registers are explicit in
  the clocked block.  Treat as a tool note, verify in simulation.
- No S-100 DMA: the V1.1 routes pHLDA/sINTA as inputs only, and the
  bus-direction override (P21/K2) has to be characterised before the
  FPGA can become a slave.  `v11_mem.v` has the DMA port stub.
- The MSM5832 is self-contained (starts 2026-01-01) rather than backed
  by the DS1305; the Wunderbus uPD1990 path does use the DS1305.
- `sMEMR`/status lines are driven only during real S-100 cycles; local
  memory cycles do not touch the bus.
