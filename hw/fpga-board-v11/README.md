# FPGA Board V1.1a — prototype-area layout

The parts the V1.1a needs beyond the bare board, placed in the P22–P62
prototyping field (board coordinates x 175–270 mm, y 37–147 mm):

| file | contents |
|---|---|
| `proto-layout.png` | placement and wiring drawing (board millimetres) |
| `proto-netlist.md` | **the point-to-point build netlist** (every wire) |
| `draw_proto_layout.py` | the script that draws the layout (PIL; host-run) |
| `README.md` | this file: power, placement, rules |
| `FLASH.md` | programming the module's EPCS16 (the persistent image) |

Header coordinates below are the pad bounding boxes in the V1.1a KiCad
board; the proto holes are on a 2.54 mm grid, so place each part on the
nearest holes.  The SRAM sockets are 32-pin DIP-32 W15.24 mm (rows 6
holes apart, 16 pins at 2.54 mm per row); the nwX287 socket is 24-pin,
same 15.24 mm rows, 12 pins per row.  **Build from
`proto-netlist.md`** — this file gives the rules and the pin maps.

FPGA connections land on the board's headers in this order: the
**0.1" headers** (P12, P15, P16, P19, P65; P56 is the free 2x13),
then the buffer DIPs, then the **2 mm module headers** (P5, P6, P11).
The named board pads (P13, P21, JP2, R1) and the JTAG header are also
access points.  The FPGA package balls named in `v11.qsf` are internal
to the module and are not access points.

## Power in the proto field

The proto area's only wired power is the **P33** 2×20 header across its
top edge (y ≈ 38–40 mm):

| P33 pin | rail | position (mm) |
|---|---|---|
| 1 | GND | 177.8, 40.1 |
| 2 | 3.3 V | 177.8, 37.6 |
| 40 | 5 V | 226.0, 37.6 |

All other P33 pins are free tie points.  P61, P62 and P43 are unconnected
2×13 strips inside the field; use them only as tie points.  There is no
power rail through the field — run 5 V, 3.3 V and GND from P33 along the
top, with the decoupling at the sockets.

**The SRAMs are 5 V parts; power them from P33-40.**  The module's
2 mm header pins are 3.3 V and not 5 V tolerant, so no SRAM output may
reach a raw header pin: the data bus is wired to P19 (buffered by U15)
only.

## Placement

| ref | part | position (mm, top-left) | notes |
|---|---|---|---|
| RAM0 | DIP-32 socket, IS61C5128AS-25TLI on a 1.27 mm adapter | 178.0, 101.0 | 512K×8, 5 V; /CE = /CE0; memory band |
| RAM1 | DIP-32 socket, IS61C5128AS-25TLI on a 1.27 mm adapter | 178.0, 121.0 | /CE = /CE1; 1 MB total; memory band |
| CLOCK0 | 24-pin DIP socket, nwX287 module | 178.0, 81.0 | BQ3285 RTC, beside RAM0 |
| VICONN | 2×8 IDC box header | 243.0, 58.0 | VI ribbon landing |
| RPVI | 10 kΩ ×8 bussed SIP-9 | 243.0, 72.0 | VI pull-ups to 3.3 V |
| CP2102N | Adafruit CP2102N Friend (30.8 × 18 mm) | 230.0, 29.0 | USB-C over the top edge; SS1 2651 console |
| RRST | 10 kΩ | 240.0, 120.0 | nwX287 /RST pull-up to 5 V |
| CAP0, CAP1 | 0.1 µF | 240.0, 100.0 / 245.0, 100.0 | memory-band 5 V decoupling |
| CAP2 | 0.1 µF | 250.0, 100.0 | memory-band 5 V decoupling |
| CAP3 | 10 µF | 255.0, 100.0 | bulk, 5 V |
| CAP4 | 0.1 µF | 260.0, 100.0 | memory-band 5 V decoupling |
| BUF0 | 74LS245 | 178.0, 66.0 | boot DIP buffer onto P19 |
| SW3 | 8-position DIP | 178.0, 51.0 | boot DIP, common GND |
| RPDIP | 10 kΩ ×8 SIP-9 | 178.0, 44.0 | DIP pull-ups to 5 V |
| ROE | 10 kΩ | 222.0, 69.0 | BUF0 /OE pull-up to 3.3 V |

