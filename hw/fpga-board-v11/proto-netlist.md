# V1.1a proto-area point-to-point netlist

Every connection in the prototype area below P33.  Coordinates are board
millimetres (the proto holes are on a 2.54 mm grid; place each part on
the nearest holes).  Pin 1 of every DIP/socket is the top-left (notch)
pin; the two nwX287 and DIP-32 pin maps are at the end.

FPGA connections land on the board's headers in this order: the
**0.1" headers** (P12, P15, P16, P19, P65; P56 is the free 2x13),
then the buffer DIPs, then the **2 mm module headers** (P5, P6, P11).
The named board pads (P13, P21, JP2, R1) and the JTAG header are also
access points.  The FPGA package balls named in `v11.qsf` are internal
to the module and are not access points.

**Do not** wire the SRAMs' 5 V data pins to a raw 3.3 V header pin:
DQ0–DQ7 stay on the U15/P19 5 V side, and the nwX287's AD0–AD7 join
them there.

## Parts and placement

| ref | part | top-left (mm) | notes |
|---|---|---|---|
| RAM0 | 32-pin DIP socket, IS61C5128AS-25TLI | 178.0, 101.0 | /CE = /CE0; memory/clock band |
| RAM1 | 32-pin DIP socket, IS61C5128AS-25TLI | 178.0, 121.0 | /CE = /CE1; memory/clock band |
| CLOCK0 | 24-pin DIP socket, nwX287 (BQ3285ES) | 178.0, 81.0 | RTC, beside RAM0; memory/clock band |
| VICONN | 2×8 IDC box header | 243.0, 58.0 | VI ribbon landing |
| RPVI | 10 kΩ ×8 bussed SIP-9 | 243.0, 72.0 | VI pull-ups to 3.3 V |
| CP2102N | Adafruit CP2102N Friend (30.8 × 18 mm) | 230.0, 29.0 | USB-C over the top edge; SS1 2651 console |
| RRST | 10 kΩ | 240.0, 120.0 | nwX287 /RST pull-up |
| CAP0, CAP1 | 0.1 µF | 240.0, 100.0 / 245.0, 100.0 | at the memory band |
| CAP2 | 0.1 µF | 250.0, 100.0 | at the memory band |
| CAP3 | 10 µF | 255.0, 100.0 | bulk 5 V; + to 5 V |
| CAP4 | 0.1 µF | 260.0, 100.0 | at the memory band |
| BUF0 | 74LS245 | 178.0, 66.0 | boot DIP buffer onto P19 |
| SW3 | 8-position DIP | 178.0, 51.0 | boot DIP, common GND |
| RPDIP | 10 kΩ ×8 SIP-9 | 178.0, 44.0 | DIP pull-ups to 5 V |
| ROE | 10 kΩ | 222.0, 69.0 | BUF0 /OE pull-up to 3.3 V |

## 1. Power and ground

The proto field has no rails: run 5 V, GND and 3.3 V from P33 along the
top edge and tap at each part.  P33-1 = GND, P33-2 = 3.3 V, P33-40 =
5 V.  The other P33 pins are free tie points if a wider rail helps.

| net | from | to |
|---|---|---|
| 5V | P33-40 | RAM0-32 |
| 5V | P33-40 | RAM1-32 |
| 5V | P33-40 | CLOCK0-24 |
| 5V | P33-40 | CAP0-1, CAP1-1, CAP2-1, CAP3-1, CAP4-1 |
| 5V | P33-40 | RRST-1 |
| GND | P33-1 | RAM0-16 |
| GND | P33-1 | RAM1-16 |
| GND | P33-1 | CLOCK0-12, CLOCK0-16, CLOCK0-1 (MOT) |
| GND | P33-1 | CP2102N GND |
| GND | P33-1 | VICONN-1, VICONN-3, VICONN-5, VICONN-7, VICONN-9, VICONN-11, VICONN-13, VICONN-15 |
| GND | P33-1 | CAP0-2, CAP1-2, CAP2-2, CAP3-2, CAP4-2 |
| 3V3 | P33-2 | RPVI-9 |

