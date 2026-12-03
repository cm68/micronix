# FPGA Board V1.1a - the FPGA design

The Quartus Prime project that makes the V1.1a a Micronix MPZ80: the
T80 CPU with the MPZ80 sequencer, 1 MB of local SRAM in the prototype
area, the 2 KB monitor ROM, the interrupt controllers and console, the
HD-DMA on the microSD, and the S-100 bus master.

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
0x80 hdca/disk2.  They are the six bits of the 0x402 switch register,
which the FPGA straps with `BOOT_DIP`; the default is no boot (the
monitor).  The HD-DMA boot (0x10) is the one this machine uses.

The machine is the **System Support 1**: a properly CAS-cascaded pair
of 8259s at 0x70-0x73 (master IR0-6 = VI0-6 and IR7 = the slave;
slave IR0 = VI7, IR1 = the 8253, IR6/IR7 = the 2651), the 8253 at
0x74-0x77, the MSM5832 RTC at 0x7a-0x7b (backed by an nwX287
DS1287/BQ3285 module on the shared SRAM data bus), and the 2651 console
at 0x7c-0x7f.  The 2651 is wired straight to the CP2102N Friend; there is no
second front end.  The MultIO/Wunderbus set is not emulated: no 8250,
no group select, no uPD1990.  The HD-DMA at 0x54-0x55 is the one disk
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
| `rtl/hddma.v` | HD-DMA controller at 0x54-0x55, command block and DMA |
| `rtl/sd_spi.v` | microSD SPI block engine (CMD0/8/55/41/58, 17/24) |
| `rtl/spi_share.v` | SD SPI byte engine and clock divider (RTC side idle) |
| `rtl/i8253.v` | SS1 8253 timer (32 Hz heartbeat) |
| `rtl/i2651.v` | SS1 2651 USART front end |
| `rtl/msm5832.v` | SS1 MSM5832 RTC digit mirror, 13 BCD digits |
| `rtl/ds1287.v` | nwX287 (DS1287) bus master and calendar cache |
| `rtl/ss1_pic.v` | SS1 cascaded 8259 pair |
| `rtl/dpram1k.vhd` | HD-DMA/SD staging buffer, two clocks |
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
  drives the bus), `F_DIRECTION_SET = 1` with the P21 2-4 jumper
  fitted (master), `F_FPGA_MASTER_OE_n = 0`;
- `F_sINTA`, `F_S100_PHI`, `F_TMAx`, `F_SIXTN_n` are inputs on this
  board (U11 is a fixed B-to-A buffer).  pHLDA is now an **output**:
  lift U11 pin 3, remove the board's R1, drive the freed `/F_pHLDA`
  trace from **T15 (P7-10)**, and use **U17's unused channel (pin 9
  A8 → pin 11 B8)** to **JP2-1**, the /pHLDA edge net (no JP2 jumper).
  There is no pHLDA readback; the FPGA is the permanent master and
  always drives it.  The board's
  /DIRECTION is read back on **U22-8** (A7; P5-31 is the same net); the
  P21 2-4 jumper
  lets the FPGA flip the board to slave.  See `../proto-netlist.md`
  section 10 for the three bodges.  P5-2 is the buzzer.