Do not overlap P61/P62 (y 53.4–64.1) or P43 (y 137.8–143.1); the table
above stays clear of them.

## The six group headers and their fixed direction

The V1.1's group '245s have DIR strapped on the board, so the direction
is not a choice:

| header | '245 | direction | use |
|---|---|---|---|
| P15 pins 1–8 | U33 | out (DIR = 3.3 V) | A0–A7 |
| P16 pins 1–8 | U34 | out (DIR = 3.3 V) | A8–A15 |
| P19 pins 1–8 | U15 | bidirectional (DIR/OE from FPGA) | D0–D7 |
| P12 pins 1–8 | U32 | in (DIR = GND) | VI0–VI7 |
| P17 pins 1–4 / 5–8 | U22 | in (DIR = GND) | unused; see below |
| P65 | U13 | A→B (DIR high) | A16–A18, /OE (buffered) |

**U22 (P17) stays disabled** — this build leaves the socket empty, and
the FPGA holds `P17_OE_n` high regardless; do not wire the P17 header.
The socket's A side is the module nets, so its pins are usable wire
points:

| U22 pin | A | signal | also at |
|---|---|---|---|
| 2 | A1 | /OE | P5-11 |
| 3 | A2 | A18 | P5-13 |
| 4 | A3 | A17 | P5-15 |
| 5 | A4 | A16 | P5-17 |
| 6 | A5 | /CE0 | P5-27 |
| 7 | A6 | /CE1 | P5-29 |
| 8 | A7 | /DIRECTION | P5-31 |
| 9 | A8 | /WE | P5-16 |

Pin 1 (DIR) is grounded, 10 is GND, 19 (`P17_OE_n`) is held high and
20 is 3.3 V.  The B side (pins 18–11) is P17 pins 1–8 and is unused.

**U13 (P65) is enabled as an A→B buffer** for A16–A18 and /OE:
`P65_OE_n` (B12, P5-8) is low and `P65_DIR` (N12, P6-1) is high.
U13 B1–B4 (pins 18–15) are the buffered outputs — solder there; the
P65 header pins 1–4 are the same nets.  P65 pins 5–8 mirror D7–D4 and
must be left unconnected.

The eight P12 pins are therefore **inputs** and must not be assigned
as outputs in the FPGA pin plan.  U22 pins 2–5 are A16–A18//OE and
pins 6–9 are /CE0, /CE1, /DIRECTION and /WE; do not land A16–A18//OE
on both P65 (or U13 pins 18–15) and U22 pins 5/4/3/2, or U13's input
and output nets are shorted.

## Memory wiring

### Address, control, data

| net | first choice (0.1" header) | next (DIP) | last (2 mm) |
|---|---|---|---|
| A0–A7 | **P15** pins 1–8 | U33 pins 18→11 | — |
| A8–A15 | **P16** pins 1–8 | U34 pins 18→11 | — |
| A16 | **P65-1** | U13-18 (B1) | — |
| A17 | **P65-2** | U13-17 (B2) | — |
| A18 | **P65-3** | U13-16 (B3) | — |
| /OE | **P65-4** | U13-15 (B4) | — |
| /WE | **P56** (2x13, free) | U22-9 (A8) | P5-16 |
| /CE0 | **P56** | U22-6 (A5) | P5-27; RAM0 when A19 = 0 |
| /CE1 | **P56** | U22-7 (A6) | P5-29; RAM1 when A19 = 1 |
| direction readback | **P56** | U22-8 (A7) | P5-31; see the DMA bodges |
| D0–D7 | **P19** pins 1–8 | U15 pins 18→11 | — |

Tie-in order: **0.1" headers first** (P15, P16, P19, P65; P56 is the
free 2x13 beside the RAMs), **buffer DIPs next**, **2 mm headers last**
(P5, P6, P11).  U33/U34/U15/U13 are populated; U22 is left empty.  P56
is unconnected on the stock board — bring the four controls to it and
record the pin assignment, or leave them on the U22 DIP.

