# The FPGA Board V1.1a as a single-board SS1 Micronix machine

The S100Computers **FPGA Board V1.1a** (the 4-layer general FPGA board,
not the FPGA Z80 SBC), with the onboard 1 MB RAM sockets, 24-pin RTC
socket, USB-C CP2102N serial module and boot DIP/buffer, is a complete
Micronix machine on one board.  The FPGA
runs the MPZ80, the CompuPro SS1 support devices (two 8259s, the 8253,
the MSM5832 and the 2651), the HD-DMA controller on the microSD, and the
mon5.0 level 0 monitor and its level 1 boot selector from block ROM.
The S-100 bus stays available for the other disk controllers.

**Duplicate-module-pin caution (section 7):** the V1.1a is electrically
the V2's board at the module connector, but it routes some module pins
to two headers (the P5 odd row duplicates the P6; the P65 group is all
shared with P17/P19; the P11 odd row duplicates five P6 pins).  The
documented configurations avoid these.  The plan below uses each module
pin once; section 7 lists the duplicates and the allocation.

This is the V2 study's machine (`fpga-sbc-v2.md`) built on the older
board.  The reason to prefer it: no shield to fabricate.  The V1.1 has
the same WaveShare module, the same bidirectional S-100 buffers and the
same six level-shifted groups; the V1.1a carries the RAM, RTC, USB-C
serial and boot-DIP resources directly on its PCB alongside the 8-pin
headers and P5/P6 headers, instead of shield sockets.

The connection unit is the **WaveShare CoreEP4CE10 module**: its pins
come out on the 2 mm module headers (P5, P6, P11), the board's 0.1"
group headers (P12, P15, P16, P19, P65), and the JTAG header.  The FPGA package balls named in `v11.qsf` are inside the
module and are not access points; every build instruction uses the
header pin numbers.

## 1. What the V1.1 board provides

Netlist-verified from the V1.1a KiCad files:

| resource | V1.1a |
|---|---|
| FPGA | WaveShare CoreEP4CE10, EP4CE10F17C8 |
| S-100 address | U5/U6/U7, **A0–A23**, DIR `/DIRECTION`, OE `F_ADD_OE*` |
| S-100 data | U3/U4 LVC (`F_D0–F_D15`, high/low DIR/OE) + U8/U9 74LS245 5 V |
| S-100 control/status | U20 (DIR `/DIRECTION`), U14 (DIR `/DIRECTION`) |
| direction strap | P21 (`/DIRECTION`, `/F_DIRECTION_SET`) |
| level-shifted groups | P16/P15 out (U34/U33), P19/P65 in/out (U15/U13), P12/P17 in (U32/U22) |
| VI | P3/P13 VI0–VI7 routed on the PCB to P12/U32 (balls E10,F9,F8,E7,C6,A9,A8,E6); `/V_IN_0*`/`/V_IN_1*` + RR9 pull-ups, P63 jumpers still present |
| SD | P20 adaptor; the four SD signals on the P6 header |
| FPGA I/O breakout | P5/P6 (16×2 each) expose the module pins; P11 6×2 (the P11 pins) |
| onboard resources | RAM0/RAM1 1 MB SRAM sockets, CLOCK0 nwX287 RTC socket, MOD1 USB-C CP2102N Friend, SW3 boot DIP + BUF0 |
| not present | ATmega328, VGA display |

The V1.1's group pins differ from the V2's and overlap: P17 and P65
share L7/M8/K8/L9, P19 and P65 share T3–T6.  The P5/P6 headers expose
the same module pins directly at 3.3 V, so the memory's address and
control can be wired there and the overlaps do not bind.

## 2. The memory, the VI and the resource budget

The 1 MB is the same two ISSI IS61C5128AS-25TLI 512K×8 parts (25 ns,
5 V) on DIP-to-SMT adapters, plugged into the onboard RAM0/RAM1 DIP-32
sockets.

Using each duplicated module pin once (section 7), the V1.1's routed
pins for the whole machine are:

| function | pins | notes |
|---|---|---|
| A0–A7 | **P15** pins 1–8 (0.1") | DIP alternate U33 18–11 |
| A8–A15 | **P16** pins 1–8 (0.1") | DIP alternate U34 18–11 |
| D0–D7 | **P19** pins 1–8 (0.1") | DIP alternate U15 18–11 |
| A16–A18 | **P65** pins 1–3 (0.1") | DIP alternate U13 18–16 |
| /OE | **P65-4** (0.1") | DIP alternate U13-15 |
| /WE, /CE0, /CE1 | P5 16/27/29 = U22 9/6/7 | routed on board to RAM0/RAM1 |
| direction readback | U22-8 (A7) / P5-31 | see the DMA bodges |
| VI0–VI7 | **P12** pins 1–8 | the U32 input group; 16-pin ribbon from P3 |
| UART TX/RX | **P6** pins 12/10 | onboard MOD1 (CP2102N Friend, USB-C at top edge) |
| microSD | **P6-7/1/9** and **P11-10** | adaptor nets P6-2/4/6/8 jumped off the LED bar; P11-10 is /CS |
| nwX287 RTC | 8 AD on the SRAM data nets + 4 controls on **P11-2/4/6/8** (R12–R16) | 5 V module; the SRAM /CE and the module /CS are the data mux |
| switch register | **0x402**, supervisor; six bits (7–2) | onboard SW3 8-position boot DIP via BUF0/P19; ON reads 0, OFF reads 1; default no boot (monitor) |
| diagnostic selector | the on-board **SW2** (P5-19/21/23/25) | binary code, ON = 1; from the first task register write it selects the LED bar's source |
| debug LED bar | **F_BAR0–7** (P6 18/20/22/24/26/28/30/32) | D1–D8, active low; moved off the SD |
| buzzer | **P5-2** (ball D11) | SP1/Q1 through JP15; a constant 200 ms tone on task register writes, pitched by the task nibble |
| pHLDA | **T15** (P7-10, U11-3 lifted) | U17's spare channel (pin 9 → pin 11) to JP2-1; R1 out, no JP2 jumper; permanent master, always driven, no readback |

That is 31 memory + 8 VI + 2 UART + 4 SD + 4 RTC controls + 4 switches
= **53 new I/O** (the RTC's eight AD lines ride the SRAM data nets).
The V1.1's usable group pins are 40 distinct (P12 8, P15 8, P16 8,
P17∪P19∪P65 16), plus the P11 even-row pins and the P5/P6 extras
(SD 4, SW 4, F_V0/1 2, F_BAR 8, BOARD_RESET, P65_DIR); the S-100 bus
uses its own dedicated buffers on P7/P8 (A0–A23, DI/DO,
control/status) and is unaffected.  The allocation uses
the P11 even row pins 2/4/6/8 (R12–R16) for the RTC's four controls
(U22 stays disabled; U13 is enabled for A16–A18//OE on P65-1..4, DIP
alternate U13 18–15); the direction readback is P56 or U22-8; the
SD moved to the F_V0/F_V1/P65_DIR pins with /CS on P16, pHLDA is the
T15 output through the lifted U11-3 pad and U17's spare channel, and
the F_BAR4–7 are now part of the debug bar.

The FPGA is the only master of the SRAM (CPU port at the CPU rate;
the DMA port at the 6 MHz bus with the V1.1's bidirectional buffers,
as in `fpga-sbc-v2.md` sections 3 and 8).

## 3. The Adafruit CP2102N Friend and the SS1 2651

The adaptor is an **Adafruit CP2102N Friend** (PID 5335, ~30.8 × 18 mm),
now the onboard footprint **MOD1** at the top edge, USB-C overhanging
the board edge, with its 6-pin header routed to the board.  It is
**USB-powered**: the 5V and 3V pins are outputs (USB VBUS and the
onboard regulator), not rails — leave them unconnected.  Connect only
GND, TXD and RXD:

| Friend pin | board connection | use |
|---|---|---|
| GND | GND | common ground |
| TXD | P6 pin 12 / FPGA_R8 | module receive |
| RXD | P6 pin 10 / FPGA_R9 | module transmit |
| 5V, 3V | — | outputs; do not tie to board rails |
| CTS, RTS | — | not used |

P6-10/12 are the 2mm header pins.  The Friend's logic is 3.3 V (5 V
compliant), so it drives the P6 pins directly.

The FPGA implements the **SS1 2651** at 0x7c (data), 0x7d (status),
0x7e (mode), 0x7f (command): TxRDY 0x01, RxRDY 0x02; TXEN 0x01,
RXEN 0x04; the transmitter stays enabled.  TxRDY is the slave 8259's
IR6 and RxRDY its IR7.  A small UART engine (shift register + baud
divider from the 50 MHz module clock) carries the bytes to P6-10/12; the
2651 has no baud register, so the engine runs at a fixed rate matched
to the host's CP2102N setting (e.g. 115200), and the TxRDY/RxRDY
handshake is independent of it.

This is the machine's only console: with no Wunderbus 8250 fitted,
mon5.0's `findwb` fails, `findss1` answers, and both the monitor's
polled `condrv` and the kernel's SS1 tty use the 2651.

## 4. The rest of the SS1 set

**Boot path note.** The ROM is mon5.0 in two parts: the 2 KB level 0
monitor and the 4 KB level 1 boot selector.  Level 0 probes the console
(Wunderbus first, SS1 second), finds no 8250, leaves `concon`=1 and the
2651's `condrv` in the on-board 1 KB, and, when a boot bit is set,
copies the selector from physical 0xFF0000 down to 0x0F000 and runs it.
The selector probes the enabled disk classes and boots the first that
answers; the 0x402 switch-register strap selects the class.  The
machine is the SS1 set only - the MultIO/Wunderbus devices are not
emulated.  The selector
is a block ROM at the 0xFF0000 bank, decoded locally; no S-100 cycle is
made there.


- **The 8259 pair** at 0x70/0x71 (master) and 0x72/0x73 (slave),
  CAS-cascaded, master IR7 the cascade; master IR0–IR6 = VI0–VI6,
  slave IR0 = VI7, IR1 the 8253, IR6/IR7 the 2651.  The kernel's
  built-in SS1 probe finds it; all eight VI lines are sources.
- **The 8253** at 0x74/0x77: counter 0, 62500 counts of a 2 MHz
  reference = 32 Hz, which `mio.s` divides to the 8 Hz tick.  Count
  the FPGA's own 2 MHz (the PLL output or a divider), CPU-rate
  independent.
- **The MSM5832 RTC** at 0x7a/0x7b: thirteen BCD digits addressed a
  digit at a time, backed by the **nwX287** below.  The FPGA waits on
  UIP, reads the seven DS1287 time registers once a second and mirrors
  them onto the digits; a guest set-clock writes them back with
  register B's SET bit around the sequence.  The module supplies the
  year, which the kernel's `ss1_rtcinit` reads.
- **The nwX287** (NecroWare DS1287/DS12887 drop-in, Benchmarq BQ3285ES
  and a CR1220/CR1225 cell) in a 24-pin socket.  Its AD0-AD7 bus
  shares the SRAM data nets on the 5 V side of U15: the SRAM's /CE is
  high during the access and the module's /CS selects it, so the chip
  selects are the data mux.  /AS, /DS, R/W and /CS are on the P11
  even row pins 2/4/6/8 (R12–R16), routed to the onboard CLOCK0 socket.
  The module is 5 V; MOT is grounded for Intel mode, /RST is pulled up
  to 5 V through R4, and INT/SQW are unused.
  The bridge holds the CPU and gates the SRAM off while it owns P19.
- **The HD-DMA** at 0x54–0x55, command-block and DMA based, backed by
  the microSD on the onboard P20 adaptor.  The adaptor's four nets are on
  P6-2/4/6/8; they are jumped to P6-7 (CLK, T11), P6-1 (DO/MISO, N12),
  P6-9 (DI/MOSI, T10) and P11-10 (CS, P16) so the LED bar is free for
  debug.  Do not fit the P63 F_V0/F_V1 straps.
  mon5.0 boots the HD-DMA with the 0x10 boot bit (SW3 position 5 OFF; ON reads 0, OFF reads 1).
- **The monitor** mon5.0: the 2 KB level 0 monitor in `rom2k_v11`
  (a MIF from `mon500.bin`) and the 4 KB level 1 boot selector in
  `rom4k_sel` (a MIF from `l1boot.bin`), decoded at the 0xFF0000 bank.

## 5. The complete machine

The board with its onboard RAM0/RAM1 memory, MOD1 CP2102N USB-C serial,
CLOCK0 nwX287 RTC, SW3 boot DIP/BUF0, microSD adaptor and SW2 diagnostic
selector is the whole machine:

- MPZ80 CPU, MMU, trap and task engine (`mpz80_seq.v`);
- 1 MB main memory (the two SRAMs);
- the SS1 PIC pair, 8253, MSM5832 and 2651;
- the HD-DMA disk on the SD;
- the mon5.0 level 0 monitor and level 1 selector in block ROM;
- the S-100 bus master for the other controllers (DJ-DMA, NCR, IDE),
  with the V1.1's bidirectional buffers, so DMA to the onboard memory
  works as it does on the V2.

The kernel is loaded by mon5.0 (level 0, then the level 1 selector)
from the HD-DMA; once running, its SS1 probe attaches the set.  The disk
driver is the existing `sys/mw.c`; no new kernel driver is needed.  The hwsim's
SS1 and HD-DMA models (`d1/ss1.c`, `d1/hddma.c`) already exist; add the
board profile that maps the SD image and the USB-UART stream, as
`fpga-sbc-v2.md` section 10.6 describes.

## 6. Build plan

1. The onboard resources are already placed and routed in
   `s100-fpga-v1/FPGA Board.kicad_pcb`: RAM0/RAM1 sockets, CLOCK0 RTC
   socket, MOD1 CP2102N Friend, SW3 boot DIP + BUF0, RN1/R4/R5 and the
   decoupling.  The old point-to-point proto instructions remain in
   `fpga-board-v11/proto-netlist.md` as historical reference only.
2. VI0–VI7 are now routed directly on the PCB to P12/U32, so the old
   P3→P12 ribbon is not required.  If the open-collector lines need
   board-side pull-ups, rely on the backplane pull-ups or add RPVI.
3. Fit the CP2102N Friend in MOD1; it is USB-powered.  Implement the
   2651 and the UART engine; prove the monitor's console.
4. Implement the HD-DMA and the SD block engine on the SD pins (they
   are already wired to the P20 adaptor); boot the mon5.0 selector and
   the HD-DMA from the SD.
5. Fit the nwX287 in CLOCK0 (controls on P11-2/4/6/8, 5 V); prove the
   MSM5832 mirror with `ss1_rtcinit`/`ss1_rtcwrite` and the year digits.
6. Implement the SS1 PIC pair, the 8253 and the eight VI inputs; run
   the kernel's attach/tickle test on all eight lines.
7. Full boot from the SD, then the S-100 controller DMA tests (the
   three DMA-in bodges are in `fpga-board-v11/proto-netlist.md`
   section 10).

## 7. Duplicate module-pin routings (investigation)

**Status: fixed in the working KiCad board/schematic and `v11.qsf`.**  The
board was split so each module-ball net has a single connector pin and the
groups no longer overlap: P19 D3–D7 moved to P5 balls B14/E11/A14/A13/A12,
P65 A1–A4 moved to P5 balls B11/D9/D8/E9 (P65 A5–A8 grounded), P17 stays on
P6 balls L9/K8/M8/L7 plus B9/B8/A7/C8, and P11 odd pins now expose freed
balls T6/T5/T7/T4/T3/C9.  The original investigation follows for history.

The module-pin names here (T3, L7, ...) are the WaveShare module's
pins; they are not access points.  The build uses their header
instances (P5/P6/P11/P65); see `fpga-board-v11/proto-netlist.md`.

The V1.1a's module connector (`P7`/`P8`) and its S-100 interface are
the **same nets as the V2** — verified pin for pin (P7 19-51, the
address/data/control group, P5/P6).  The defect is not the module
pinout; it is that several module pins are routed **twice**:

- **The P5 odd row duplicates the P6.**  T3, T4, T5, T6, T7, L7, L9,
  K8 and M8 each appear on both 16×2 headers (`FPGA_T7` is P5-1 and
  P6-15, plus P11-5 and U15-5).  The V2 fixed this by giving P5 the
  P17/P11 pins (B14,E11,A14,E9,A13,D8,A12,B11,D9) and P6 the
  P19/P65 pins.

  This is a **board-level tie**: the two module pins are on the same
  copper, so the module has two pins on one net and **only one of them
  may be an output** — the other must be an input or unused, or the
  two drivers contend.  `FPGA_T6` is the concrete case: P5-3 and
  P6-17 are the two module pins (plus U13-9 and U15-6); drive it from
  one header and leave the other undriven.
- **The P65 group is entirely shared.**  Its eight pins L7, M8, K8,
  L9, T3, T4, T5, T6 are the P17 group's four (L7,M8,K8,L9) plus the
  P19 group's four (T3–T6), so the P17/U22 and P19/U15 buffers and
  the P65/U13 buffer all see the same module pins.  The V2 re-assigned
  P17 and P19 to different pins, giving its six groups 48 distinct
  signals; the V1.1 has 32.
- **The P11 odd row duplicates pins.**  R9, R8, T7, T8, T9 (P11
  pins 1/3/5/7/9) are the same nets as P6 pins 10/12/15/13/11, and
  F16 (P11-11) is the same net as P7-26.  The even row is the five
  spare module pins R12, R13, R14, R16, P16 (nets N779–N782, N777)
  plus 3.3 V on pin 12.  No two P11 pads are shorted to each other.

Everything else — the S-100 bus, the P16/P15 outputs, the P12 and
P19 groups, the P5 even row (the P17/P12 pins) and the P6 — is the
V2's wiring and is correct.  That is why the site's documented
configurations work: they use the non-duplicated pins.

### Workaround

Use each module pin once.  A workable allocation for this machine:

- **P15** (outputs) A0-A7, **P16** (outputs) A8-A15, **P19** D0-D7,
  **P12** (inputs) VI0-VI7.  These groups' pins are on the module
  (P7/P8/P6) and do not overlap.
- A16-A18 and /OE at **P65** pins 1–4 (0.1"; DIP alternate U13
  18–15); /WE and the two chip selects at **P56** (0.1") or the
  **U22** DIP.  The P17 *header* is input-only.
- The UART TX/RX from **P6** pins 12/10.
- Leave the **P65** group's T3–T6 half and the P11 odd row's UART
  pins alone.  The RTC's four controls are taken from the **P11 even
  row** pins 2/4/6/8 (R12–R16); U22 stays disabled, and U13 is enabled
  for A16–A18//OE.
- The P5 even row (the P17/P12 pins) is otherwise spare.
- If a shared pin is needed in two groups, enable only one group's
  buffer at a time.
- For every duplicated net, configure the **second tied module pin as
  an input or leave it unused**; never assign it an output.  The P17
  buffer (U22) stays disabled; U13 (P65) is enabled for the A16–A18//OE
  outputs.

The board works as the documented configurations do; the single-board
plan above simply avoids the duplicated pins.  A continuity check of
any shared module pin against its two headers confirms the duplication on a
given PCB.

## 8. Open items

- The P19 data group's direction and OE: U15 DIR is the FPGA's
  `/FPGA_P19_DIR` and OE its `/FPGA_P19_OE*`; confirm both polarities
  against the data direction.  The proto wiring uses only P19's eight
  pins.
- The DMA-in bodges (`fpga-board-v11/proto-netlist.md` section 10):
  P21 2-4, **U11 pin 3 lifted** and **R1 removed**, with T15 (P7-10)
  driving the freed /F_pHLDA pad into **U17 pin 9** and **U17 pin 11**
  to **JP2-1** (the /pHLDA edge net, no JP2 jumper), P56 or U22-8 →
  /DIRECTION, and a 10 kΩ pull-down on U17 pin 9.  pHLDA is active
  high and driven only by the permanent master; there is no readback.
  P5-2 is the buzzer.
- Verify the nwX287 bridge: the UIP check, the 1 Hz read, the SET-bit
  write-back (all seven time registers including the year), and that
  the CPU WAIT and SRAM chip-select gating never collide with a
  half-finished CPU memory cycle.
- The switch-register strap's values and the mon5.0 selector policy:
  only bit 4 set (0x10) boots the HD-DMA, and no bits enters the
  monitor.  The 0x10 class probes the HD-DMA first.
- The FPGA pin plan must hold **U22's /FPGA_P17_OE* high** whenever
  the P5 pins 16/27/29/31 are outputs: those four pins are also U22's
  A side, and enabling that buffer would contend with the memory
  control signals.  These four are header pins, not package balls.
