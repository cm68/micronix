# V1.1a proto-area point-to-point netlist

Every connection in the prototype area below P33.  Coordinates are board
millimetres (the proto holes are on a 2.54 mm grid; place each part on
the nearest holes).  Pin 1 of every DIP/socket is the top-left (notch)
pin; the two nwX287 and DIP-32 pin maps are at the end.

All FPGA connections are made at the **WaveShare module's 2 mm
headers** — P5, P6, P11, P12, P15, P16 and P19 — or the JTAG header,
plus the named board pads (P13, P21, JP2, R1).  The module is the unit
of connection; the FPGA package balls named in `v11.qsf` are internal
to it and are not access points.

**Do not** wire the SRAMs' 5 V data pins to a raw 3.3 V header pin:
DQ0–DQ7 stay on the U15/P19 5 V side, and the nwX287's AD0–AD7 join
them there.

## Parts and placement

| ref | part | top-left (mm) | notes |
|---|---|---|---|
| U1 | 32-pin DIP socket, IS61C5128AS-25TLI | 214.0, 48.0 | /CE = /CE0 |
| U2 | 32-pin DIP socket, IS61C5128AS-25TLI | 238.0, 48.0 | /CE = /CE1 |
| U3 | 24-pin DIP socket, nwX287 (BQ3285ES) | 238.0, 96.0 | RTC on the SRAM data bus |
| J1 | 2×8 IDC box header | 178.0, 67.0 | VI ribbon landing |
| RN1 | 10 kΩ ×8 bussed SIP-9 | 178.0, 84.0 | VI pull-ups to 3.3 V |
| CP2102N | Adafruit CP2102N Friend (30.8 × 18 mm) | 230.0, 29.0 | USB-C over the top edge; SS1 2651 console |
| SW1 | 4-position DIP switch | 178.0, 104.0 | boot select |
| R1 | 10 kΩ | 240.0, 128.0 | nwX287 /RST pull-up |
| C1, C2 | 0.1 µF | 231.0, 50.0 / 231.0, 80.0 | at U1 |
| C3 | 0.1 µF | 255.0, 50.0 | at U2 |
| C4 | 10 µF | 255.0, 80.0 | bulk 5 V; + to 5 V |
| C6 | 0.1 µF | 255.0, 100.0 | at U3 |

## 1. Power and ground

The proto field has no rails: run 5 V, GND and 3.3 V from P33 along the
top edge and tap at each part.  P33-1 = GND, P33-2 = 3.3 V, P33-40 =
5 V.  The other P33 pins are free tie points if a wider rail helps.

| net | from | to |
|---|---|---|
| 5V | P33-40 | U1-32 |
| 5V | P33-40 | U2-32 |
| 5V | P33-40 | U3-24 |
| 5V | P33-40 | C1-1, C2-1, C3-1, C4-1, C6-1 |
| 5V | P33-40 | R1-1 |
| GND | P33-1 | U1-16 |
| GND | P33-1 | U2-16 |
| GND | P33-1 | U3-12, U3-16, U3-1 (MOT) |
| GND | P33-1 | CP2102N GND |
| GND | P33-1 | J1-1, J1-3, J1-5, J1-7, J1-9, J1-11, J1-13, J1-15 |
| GND | P33-1 | SW1-1, SW1-2, SW1-3, SW1-4 |
| GND | P33-1 | C1-2, C2-2, C3-2, C4-2, C6-2 |
| 3V3 | P33-2 | RN1-9 |

## 2. Address bus (U1 and U2 in parallel)

A0–A7 come from P15 pins 1–8; A8–A15 from P16 pins 1–8; A16–A18 and
/OE from P11.  Each segment is daisy-chained P15/P16/P11 → U1 → U2.

| net | from | to |
|---|---|---|
| A0 | P15-1 | U1-12 → U2-12 |
| A1 | P15-2 | U1-11 → U2-11 |
| A2 | P15-3 | U1-10 → U2-10 |
| A3 | P15-4 | U1-9 → U2-9 |
| A4 | P15-5 | U1-8 → U2-8 |
| A5 | P15-6 | U1-7 → U2-7 |
| A6 | P15-7 | U1-6 → U2-6 |
| A7 | P15-8 | U1-5 → U2-5 |
| A8 | P16-1 | U1-27 → U2-27 |
| A9 | P16-2 | U1-26 → U2-26 |
| A10 | P16-3 | U1-23 → U2-23 |
| A11 | P16-4 | U1-25 → U2-25 |
| A12 | P16-5 | U1-4 → U2-4 |
| A13 | P16-6 | U1-28 → U2-28 |
| A14 | P16-7 | U1-3 → U2-3 |
| A15 | P16-8 | U1-31 → U2-31 |
| A16 | P11-2 | U1-2 → U2-2 |
| A17 | P11-4 | U1-30 → U2-30 |
| A18 | P11-6 | U1-1 → U2-1 |

