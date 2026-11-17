# FPGA Board V1.1a — prototype-area layout

The parts the V1.1a needs beyond the bare board, placed in the P22–P62
prototyping field (board coordinates x 175–270 mm, y 37–147 mm):

| file | contents |
|---|---|
| `proto-layout.png` | placement and wiring drawing (board millimetres) |
| `proto-netlist.md` | **the point-to-point build netlist** (every wire) |
| `draw_proto_layout.py` | the script that draws the layout (PIL; host-run) |
| `README.md` | this file: power, placement, rules |

Header coordinates below are the pad bounding boxes in the V1.1a KiCad
board; the proto holes are on a 2.54 mm grid, so place each part on the
nearest holes.  The SRAM sockets are 32-pin DIP-32 W15.24 mm (rows 6
holes apart, 16 pins at 2.54 mm per row); the nwX287 socket is 24-pin,
same 15.24 mm rows, 12 pins per row.  **Build from
`proto-netlist.md`** — this file gives the rules and the pin maps.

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

**The SRAMs are 5 V parts; power them from P33-40.**  The FPGA balls are
3.3 V and not 5 V tolerant, so no SRAM output may reach a raw ball: the
data bus is wired to P19 (buffered by U15) only.

## Placement

| ref | part | position (mm, top-left) | notes |
|---|---|---|---|
| U1 | DIP-32 socket, IS61C5128AS-25TLI on a 1.27 mm adapter | 214.0, 48.0 | 512K×8, 5 V; /CE = /CE0 |
| U2 | DIP-32 socket, IS61C5128AS-25TLI on a 1.27 mm adapter | 238.0, 48.0 | /CE = /CE1; 1 MB total |
| J1 | 2×8 IDC box header | 178.0, 67.0 | VI ribbon landing |
| RN1 | 10 kΩ ×8 bussed SIP-9 | 178.0, 84.0 | VI pull-ups to 3.3 V |
| FT231X | SparkFun FT231X breakout | 214.0, 96.0 | SS1 2651 console |
| U3 | 24-pin DIP socket, nwX287 module | 238.0, 96.0 | BQ3285 RTC on the SRAM data bus |
| SW1 | 4-position DIP switch | 178.0, 104.0 | boot select; common GND |
| R1 | 10 kΩ | 240.0, 128.0 | nwX287 /RST pull-up to 5 V |
| C1, C2 | 0.1 µF | 231.0, 50.0 / 231.0, 80.0 | at U1 VCC |
| C3 | 0.1 µF | 255.0, 50.0 | at U2 VCC |
| C4 | 10 µF | 255.0, 80.0 | bulk, 5 V |
| C5 | 0.1 µF | 216.0, 120.0 | at the FT231X |
| C6 | 0.1 µF | 255.0, 100.0 | at U3 VCC |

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
| P65 | U13 | bidirectional | unused (all duplicates) |

The eight balls that reach P12 are therefore **inputs** (E10, F9, F8,
E7, C6, A9, A8, E6) and must not be assigned as outputs in the FPGA
pin plan.  P17's unique balls (C8, A7, B8, B9) are also U22's A side,
so if they are used as outputs (they are: /WE and the chip selects),
**/FPGA_P17_OE\* must be kept high** so U22 stays disabled.

## Memory wiring

### Address, control, data

| net | header pin (ball) | note |
|---|---|---|
| A0–A7 | P15 pins 1–8 (M12, L14, L11, J12, J11, F11, F13, D16) | out |
| A8–A15 | P16 pins 1–8 (R7, R6, J16, G15, F15, M10, N13, N14) | out |
| A16 | P11-2 (R12) | raw module ball |
| A17 | P11-4 (R13) | raw module ball |
| A18 | P11-6 (R14) | raw module ball |
| /OE | P11-8 (R16) | raw module ball |
| /WE | P5-16 (C8) | raw ball, P17 group A side |
| /CE0 | P5-27 (B9) | U1 selected when A19 = 0 |
| /CE1 | P5-29 (B8) | U2 selected when A19 = 1 |
| spare | P5-31 (A7) | one ball left over |
| D0–D7 | P19 pins 1–8 (N9, D14, C16, T7, T6, T5, T4, T3) | through U15 |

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
| 6 | A6 | 14 | DQ1 | 22 | /CE0 on U1, /CE1 on U2 | 30 | A17 |
| 7 | A5 | 15 | DQ2 | 23 | A10 | 31 | A15 |
| 8 | A4 | 16 | GND | 24 | /OE | 32 | 5 V |

DQ0–DQ7 connect to P19 pins 1–8.  GND to P33-1, 5 V to P33-40; 0.1 µF
at each socket's pin 32 and 10 µF bulk.

### Chip-select decode

```
/CE0 = !A19          (U1, 0x00000-0x7FFFF)
/CE1 =  A19          (U2, 0x80000-0xFFFFF)
```

## VI wiring

- J1 even pins 2,4,...,16 are VI0–VI7; **wire them to P12 pins 1–8**
  (J1-2 → P12-1 = VI0, ..., J1-16 → P12-8 = VI7).
- RN1 pins 1–8 sit on VI0–VI7, pin 9 on 3.3 V (P33-2).
- The 16-pin cable: P3 pins 2,4,...,16 are the same VI0–VI7 nets.  Use
  the cable's even contacts only at the P3 end — **do not ground or
  connect J1's odd pins to P3's odd pins**: P3-1/15 are /V_IN_0/1 and
  P3-3..13 are the RR9 pull-up commons.  J1's odd pins are local GND.