A19 is decoded inside the FPGA into /CE0 and /CE1; the 512K×8 parts have
no A19 pin.

### Socket pin map (JEDEC 512K×8, both sockets)

| pin | net | pin | net | pin | net | pin | net |
|---|---|---|---|---|---|---|---|
| 1 | A18 | 9 | A3 | 17 | DQ3 | 25 | A11 |
| 2 | A16 | 10 | A2 | 18 | DQ4 | 26 | A9 |
| 3 | A14 | 11 | A1 | 19 | DQ5 | 27 | A8 |
| 4 | A12 | 12 | A0 | 20 | DQ6 | 28 | A13 |
| 5 | A7 | 13 | DQ0 | 21 | DQ7 | 29 | /WE |
| 6 | A6 | 14 | DQ1 | 22 | /CE0 on RAM0, /CE1 on RAM1 | 30 | A17 |
| 7 | A5 | 15 | DQ2 | 23 | A10 | 31 | A15 |
| 8 | A4 | 16 | GND | 24 | /OE | 32 | 5 V |

DQ0–DQ7 connect to P19 pins 1–8.  GND to P33-1, 5 V to P33-40; 0.1 µF
at each socket's pin 32 and 10 µF bulk.

### Chip-select decode

```
/CE0 = !A19          (RAM0, 0x00000-0x7FFFF)
/CE1 =  A19          (RAM1, 0x80000-0xFFFFF)
```

## VI wiring

- VICONN even pins 2,4,...,16 are VI0–VI7; **wire them to P12 pins 1–8**
  (VICONN-2 → P12-1 = VI0, ..., VICONN-16 → P12-8 = VI7).
- RPVI pins 1–8 sit on VI0–VI7, pin 9 on 3.3 V (P33-2).
- The 16-pin cable: P3 pins 2,4,...,16 are the same VI0–VI7 nets.  Use
  the cable's even contacts only at the P3 end — **do not ground or
  connect VICONN's odd pins to P3's odd pins**: P3-1/15 are /V_IN_0/1 and
  P3-3..13 are the RR9 pull-up commons.  VICONN's odd pins are local GND.
- P12 is the U32 input group; nothing may drive it from the FPGA side.

## Console (Adafruit CP2102N Friend)

The Friend is **USB-powered**: its 5V and 3V pins are outputs (USB
VBUS and the onboard regulator), not rails — do not tie them to the
proto supply.  It sits at the top edge, USB-C outward, with the
labeled 6-pin header toward the proto area.

| Friend pin | to | note |
|---|---|---|
| GND | P33-1 | common ground |
| TXD | P6-12 (R8) | the module's receive |
| RXD | P6-10 (R9) | the module's transmit |
| 5V, 3V | — | outputs; leave unconnected |
| CTS, RTS | — | not used |

P6-10/12 are the 2mm header pins.  The Friend's logic is 3.3 V (5 V
compliant).

## RTC (nwX287 24-pin module, on the SRAM data bus)

Fit a **NecroWare nwX287** — a DS1287/DS12887 drop-in with a Benchmarq
BQ3285ES and a CR1220/CR1225 cell — in a 24-pin DIP socket.  Its
AD0-AD7 bus shares the SRAM data nets: the SRAM's /CE is high during
an RTC access and the module's /CS selects it, so only one device
drives.  The FPGA reaches the 5 V side through U15; the bridge holds
the CPU while it owns the bus.

| nwX287 pin | to | note |
|---|---|---|
| 24 VCC | P33-40 (5 V) | the module is a 5 V part |
| 12, 16 VSS | P33-1 | |
| 4–11 AD0–AD7 | RAM0 DQ0–DQ7 (pins 13,14,15,17,18,19,20,21) | the SRAM data nets |
| 14 /AS | P11-2 | |
| 17 /DS | P11-4 | |
| 15 R/W | P11-6 | |
| 13 /CS | P11-8 | |
| 18 /RST | P33-40 (5 V) via 10 k | power-on reset; not FPGA-driven |
| 1 MOT | P33-1 (GND) | Intel mode |
| 19 INT, 23 SQW | — | not used |
| 21 RCL, 22 EXTRAM | — | the nwX287 build cuts them; tie 22 low if fitted |