## 3. Data bus (D0–D7, shared by U1, U2 and the nwX287)

D0–D7 come from P19 pins 1–8 (through U15).  The nwX287's AD0–AD7 join
the same nets; the SRAM /CE and the module /CS are the mux.

| net | from | to |
|---|---|---|
| D0 | P19-1 | U1-13 → U2-13 → U3-4 (AD0) |
| D1 | P19-2 | U1-14 → U2-14 → U3-5 (AD1) |
| D2 | P19-3 | U1-15 → U2-15 → U3-6 (AD2) |
| D3 | P19-4 | U1-17 → U2-17 → U3-7 (AD3) |
| D4 | P19-5 | U1-18 → U2-18 → U3-8 (AD4) |
| D5 | P19-6 | U1-19 → U2-19 → U3-9 (AD5) |
| D6 | P19-7 | U1-20 → U2-20 → U3-10 (AD6) |
| D7 | P19-8 | U1-21 → U2-21 → U3-11 (AD7) |

## 4. SRAM control

| net | from | to |
|---|---|---|
| /OE | P11-8 | U1-24 → U2-24 |
| /WE | P5-16 | U1-29 → U2-29 |
| /CE0 | P5-27 | U1-22 |
| /CE1 | P5-29 | U2-22 |

## 5. nwX287 control

The four controls are on the P5 pins 11/13/15/17 (or the P6 pins
25/27/29/31); use one header's instance, not both.

| net | from | to |
|---|---|---|
| /AS | P5-17 | U3-14 |
| /DS | P5-15 | U3-17 |
| R/W | P5-13 | U3-15 |
| /CS | P5-11 | U3-13 |
| /RST | R1-2 | U3-18 |
| /RST pull-up | R1-1 | 5V |
| MOT | GND | U3-1 |

The **U13 (P65) and U22 (P17) buffers stay disabled**: the FPGA holds
`P17_OE_n` and `P65_OE_n` high.  Do not wire the P17 or P65 headers;
the duplicate pins are used at P5/P6/P11/P19.

Not connected: U3-2 (X1), U3-3 (X2), U3-19 (INT), U3-20 (BC), U3-23
(SQW).  The nwX287 build cuts pins 2, 3, 20, 21 and 22; leave them
alone.  If a module leaves pin 21 (RCL) fitted, tie it to 5 V; if pin
22 (EXTRAM) is fitted, tie it to GND (standard 128-byte map).

## 6. VI0–VI7

P3 even pins 2–16 are the VI0–VI7 nets on the ribbon.  J1 even pins
2–16 land them; J1 odd pins are local GND.  RN1 pins 1–8 pull them to
3.3 V (pin 9).  Wire each net P3 → J1 → P12 → RN1.

| net | from | to |
|---|---|---|
| VI0 | P3-2 | J1-2 → P12-1 → RN1-1 |
| VI1 | P3-4 | J1-4 → P12-2 → RN1-2 |
| VI2 | P3-6 | J1-6 → P12-3 → RN1-3 |
| VI3 | P3-8 | J1-8 → P12-4 → RN1-4 |
| VI4 | P3-10 | J1-10 → P12-5 → RN1-5 |
| VI5 | P3-12 | J1-12 → P12-6 → RN1-6 |
| VI6 | P3-14 | J1-14 → P12-7 → RN1-7 |
| VI7 | P3-16 | J1-16 → P12-8 → RN1-8 |

Do not connect J1's odd pins to P3's odd pins: P3-1/15 are /V_IN_0/1
and P3-3..13 are the RR9 pull-up commons.  J1's odd pins are local GND.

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

## 8. Boot DIP (SW1)

Common the 1–4 side to GND; the 8/7/6/5 side goes to the four P5 pins.
The MPZ80 register is negated: a class is enabled with its position
**off**.  Leave only position 4 off for the HDCA boot; all four on
enters the monitor.