## 2. Address bus (RAM0 and RAM1 in parallel)

A0–A7 come from P15 pins 1–8 (DIP alternate U33 B1–B8, pins 18–11);
A8–A15 from P16 pins 1–8 (U34 B1–B8); A16–A18 and /OE from P65 pins
1–4 (U13 B1–B4, pins 18–15; U13 is enabled A→B).  Each segment is
daisy-chained header → RAM0 → RAM1.  Tie-in order: 0.1" header, then
DIP, then the 2 mm header.

| net | from | to |
|---|---|---|
| A0 | P15-1 | RAM0-12 → RAM1-12 |
| A1 | P15-2 | RAM0-11 → RAM1-11 |
| A2 | P15-3 | RAM0-10 → RAM1-10 |
| A3 | P15-4 | RAM0-9 → RAM1-9 |
| A4 | P15-5 | RAM0-8 → RAM1-8 |
| A5 | P15-6 | RAM0-7 → RAM1-7 |
| A6 | P15-7 | RAM0-6 → RAM1-6 |
| A7 | P15-8 | RAM0-5 → RAM1-5 |
| A8 | P16-1 | RAM0-27 → RAM1-27 |
| A9 | P16-2 | RAM0-26 → RAM1-26 |
| A10 | P16-3 | RAM0-23 → RAM1-23 |
| A11 | P16-4 | RAM0-25 → RAM1-25 |
| A12 | P16-5 | RAM0-4 → RAM1-4 |
| A13 | P16-6 | RAM0-28 → RAM1-28 |
| A14 | P16-7 | RAM0-3 → RAM1-3 |
| A15 | P16-8 | RAM0-31 → RAM1-31 |
| A16 | P65-1 | RAM0-2 → RAM1-2 |
| A17 | P65-2 | RAM0-30 → RAM1-30 |
| A18 | P65-3 | RAM0-1 → RAM1-1 |

## 3. Data bus (D0–D7, shared by RAM0, RAM1 and the nwX287)

D0–D7 come from P19 pins 1–8 (DIP alternate U15 B1–B8, pins 18–11;
P19 is the 5 V side).  The nwX287's AD0–AD7 join
the same nets; the SRAM /CE and the module /CS are the mux.

| net | from | to |
|---|---|---|
| D0 | P19-1 | RAM0-13 → RAM1-13 → CLOCK0-4 (AD0) |
| D1 | P19-2 | RAM0-14 → RAM1-14 → CLOCK0-5 (AD1) |
| D2 | P19-3 | RAM0-15 → RAM1-15 → CLOCK0-6 (AD2) |
| D3 | P19-4 | RAM0-17 → RAM1-17 → CLOCK0-7 (AD3) |
| D4 | P19-5 | RAM0-18 → RAM1-18 → CLOCK0-8 (AD4) |
| D5 | P19-6 | RAM0-19 → RAM1-19 → CLOCK0-9 (AD5) |
| D6 | P19-7 | RAM0-20 → RAM1-20 → CLOCK0-10 (AD6) |
| D7 | P19-8 | RAM0-21 → RAM1-21 → CLOCK0-11 (AD7) |

## 4. SRAM control