Pins 2/3/20 carry the module's crystal and cell and are cut on the
nwX287 build; leave them unconnected.  The four controls now come from
the P11 even row (R12–R16); the former P5/P6 pins carry A16–A18 and
/OE instead.

## microSD (the board's own adaptor)

The P20 adaptor's pins 4–7 are hard-wired on the board to P6-2/4/6/8,
which are module balls:

| adaptor net | P20 pin | P6 pin | module ball |
|---|---|---|---|
| /SD_CLK | 4 | 2 | R10 |
| /SD_DO (MISO) | 5 | 4 | P9 |
| /SD_DI (MOSI) | 6 | 6 | P11 |
| /SD_CS | 7 | 8 | R11 |

No jumpers.  The P63 F_V0/F_V1 straps are not used by the SD and stay
unfitted.  The SD_MISO input (P9) has a weak pull-up in the FPGA.
D9 (P7-18, K15) is the board-active heartbeat.

## Switch register and diagnostic selector

The MPZ80 switch register is the memory byte at **0x402 in supervisor
mode** (six defined bits, 7–2):

| bit | value | class |
|---|---|---|
| 7 | 0x80 | hdca/disk2 |
| 6 | 0x40 | scsi |
| 5 | 0x20 | ide |
| 4 | 0x10 | hdcdma/disk3 |
| 3 | 0x08 | floppy (DJ-DMA/Disk 1) |
| 2 | 0x04 | multiuser after the idle timeout |

This build uses the **HD-DMA** disk, so set bit 4 (0x10) to boot it.
| 1–0 | — | unused |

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

The FPGA board's four-position **SW2** (P5-19/21/23/25) is not the boot
switch; it is the binary-encoded **diagnostic selector** for the LED
bar.  It is FPGA-side only: the CPU/Micronix sees the 0x402 strap,
never SW2.  ON = 1; all four ON = F = the console.  It selects the
source once the first task register is written:

| code | bar shows |
|---|---|
| F | console: the last 2651 transmit byte (status byte until the first character) |
| E | the task register (low nibble = task, 0 = supervisor; high nibble = bank) |
| D | console |
| C | the last trap status |
| B | console |
| A | CPU bus state (m1/mreq/iorq/rd/wr/rfsh/halt/busak, asserted = lit) |
| 9 | A23–A16 (the bank) |
| 8 | lamp test, 0xAA |
| 7 | console |
| 6 | the trap address register |
| 5 | the last console receive byte |
| 4 | interrupt state |
| 3 | the MPZ80 switch register as the monitor reads it |
| 2 | the raw SW2 pins (ON = lit) |
| 1 | SD state |
| 0 | all LEDs on |

Before the first task register write the bar shows the monitor's
status byte (01 maps, 02 copy loop, 03 console probe, 04 SS1 probe,
05 SS1 console, 06 RAM test, 07 RAM passed, 08 PIC init, 09 PIC done,
0D Wunderbus console, EE no RAM).  The bar is active low; a 1 in the
value lights its LED.

The buzzer (SP1/Q1 on P5-2) plays a constant 200 ms tone on every task
register write, pitched by the task nibble: 16 chromatic tones, C4–D#5.
Remove **JP15** to silence it.  (An active self-drive buzzer will gate
its own frequency instead of following the pitch; a passive
speaker/piezo plays the 16 tones.)

## S-100 DMA-in bodges

A DMA master needs three changes the bare board does not provide;
the point-to-point is `proto-netlist.md` section 10:

- Fit the **P21 2-4 jumper** (P21-2 /DIRECTION ↔ P21-4
  /F_DIRECTION_SET) so the FPGA drives the board direction.