| position | SW1 pins | to | register bit |
|---|---|---|---|
| 1 | 8 (common 1) | P5-19 | 0x04 multiuser |
| 2 | 7 (common 2) | P5-21 | 0x08 floppy |
| 3 | 6 (common 3) | P5-23 | 0x10 hdcdma/disk3 |
| 4 | 5 (common 4) | P5-25 | 0x80 hdca/disk2 |

## 9. Decoupling

| cap | across | note |
|---|---|---|
| C1 | U1-32 / GND | 0.1 µF at U1 |
| C2 | U1-32 / GND | 0.1 µF at U1 |
| C3 | U2-32 / GND | 0.1 µF at U2 |
| C4 | 5 V / GND | 10 µF bulk; observe polarity |
| C6 | U3-24 / GND | 0.1 µF |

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
| direction control | P21-2 (/DIRECTION) | P21-4 (/F_DIRECTION_SET) | fit the P21/K2 2-4 jumper; the FPGA then drives /DIRECTION (1 master, 0 slave) |
| pHLDA drive | P5-2 | the /pHLDA net: P13-26, or the board's R1-1/JP2-1 | the FPGA is the permanent master; it drives pHLDA high while BUSAK is granted |
| direction readback | P5-31 (the spare header pin) | P21-2 (/DIRECTION) | the RTL's `dir_ok` compares F_DIRECTION with F_DIRECTION_SET; without it DMA silently never engages |

- pHLDA is **active high** and a push-pull master output — not open
  collector.  P5-2 drives it directly; the board's R1 is a 150 Ω series
  resistor into U11's read path (F_pHLDA).  JP2 can tie in the RR9
  pull-up, but check the RR9 rail is 3.3 V first: P5-2 is not 5 V
  tolerant.
- HOLD* is the open-collector line, driven by the temporary masters;
  the FPGA reads it on F_HOLD_n.  No bodge.
- Remove any P21 1-2/3-4 master strap; the 2-4 jumper is the only
  direction path.
- The P19 DIR/OE and P15/P16 output enables are FPGA-driven; no bodge.

## 11. Far-header flying wires (summary)

| signals | header pins |
|---|---|
| A16, A17, A18, /OE | P11-2, P11-4, P11-6, P11-8 |
| /WE, /CE0, /CE1 | P5-16, P5-27, P5-29 |
| nwX287 /AS, /DS, R/W, /CS | P5-17, P5-15, P5-13, P5-11 |
| boot DIP positions 1–4 | P5-19, P5-21, P5-23, P5-25 |
| CP2102N TXD / RXD | P6-12 / P6-10 |
| VI0–VI7 | P3 even pins 2–16 (ribbon) |

## Pin maps

### DIP-32 socket (U1, U2; JEDEC 512K×8)

| pin | net | pin | net | pin | net | pin | net |
|---|---|---|---|---|---|---|---|
| 1 | A18 | 9 | A3 | 17 | DQ3 | 25 | A11 |
| 2 | A16 | 10 | A2 | 18 | DQ4 | 26 | A9 |
| 3 | A14 | 11 | A1 | 19 | DQ5 | 27 | A8 |
| 4 | A12 | 12 | A0 | 20 | DQ6 | 28 | A13 |
| 5 | A7 | 13 | DQ0 | 21 | DQ7 | 29 | /WE |
| 6 | A6 | 14 | DQ1 | 22 | /CE0 (U1) /CE1 (U2) | 30 | A17 |
| 7 | A5 | 15 | DQ2 | 23 | A10 | 31 | A15 |
| 8 | A4 | 16 | GND | 24 | /OE | 32 | 5V |

### nwX287 / DS1287 24-pin (U3)

| pin | net | pin | net |
|---|---|---|---|
| 1 | MOT → GND | 13 | /CS ← P5-11 |
| 2 | X1 (NC) | 14 | /AS ← P5-17 |
| 3 | X2 (NC) | 15 | R/W ← P5-13 |
| 4 | AD0 → D0 | 16 | VSS → GND |
| 5 | AD1 → D1 | 17 | /DS ← P5-15 |
| 6 | AD2 → D2 | 18 | /RST ← R1 |
| 7 | AD3 → D3 | 19 | INT (NC) |
| 8 | AD4 → D4 | 20 | BC (NC) |
| 9 | AD5 → D5 | 21 | RCL (NC/cut) |
| 10 | AD6 → D6 | 22 | EXTRAM (NC/cut) |
| 11 | AD7 → D7 | 23 | SQW (NC) |
| 12 | VSS → GND | 24 | VCC → 5V |
