# FPGA Board V1.1a - the FPGA design

The Quartus Prime project that makes the V1.1a a Micronix MPZ80: the
T80 CPU with the MPZ80 sequencer, 1 MB of local SRAM in the prototype
area, the 2 KB monitor ROM, the interrupt controllers and console, the
HDCA on the microSD, and the S-100 bus master.

    make                # quartus_sh --flow compile v11 -> output_files/v11.sof
    make program        # USB Blaster

Project files: `v11.qpf`, `v11.qsf` (all pin assignments), `v11.sdc`,
`mon500.mif` and `l1boot.mif` (the level 0 monitor and the level 1
selector), `GNUmakefile`.

## The machine

The ROM is **mon5.0**: `mon500.bin` is the 2 KB level 0 monitor and
`l1boot.bin` is the 4 KB level 1 boot selector.  The level 0 monitor
probes the machine's console, leaves `concon`/`condrv` in on-board RAM
at 0x132/0x134, and, when a boot bit is set, copies the selector from
the 0xFF0000 socket page down to 0x0F000 and runs it.  There is no
Wunderbus 8250 here, so `findwb` fails and `findss1` answers; the
console driver is the SS1 2651.  The selector is a block ROM:
`ext_sel` decodes the 0xFF bank locally, so that copy makes no S-100
cycle.  See `stand/roms/mon500.s` and `l1boot.s`.

The selector's boot policy uses the software-defined switch bits:
0x04 multiuser, 0x08 floppy, 0x10 hdcdma/disk3, 0x20 ide, 0x40 scsi,
0x80 hdca/disk2.  The board exposes four on the boot DIP (SW1-SW4):
multiuser, floppy, hdcdma/disk3 and hdca/disk2; IDE and SCSI are tied
off.  The HDCA boot is the one this machine uses.

The machine is the **System Support 1**: a properly CAS-cascaded pair
of 8259s at 0x70-0x73 (master IR0-6 = VI0-6 and IR7 = the slave;
slave IR0 = VI7, IR1 = the 8253, IR6/IR7 = the 2651), the 8253 at
0x74-0x77, the MSM5832 RTC at 0x7a-0x7b (backed by an nwX287
DS1287/BQ3285 module on the shared SRAM data bus), and the 2651 console
at 0x7c-0x7f.  The 2651 is wired straight to the CP2102N Friend; there is no
second front end.  The MultIO/Wunderbus set is not emulated: no 8250,
no group select, no uPD1990.  The HDCA at 0x50-0x53 is the one disk
controller.

The sequencer is built with `EXT_PTE_BANK = 0`, the exact MPZ80: A20-A23
come from the task register's high nibble.  mon5.0's selector copy banks
with the task register, and `hwsim/d1/mpz80.c` translates the same way.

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
| `rtl/spi_share.v` | SD SPI byte engine and clock divider (RTC side idle) |
| `rtl/i8253.v` | SS1 8253 timer (32 Hz heartbeat) |
| `rtl/i2651.v` | SS1 2651 USART front end |
| `rtl/msm5832.v` | SS1 MSM5832 RTC digit mirror, 13 BCD digits |
| `rtl/ds1287.v` | nwX287 (DS1287) bus master and calendar cache |
| `rtl/ss1_pic.v` | SS1 cascaded 8259 pair |
| `rtl/dpram1k.vhd` | HDCA buffer, two clocks |
| `rtl/rom2k_v11.vhd` | 2 KB level 0 monitor ROM (mon500.mif) |
| `rtl/rom4k_sel.vhd` | 4 KB level 1 boot selector (l1boot.mif), the 0xFF0000 bank |

Shared with the V1.6 SBC tree (`../fpga-sbc/rtl`): `mpz80_seq.v`,
`i8259.v`, `im0_call.v`, `uart.v`, `pll_4m.v`, `ram1k.vhd`,
`t80_wrap.vhd`, and the T80 core.

## Pin plan

All assignments are in `v11.qsf` (FPGA package pin names); the map was
verified against the V1.1a netlist, the WaveShare module pinout, and the
S100Computers demo projects.  The connection unit is the module's 2 mm
headers, not the package.  The S-100 interface uses the board's own `74LVC245` buffers:

- `F_A0-23` through U5/U6/U7, `F_D0-7` out through U4, `F_D8-15` in
  through U3, control through U20, status through U14;
- `F_DATA_HIGH_DIR = 0` (U3 reads the bus), `F_DATA_LOW_DIR = 1` (U4
  drives the bus), `F_DIRECTION_SET = 1` with the P21/K2 2-4 jumper
  fitted (master), `F_FPGA_MASTER_OE_n = 0`;