- **Lift U11 pin 3** (its A-side pHLDA readback output) and use the
  freed `/F_pHLDA` trace at **P7-10 (ball T15)** as the pHLDA drive.
  **Remove the board's R1** (150 Ω) so U11's input and C12 are off the
  bus.  Wire the lifted pad to **U17 pin 9 (A8)** — U17's unused
  eighth channel, already enabled A→B — and **U17 pin 11 (B8)** to
  **JP2 pin 1**, the /pHLDA net at the edge connector.  Add a
  **10 kΩ pull-down** on U17 pin 9.  Do **not** fit the JP2 jumper
  (its other side is the RR9 pull-up).  pHLDA is active high; the
  FPGA is the permanent master and drives it at all times, so there is
  no readback and no other driver.
- U17 is 3.3 V: its B side drives the board's "5 V side" at 3.3 V like
  every other `/5V_*` signal, which the TTL receivers accept.
- Wire **P56** or **U22-8** (A7; P5-31 is the same net) to **/DIRECTION**
  (P21-2) so the RTL's `dir_ok` can see the flip.

**P5-2 is the buzzer** (ball D11, JP15 → Q1), not a spare: the
firmware-driven BUZZER output uses it.  Do not wire it to pHLDA.

## Routing notes

- The A0–A15 and D0–D7 bundles are short (U33/U34/U15 are at x 160–171,
  beside the sockets).  Keep them tight to the board.
- Tie the memory lines in this order: **0.1" header, buffer DIP,
  2 mm header**.  A0–A7 at **P15**, A8–A15 at **P16**, A16–A18//OE at
  **P65**, D0–D7 at **P19**; the four controls at **P56** (the free
  2x13 beside the RAMs) or the **U22** DIP.  The buffer DIPs are
  U33/U34/U13/U15/U22 (pins in the table above); P5/P6/P11 are the
  2 mm last resort.  The RTC's four controls have no 0.1" or DIP
  landing and go to the **P11** even row (x 48–64, y 34–42); the
  CP2102N's TXD/RXD go to **P6** (x 33–64, y 46–50).  Install each as
  a taped bundle with its own ground return, and keep the 6 MHz bus
  timing in mind.
- Do not route the 5 V SRAM data pins anywhere except the **P19** side
  of U15 (pins 18–11; 5 V tolerant).  The raw 3.3 V header pins
  (P5/P6/P11) are 3.3 V only.
- The P19 group needs its DIR/OE pins (`/FPGA_P19_DIR`,
  `/FPGA_P19_OE*`) driven by the FPGA; they are board nets, not proto
  wiring.
- The P15/P16 output enables (`/FPGA_P15_OE*`, `/FPGA_P16_OE*`, on P5
  pins 4 and 6) must be driven low to enable the address buffers.

## Bill of materials

| qty | ref | part |
|---|---|---|
| 2 | RAM0, RAM1 | 32-pin DIP socket, 15.24 mm rows |
| 2 | RAM0, RAM1 | ISSI IS61C5128AS-25TLI, 512K×8, 5 V, 25 ns |
| 2 | RAM0, RAM1 | 32-pin 1.27 mm DIP-to-SMT adapter |
| 1 | VICONN | 2×8 IDC box header, 2.54 mm |
| 1 | — | 16-conductor ribbon, even contacts at P3 |
| 1 | RPVI | 10 kΩ ×8 bussed SIP-9 |
| 1 | CP2102N | Adafruit CP2102N Friend (PID 5335) |
| 1 | CLOCK0 | 24-pin DIP socket, 15.24 mm rows |
| 1 | CLOCK0 | nwX287 module (BQ3285ES, CR1220/CR1225 cell) |
| 1 | RRST | 10 kΩ resistor |
| 1 | — | 10 kΩ resistor (U17-9 pHLDA pull-down) |
| 1 | BUF0 | 74LS245 octal buffer (boot DIP onto P19) |
| 1 | SW3 | 8-position DIP switch |
| 1 | RPDIP | 10 kΩ ×8 bussed SIP-9 |
| 1 | ROE | 10 kΩ resistor (BUF0 /OE pull-up to 3.3 V) |
| 4 | CAP0, CAP1, CAP2, CAP4 | 0.1 µF ceramic |
| 1 | CAP3 | 10 µF |
| — | — | 5 V/3.3 V/GND hookup wire and ground returns |