The prototype-area memory ties at the 0.1" headers first — P15/P16
(A0–A15), P19 (D0–D7), P65 (A16–A18//OE), P56 (the controls) — then
the buffer DIPs (U33/U34/U15/U13/U22), then the 2 mm headers
(P5/P6/P11).  The RTC controls and console are on the 2 mm headers
(P11/P6); see `../README.md` for the wiring.

- SD: `SD_CLK`/`SD_MISO`/`SD_MOSI`/`SD_CS_n` no longer use the LED
  bar.  The adaptor's nets are on P6 pins 2/4/6/8; jumper P6-2 → P6-7
  (T11), P6-4 → P6-1 (N12), P6-6 → P6-9 (T10) and P6-8 → P11-10
  (P16).  Do not fit the P63 F_V0/F_V1 straps.  pHLDA is the T15
  (P7-10) output through the lifted U11-3 pad and U17's spare channel
  to JP2-1; R1 is out and JP2 is not fitted.
- Console: the CP2102N Friend's TXD/RXD to P6-12 (R8) / P6-10 (R9); the 2651 is
  the only front end.
- nwX287 RTC: the 24-pin module's AD0-AD7 share the SRAM data nets
  (the 5 V side of U15); /AS, /DS, R/W, /CS are on the **P11 even row**
  pins 2/4/6/8 (R12–R16).  U22 stays disabled; U13 is enabled for
  A16–A18//OE on P65-1..4 (DIP alternate U13 18–15).  The module is 5 V; the FPGA reaches it
  through U15 and holds the CPU while the bridge owns the bus.
- VI0-VI7: P12 pins 1-8 (the U32 group).  The SS1 pair uses all eight;
  the HD-DMA interrupt is ORed onto VI0 internally.

## Switch register and diagnostic selector

The MPZ80 switch register is the memory byte at **0x402 in supervisor
mode**, six defined bits (7-2):

| bit | value | boot class |
|---|---|---|
| 7 | 0x80 | hdca/disk2 |
| 6 | 0x40 | scsi |
| 5 | 0x20 | ide |
| 4 | 0x10 | hdcdma/disk3 |
| 3 | 0x08 | floppy (DJ-DMA/Disk 1) |
| 2 | 0x04 | multiuser after the single-user idle timeout |

The eight-position boot DIP (**SW3**) is on the P19 data bus through
a 74LS245 (**BUF0**).  SW3's common is GND; positions 1-8 drive BUF0
A1-A8, pulled to 5 V by **RPDIP** (10k x8).  BUF0: DIR (1) tied 5 V,
/OE (19) is **DIP_OE_n on P7-18 (K15)**, B1-B8 (18-11) drive P19
D0-D7.  **ROE** (10k) pulls /OE to 3.3 V so the buffer stays off while
the FPGA configures.  Position 1 = bit 0 ... position 8 = bit 7; a
switch ON reads 0 and OFF reads 1, so bits 2-7 are the monitor's
0x04/0x08/0x10/0x20/0x40/0x80.  The FPGA holds the CPU, enables BUF0,
waits for the RTC bridge to be idle, samples P19 through U15, and
latches the byte as the MPZ80 switch register.  The DIP is read at
reset; change it and reset to reboot with a different class.

The FPGA board's four-position **SW2** (P5-19/21/23/25) is not the
boot switch; it is the binary-encoded diagnostic selector for the LED
bar.  It is FPGA-side only: the CPU/Micronix sees the 0x402 strap,
never SW2.  ON = 1; all four ON = F = the console.  Once the first task
register is written it selects the source:

| code | bar shows |
|---|---|
| F | console: the last 2651 transmit byte (status byte before the first) |
| E | the task register (low nibble = task, 0 = supervisor; high = bank) |
| D | console |
| C | the last trap status |
| B | console |
| A | CPU bus state (m1/mreq/iorq/rd/wr/rfsh/halt/busak, asserted = lit) |
| 9 | A23-A16 |
| 8 | lamp test, 0xAA |
| 7 | console |
| 6 | the trap address register |
| 5 | the last console receive byte |
| 4 | interrupt state |
| 3 | the MPZ80 switch register as the monitor reads it |
| 2 | the raw SW2 pins (ON = lit) |
| 1 | SD state |
| 0 | all LEDs on |

Before that write the bar shows the monitor's status byte: 01 maps,
02 copy loop, 03 console probe, 04 SS1 probe, 05 SS1 console, 06 RAM
test, 07 RAM passed, 08 PIC init, 09 PIC done, 0D Wunderbus console,
EE no RAM.  The buzzer on P5-2 plays a constant 200 ms tone on every
task register write, pitched by the task nibble (16 chromatic tones);
remove JP15 to silence it.

## The disk image

The HD-DMA is a raw image on the SD with the m40 geometry: 8 heads,
17 sectors/track, 512-byte sectors.  LBA = (track*8 + head)*17 +
sector.  The command block carries the 24-bit DMA address and the
controller moves the sector to or from the local SRAM without the Z80
copying it.  There is no HDCA ring rotation.
SDHC/SDXC cards use block addressing (CCS from CMD58), SDSC cards byte
addressing.  Format/mkfs on the card in the guest is not supported yet;
write a prepared image to the card.

## First bring-up

1. Build and program; watch the CP2102N Friend at 115200 8N1.
2. The monitor should banner immediately (the local page and ROM need
   no disk).  If not, check the module's 50 MHz oscillator, the board
   reset polarity and the console wiring.
3. The board's reset must be released (`F_BOARD_RESET_n`).
4. The selector's HD-DMA boot needs the SD jumpers, a card that
   initialises, the 0x10 boot strap, and JP15 removed if the
   task-switch clicks are not wanted; the SD engine starts at 390 kHz
   and switches to 2 MHz.
5. LED bar: 0xA5 at reset (the FPGA is configured).  The monitor then
   walks the status codes 01-09 as it runs; all four SW2 positions on
   leaves it on F, the console mirror, so the signon appears.  From
   the first task register write the SW2 positions select the display
   source (see above); D9 is the board-active heartbeat.  The buzzer
   plays a 200 ms task-pitched tone on task register writes while JP15
   is fitted.

## Resource use and known limits

The design fits the EP4CE10 at **8,750 / 10,320 logic elements (85%)**,
4,432 registers, 142 pins and 65,536 of 423,936 memory bits (15%).
The T80 and the MPZ80 sequencer are most of it.  The exact-MPZ80 bank
mode (`EXT_PTE_BANK = 0`), the block-ROM selector, the SS1-only device
set and the nwX287 calendar are the current build; it leaves 1,570
logic elements free.

- The previous HDCA build fitted at 8,750 / 10,320 LEs (85%), leaving
  1,570 LEs.  The HD-DMA controller reuses the SD engine and 1 KB
  buffer and replaces the HDCA register/pointer logic, so the fit
  should stay inside that headroom; run a fit to confirm.
- S-100 DMA-in is implemented but not hardware-verified: the FPGA
  tri-states the master drivers on BUSAK, drives pHLDA (active high)
  from **T15 (P7-10)** through the lifted U11-3 pad and **U17's spare
  channel**, flips the board's /DIRECTION to slave through P21, and
  serves the card's memory cycles from the local SRAM.  The three
  bodges are in `../proto-netlist.md` section 10.  There is no pHLDA
  readback; P5-2 is the buzzer.
- The MSM5832 is a digit mirror of the nwX287 (DS1287): `ds1287` waits
  on UIP, reads the seven time registers (0x00/02/04/06/07/08/09) once
  a second, and sets register B's SET bit around a set-clock write
  (24-hour BCD).  The bridge owns the shared P19 bus, so it holds the
  CPU with WAIT and gates the SRAM's chip selects off; if no module
  answers the mirror keeps its reset values (2026-01-01) and does not
  advance.  The module's coin cell keeps the time across power-off.
- `sMEMR`/status lines are driven only during real S-100 cycles; local
  memory cycles do not touch the bus.