- `F_sINTA`, `F_S100_PHI`, `F_TMAx`, `F_SIXTN_n` are inputs on this
  board (U11 is a fixed B-to-A buffer).  pHLDA is an input too (U11
  reads it), so the grant is driven from the **P5-2 header pin** as the
  permanent master's active-high pHLDA, and the board's /DIRECTION is
  read back on **P5-31** (the spare); the P21/K2 2-4 jumper lets the
  FPGA flip the board to slave.  See `../proto-netlist.md` section 10
  for the three bodges.

The prototype-area memory uses P15/P16 (addresses), P19 (data, through
U15) and the 2mm header pins on P11/P5/P6; see `../README.md` for the
wiring.

- SD: `SD_CLK`/`SD_MOSI`/`SD_MISO` are F_BAR0/1/2 and `SD_CS_n` is
  F_BAR3.  The microSD adaptor's nets are on P6 pins 2/4/6/8, so jumper
  P6-2..8 to P6-18/20/22/24.
- Console: the CP2102N Friend's TXD/RXD to P6-12 (R8) / P6-10 (R9); the 2651 is
  the only front end.
- nwX287 RTC: the 24-pin module's AD0-AD7 share the SRAM data nets
  (the 5 V side of U15); /AS, /DS, R/W, /CS are on **P5-17/15/13/11**
  (also P6-31/29/27/25), with the
  U13/U22 buffers disabled.  The module is 5 V; the FPGA reaches it
  through U15 and holds the CPU while the bridge owns the bus.
- VI0-VI7: P12 pins 1-8 (the U32 group).  The SS1 pair uses all eight;
  the HDCA interrupt is ORed onto VI0 internally.

## Switches and boot

SW1-SW4 (P5-19/21/23/25) are the boot DIP.  The MPZ80 register is
negated - a switch that is on reads as a clear bit - so a boot class is
enabled with its position **off**:

| DIP | register bit | boot class |
|---|---|---|
| SW1 | 0x04 | multiuser after the single-user idle timeout |
| SW2 | 0x08 | floppy (DJ-DMA/Disk 1) |
| SW3 | 0x10 | hdcdma/disk3 |
| SW4 | 0x80 | hdca/disk2 |

IDE (0x20) and SCSI (0x40) are tied off.  Leave only SW4 off for the
HDCA boot; all four on reads a zero register and mon5.0 enters the
monitor.  The pins have weak pull-ups.  The F_V0/F_V1 straps are not
part of this design.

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

1. Build and program; watch the CP2102N Friend at 115200 8N1.
2. The monitor should banner immediately (the local page and ROM need
   no disk).  If not, check the module's 50 MHz oscillator, the board
   reset polarity and the console wiring.
3. The board's reset must be released (`F_BOARD_RESET_n`).
4. The selector's HDCA boot needs the SD jumpers and a card that
   initialises; the SD engine starts at 390 kHz and switches to 2 MHz.
5. LED bar: F_BAR0-3 carry the SD chip selects, so the bar flickers
   with disk activity.  That is expected.

## Resource use and known limits

The design fits the EP4CE10 at **8,499 / 10,320 logic elements (82%)**,
4,342 registers, 133 pins and 65,536 of 423,936 memory bits (15%).
The T80 and the MPZ80 sequencer are most of it.  The exact-MPZ80 bank
mode (`EXT_PTE_BANK = 0`), the block-ROM selector, the SS1-only device
set and the nwX287 calendar are the current build; it leaves 1,821
logic elements free.

- Quartus reports "inferred latch" notes for `hdca.v`'s `psr`/`ssr`;
  the fitter places no latch cells and the registers are explicit in
  the clocked block.  Treat as a tool note, verify in simulation.
- S-100 DMA-in is implemented but not hardware-verified: the FPGA
  tri-states the master drivers on BUSAK, drives pHLDA (active high)
  from the P5-2 header pin, flips the board's /DIRECTION to slave
  through P21/K2,
  and serves the card's memory cycles from the local SRAM.  The three
  bodges are in `../proto-netlist.md` section 10.
- The MSM5832 is a digit mirror of the nwX287 (DS1287): `ds1287` waits
  on UIP, reads the seven time registers (0x00/02/04/06/07/08/09) once
  a second, and sets register B's SET bit around a set-clock write
  (24-hour BCD).  The bridge owns the shared P19 bus, so it holds the
  CPU with WAIT and gates the SRAM's chip selects off; if no module
  answers the mirror keeps its reset values (2026-01-01) and does not
  advance.  The module's coin cell keeps the time across power-off.
- `sMEMR`/status lines are driven only during real S-100 cycles; local
  memory cycles do not touch the bus.