- P12 is the U32 input group; nothing may drive it from the FPGA side.

## UART wiring (FT231X breakout)

| breakout | to | note |
|---|---|---|
| VCC | P33-40 (5 V) | the breakout's own regulator makes 3.3 V |
| GND | P33-1 | |
| TXO | P6-12 (R8) | FPGA receive |
| RXI | P6-10 (R9) | FPGA transmit |
| CTS, DTR | not wired | the 2651 model needs neither |

R9/R8 are raw 3.3 V balls (also on P11 pins 1/3, left unused).  The
breakout's I/O is 3.3 V.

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
| 4–11 AD0–AD7 | U1 DQ0–DQ7 (pins 13,14,15,17,18,19,20,21) | the SRAM data nets |
| 14 /AS | P5-17 (ball L7) | |
| 17 /DS | P5-15 (ball M8) | |
| 15 R/W | P5-13 (ball K8) | |
| 13 /CS | P5-11 (ball L9) | |
| 18 /RST | P33-40 (5 V) via 10 k | power-on reset; not FPGA-driven |
| 1 MOT | P33-1 (GND) | Intel mode |
| 19 INT, 23 SQW | — | not used |
| 21 RCL, 22 EXTRAM | — | the nwX287 build cuts them; tie 22 low if fitted |

Pins 2/3/20 carry the module's crystal and cell and are cut on the
nwX287 build; leave them unconnected.  The four control balls are also
on P6 pins 31/29/27/25 (L7/M8/K8/L9); use one header's instance.

## Boot DIP (mon5.0)

A 4-position DIP switch selects the level 1 boot class.  Common one
side to GND (P33-1) and wire the four positions to P5-19, P5-21, P5-23
and P5-25 (the FPGA's SW1-SW4 balls G11, E8, D6, D5).  The FPGA's weak
pull-ups hold each line high when its position is open; no external
pull-ups are needed.

The MPZ80 switch register is negated: a switch that is on reads as a
clear bit, so a class is enabled with its DIP position **off**.

| position | P5 pin | ball | bit | class |
|---|---|---|---|---|
| 1 | 19 | G11 | 0x04 | multiuser after the idle timeout |
| 2 | 21 | E8 | 0x08 | floppy (DJ-DMA/Disk 1) |
| 3 | 23 | D6 | 0x10 | hdcdma/disk3 |
| 4 | 25 | D5 | 0x80 | hdca/disk2 |

IDE (0x20) and SCSI (0x40) are tied off.  Leave only position 4 off
for the HDCA boot; all four on enters the monitor.

## S-100 DMA-in bodges

A DMA master needs three changes the bare board does not provide;
the point-to-point is `proto-netlist.md` section 10:

- Fit the **P21/K2 2-4 jumper** (P21-2 /DIRECTION ↔ P21-4
  /F_DIRECTION_SET) so the FPGA's G16 controls the board direction.
- Wire the **D11 ball (P5-2)** to the **/pHLDA** net (P13-26, or the
  board's R1-1/JP2-1).  The FPGA is the permanent master; pHLDA is
  **active high**, push-pull, and no one else drives it.
- Wire the **L16 ball** (its P7/P8 module-connector pad) to
  **/DIRECTION** (P21-2) so the RTL's `dir_ok` can see the flip.

## Routing notes

- The A0–A15 and D0–D7 bundles are short (P15/P16/P19 are at x 163–171,
  beside the sockets).  Keep them tight to the board.
- The A16–A18 and /OE run to **P11** (x 48–64, y 34–42), the /WE,
  chip selects, the four boot-DIP lines and the RTC's four controls to
  **P5** (x 44–75, y 106–110), and the console to **P6** (x 33–64,
  y 46–50).  These are 150–220 mm flying wires across the module and
  buffer area; install each as a taped bundle with its
  own ground return, and keep the 6 MHz bus timing in mind.  This is
  the one place the V1.1's header placement, not the FPGA, sets the
  limit.
- Do not route the 5 V SRAM data pins anywhere except P19 (U15's B
  side, 5 V tolerant).  Raw balls are 3.3 V only.
- The P19 group needs its DIR/OE balls (`/FPGA_P19_DIR`,
  `/FPGA_P19_OE*`) driven by the FPGA; they are module pins, not proto
  wiring.
- The P15/P16 output enables (`/FPGA_P15_OE*`, `/FPGA_P16_OE*`, on P5
  pins 4 and 6) must be driven low to enable the address buffers.

## Bill of materials

| qty | ref | part |
|---|---|---|
| 2 | U1, U2 | 32-pin DIP socket, 15.24 mm rows |
| 2 | U1, U2 | ISSI IS61C5128AS-25TLI, 512K×8, 5 V, 25 ns |
| 2 | U1, U2 | 32-pin 1.27 mm DIP-to-SMT adapter |
| 1 | J1 | 2×8 IDC box header, 2.54 mm |
| 1 | — | 16-conductor ribbon, even contacts at P3 |
| 1 | RN1 | 10 kΩ ×8 bussed SIP-9 |
| 1 | FT231X | USB-serial breakout (FT231X) |
| 1 | U3 | 24-pin DIP socket, 15.24 mm rows |
| 1 | U3 | nwX287 module (BQ3285ES, CR1220/CR1225 cell) |
| 1 | SW1 | 4-position DIP switch, 2.54 mm |
| 1 | R1 | 10 kΩ resistor |
| 5 | C1, C2, C3, C5, C6 | 0.1 µF ceramic |
| 1 | C4 | 10 µF |
| — | — | 5 V/3.3 V/GND hookup wire and ground returns |