| net | from | to |
|---|---|---|
| /OE | P65-4 | RAM0-24 → RAM1-24 |
| /WE | P56 (0.1") or U22-9 | RAM0-29 → RAM1-29 |
| /CE0 | P56 or U22-6 | RAM0-22 |
| /CE1 | P56 or U22-7 | RAM1-22 |

P56 is the free 2x13 beside the RAMs (0.1"); assign its pins.  Next is
the U22 socket's A pins (it is left empty); P5-16/27/29/31 are the 2 mm
last resort.  Do not use U22 pins 2–5 for A16–A18//OE — those are the
module side of U13; its buffered outputs are at P65-1..4 / U13 pins
18–15.

## 5. nwX287 control

The four controls are on the **P11 even row** pins 2/4/6/8
(R12/R13/R14/R16).

| net | from | to |
|---|---|---|
| /AS | P11-2 | CLOCK0-14 |
| /DS | P11-4 | CLOCK0-17 |
| R/W | P11-6 | CLOCK0-15 |
| /CS | P11-8 | CLOCK0-13 |
| /RST | RRST-2 | CLOCK0-18 |
| /RST pull-up | RRST-1 | 5V |
| MOT | GND | CLOCK0-1 |

**U22 (P17) stays disabled** — the FPGA holds `P17_OE_n` high, and
this build leaves the socket empty; do not wire the P17 header.
**U13 (P65) is enabled** (`P65_OE_n` low, `P65_DIR` high) and drives
A16–A18 and /OE out on P65-1..4 (0.1") / U13 pins 18–15 (DIP).

Not connected: CLOCK0-2 (X1), CLOCK0-3 (X2), CLOCK0-19 (INT), CLOCK0-20 (BC), CLOCK0-23
(SQW).  The nwX287 build cuts pins 2, 3, 20, 21 and 22; leave them
alone.  If a module leaves pin 21 (RCL) fitted, tie it to 5 V; if pin
22 (EXTRAM) is fitted, tie it to GND (standard 128-byte map).

## 6. VI0–VI7

P3 even pins 2–16 are the VI0–VI7 nets on the ribbon.  VICONN even pins
2–16 land them; VICONN odd pins are local GND.  RPVI pins 1–8 pull them to
3.3 V (pin 9).  Wire each net P3 → VICONN → P12 → RPVI.

| net | from | to |
|---|---|---|
| VI0 | P3-2 | VICONN-2 → P12-1 → RPVI-1 |
| VI1 | P3-4 | VICONN-4 → P12-2 → RPVI-2 |
| VI2 | P3-6 | VICONN-6 → P12-3 → RPVI-3 |
| VI3 | P3-8 | VICONN-8 → P12-4 → RPVI-4 |
| VI4 | P3-10 | VICONN-10 → P12-5 → RPVI-5 |
| VI5 | P3-12 | VICONN-12 → P12-6 → RPVI-6 |
| VI6 | P3-14 | VICONN-14 → P12-7 → RPVI-7 |
| VI7 | P3-16 | VICONN-16 → P12-8 → RPVI-8 |

Do not connect VICONN's odd pins to P3's odd pins: P3-1/15 are /V_IN_0/1
and P3-3..13 are the RR9 pull-up commons.  VICONN's odd pins are local GND.

## 7. Console (Adafruit CP2102N Friend)

The Friend is **USB-powered**: its 5V and 3V pins are outputs, not
rails.  Connect only GND, TXD and RXD; the USB-C end sits over the top
edge of the board.  The 6-pin header is labeled on the board.

| Friend pin | to | note |
|---|---|---|
| GND | P33-1 | common ground |
| TXD | P6-12 (R8) | the module's receive |
| RXD | P6-10 (R9) | the module's transmit |
| 5V, 3V | — | USB VBUS / regulator outputs; do not tie to the proto rails |
| CTS, RTS | — | not used |

The Friend's logic is 3.3 V (5 V compliant), matching the P6 pins.

## 8. Switch register and diagnostic selector

The MPZ80 switch register is the memory byte at **0x402 in supervisor
mode** (lsel 2, `a[1:0] = 2`).  Six bits are defined, bits 7–2:

| bit | value | meaning |
|---|---|---|
| 7 | 0x80 | hdca/disk2 |
| 6 | 0x40 | scsi |
| 5 | 0x20 | ide |
| 4 | 0x10 | hdcdma/disk3 |
| 3 | 0x08 | floppy |
| 2 | 0x04 | multiuser |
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
never SW2.  ON = 1, so all four ON is `F`; it selects the source from
the first task register write on:

| code | bar shows |
|---|---|
| F | console: the last 2651 transmit byte (the status byte before the first character) |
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
| 3 | the MPZ80 switch register as the monitor reads it (the BOOT_DIP strap) |
| 2 | the raw SW2 pins (ON = lit) |
| 1 | SD state |
| 0 | all LEDs on |

Before that first task register write the bar shows the monitor's
status byte: 01 maps, 02 copy loop resident, 03 console probe, 04
trying the SS1, 05 SS1 console, 06 RAM test, 07 RAM passed, 08 PIC
init, 09 PIC done, 0D Wunderbus console, EE no RAM.

The buzzer (SP1/Q1) is driven by **P5-2**: a constant 200 ms tone on
every task register write, pitched by the task nibble (16 chromatic
tones); remove **JP15** to silence it.

## 9. Decoupling

| cap | across | note |
|---|---|---|
| CAP0 | RAM0-32 / GND | 0.1 µF at RAM0 |
| CAP1 | RAM0-32 / GND | 0.1 µF at RAM0 |
| CAP2 | RAM1-32 / GND | 0.1 µF at RAM1 |
| CAP3 | 5 V / GND | 10 µF bulk; observe polarity |
| CAP4 | CLOCK0-24 / GND | 0.1 µF |

## 10. S-100 DMA-in bodges (needed for a DMA master)

The S-100 bus has **one permanent master** and up to **16 temporary
masters**.  A temporary master asserts HOLD* (open collector) and
arbitrates on the TMA priority bus; the permanent master relinquishes
the bus by **raising pHLDA (active high)**, and the highest-priority
requester is granted on the rising edge.  A temporary master holds the
bus until it releases HOLD*; control always returns to the permanent
master, and temporary masters never pass the bus to one another.
**pHLDA is driven only by the permanent master** — here the FPGA — so
there is no contention on it.

The V1.1a routes pHLDA and /DIRECTION only as **inputs**, so the FPGA
cannot grant the bus or flip the board to slave without these.  The
RTL's `dma_mode` follows the T80's BUSAK: it drives pHLDA high, sets
/DIRECTION to slave, tri-states the master drivers, and serves the
card's memory cycles from the SRAM.

| bodge | from | to | note |
|---|---|---|---|
| direction control | P21-2 (/DIRECTION) | P21-4 (/F_DIRECTION_SET) | fit the P21 2-4 jumper; the FPGA then drives /DIRECTION (1 master, 0 slave) |
| pHLDA drive | FPGA ball **T15** (P7-10) via the **lifted U11 pin 3 pad** | **U17 pin 9 (A8)**; **U17 pin 11 (B8)** → **JP2 pin 1** (/pHLDA at P13-26) | lift U11 pin 3; remove the board's R1 (150 Ω); do not fit the JP2 jumper; U17's spare channel is the 3→5 stage, already enabled A→B |
| direction readback | P56 or U22-8 (A7; the P5-31 header is the same net) | P21-2 (/DIRECTION) | the RTL's `dir_ok` compares F_DIRECTION with F_DIRECTION_SET; without it DMA silently never engages |

- pHLDA is **active high** and a push-pull master output, always
  driven.  Its source is the FPGA ball **T15** (P7-10), which used to
  be the buffered `F_pHLDA` input.  **Lift U11 pin 3** (A2, the
  /F_pHLDA output) so the buffer no longer drives that trace; the
  trace/pad is now the FPGA's output.
- **Remove the board's R1** (the 150 Ω series resistor into U11 pin
  17).  That takes U11's input and C12 off the bus, so the only load
  on /pHLDA is the edge connector and the U17 output.
- **U17 pins 9 and 11 are the unused eighth channel** (A8 → B8).
  U17's DIR is tied A→B and /OE is grounded, so it is enabled.  Wire
  the lifted U11-3 pad to **U17 pin 9**, and **U17 pin 11** to **JP2
  pin 1** — the /pHLDA net at the edge connector (P13-26).  Add a
  **10 kΩ pull-down** on U17 pin 9 so pHLDA is low and inactive while
  the FPGA is unconfigured.
- **Do not fit the JP2 jumper**: its other side is the RR9 pull-up,
  which must not be on pHLDA.
- U17 is a 3.3 V part; its B side drives the board's "5 V side" at
  3.3 V, like every other `/5V_*` signal here, which the TTL
  receivers accept.
- The `F_pHLDA` readback is lost with pin 3 lifted and R1 out; the
  RTL does not use it, and the FPGA is the permanent master, so
  nothing else drives pHLDA.
- **P5-2 is the buzzer** (ball D11, JP15 → Q1).  Do not wire it to
  pHLDA; it is the BUZZER output.
- HOLD* is the open-collector line, driven by the temporary masters;
  the FPGA reads it on F_HOLD_n.  No bodge.
- Remove any P21 1-2/3-4 master strap; the 2-4 jumper is the only
  direction path.
- The P19 DIR/OE and P15/P16 output enables are FPGA-driven; no bodge.

## 11. Flying wires (summary)

| signals | solder point |
|---|---|
| A16, A17, A18, /OE | P65-1..4 (0.1") or U13 pins 18–15 |
| /WE, /CE0, /CE1 | P56 (0.1") or U22 pins 9/6/7; P5 last |
| nwX287 /AS, /DS, R/W, /CS | P11-2, P11-4, P11-6, P11-8 |
| pHLDA | P7-10 (T15) → lifted U11-3 pad → U17-9; U17-11 → JP2-1 (R1 out, no JP2) |
| microSD | native: P20-4..7 on P6-2/4/6/8 = R10/P9/P11/R11, no jumpers |
| CP2102N TXD / RXD | P6-12 / P6-10 |
| VI0–VI7 | P3 even pins 2–16 (ribbon) |

The diagnostic selector needs no flying wires: the board's SW2 drives
P5-19/21/23/25 directly.

The microSD is on the board's own adaptor: P20 pins 4–7 land on
P6-2/4/6/8 (balls R10/P9/P11/R11), no jumpers.  Do **not** fit the P63
F_V0/F_V1 straps (not used).  U13 is enabled as an A→B buffer for
A16–A18//OE: `P65_DIR` (N12, P6-1) is high and `P65_OE_n` (B12, P5-8)
is low; P65 pins 5–8 mirror D7–D4 and stay unconnected.  D9 (P7-18,
K15) is the board-active heartbeat.

## Pin maps

### DIP-32 socket (RAM0, RAM1; JEDEC 512K×8)

| pin | net | pin | net | pin | net | pin | net |
|---|---|---|---|---|---|---|---|
| 1 | A18 | 9 | A3 | 17 | DQ3 | 25 | A11 |
| 2 | A16 | 10 | A2 | 18 | DQ4 | 26 | A9 |
| 3 | A14 | 11 | A1 | 19 | DQ5 | 27 | A8 |
| 4 | A12 | 12 | A0 | 20 | DQ6 | 28 | A13 |
| 5 | A7 | 13 | DQ0 | 21 | DQ7 | 29 | /WE |
| 6 | A6 | 14 | DQ1 | 22 | /CE0 (RAM0) /CE1 (RAM1) | 30 | A17 |
| 7 | A5 | 15 | DQ2 | 23 | A10 | 31 | A15 |
| 8 | A4 | 16 | GND | 24 | /OE | 32 | 5V |

### nwX287 / DS1287 24-pin (CLOCK0)

| pin | net | pin | net |
|---|---|---|---|
| 1 | MOT → GND | 13 | /CS ← P11-8 |
| 2 | X1 (NC) | 14 | /AS ← P11-2 |
| 3 | X2 (NC) | 15 | R/W ← P11-6 |
| 4 | AD0 → D0 | 16 | VSS → GND |
| 5 | AD1 → D1 | 17 | /DS ← P11-4 |
| 6 | AD2 → D2 | 18 | /RST ← RRST |
| 7 | AD3 → D3 | 19 | INT (NC) |
| 8 | AD4 → D4 | 20 | BC (NC) |
| 9 | AD5 → D5 | 21 | RCL (NC/cut) |
| 10 | AD6 → D6 | 22 | EXTRAM (NC/cut) |
| 11 | AD7 → D7 | 23 | SQW (NC) |
| 12 | VSS → GND | 24 | VCC → 5V |
