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
| U1 | 32-pin DIP socket, IS61C5128AS-25TLI | 178.0, 101.0 | /CE = /CE0; memory/clock band |
| U2 | 32-pin DIP socket, IS61C5128AS-25TLI | 178.0, 121.0 | /CE = /CE1; memory/clock band |
| U3 | 24-pin DIP socket, nwX287 (BQ3285ES) | 178.0, 81.0 | RTC, beside U1; memory/clock band |
| J1 | 2×8 IDC box header | 243.0, 58.0 | VI ribbon landing |
| RN1 | 10 kΩ ×8 bussed SIP-9 | 243.0, 72.0 | VI pull-ups to 3.3 V |
| CP2102N | Adafruit CP2102N Friend (30.8 × 18 mm) | 230.0, 29.0 | USB-C over the top edge; SS1 2651 console |
| R1 | 10 kΩ | 240.0, 120.0 | nwX287 /RST pull-up |
| C1, C2 | 0.1 µF | 240.0, 100.0 / 245.0, 100.0 | at the memory band |
| C3 | 0.1 µF | 250.0, 100.0 | at the memory band |
| C4 | 10 µF | 255.0, 100.0 | bulk 5 V; + to 5 V |
| C6 | 0.1 µF | 260.0, 100.0 | at the memory band |
| U4 | 74LS245 | 178.0, 66.0 | boot DIP buffer onto P19 |
| SW3 | 8-position DIP | 178.0, 51.0 | boot DIP, common GND |
| RN2 | 10 kΩ ×8 SIP-9 | 178.0, 44.0 | DIP pull-ups to 5 V |
| R2 | 10 kΩ | 222.0, 69.0 | U4 /OE pull-up to 3.3 V |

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
a 74LS245 (**U4**).  SW3's common is GND; positions 1-8 drive U4
A1-A8, pulled to 5 V by **RN2** (10k x8).  U4: DIR (1) tied 5 V,
/OE (19) is **DIP_OE_n on P7-18 (K15)**, B1-B8 (18-11) drive P19
D0-D7.  **R2** (10k) pulls /OE to 3.3 V so the buffer stays off while
the FPGA configures.  Position 1 = bit 0 ... position 8 = bit 7; a
switch ON reads 0 and OFF reads 1, so bits 2-7 are the monitor's
0x04/0x08/0x10/0x20/0x40/0x80.  The FPGA holds the CPU, enables U4,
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
| direction control | P21-2 (/DIRECTION) | P21-4 (/F_DIRECTION_SET) | fit the P21 2-4 jumper; the FPGA then drives /DIRECTION (1 master, 0 slave) |
| pHLDA drive | FPGA ball **T15** (P7-10) via the **lifted U11 pin 3 pad** | **U17 pin 9 (A8)**; **U17 pin 11 (B8)** → **JP2 pin 1** (/pHLDA at P13-26) | lift U11 pin 3; remove the board's R1 (150 Ω); do not fit the JP2 jumper; U17's spare channel is the 3→5 stage, already enabled A→B |
| direction readback | P5-31 (the spare header pin) | P21-2 (/DIRECTION) | the RTL's `dir_ok` compares F_DIRECTION with F_DIRECTION_SET; without it DMA silently never engages |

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

## 11. Far-header flying wires (summary)

| signals | header pins |
|---|---|
| A16, A17, A18, /OE | P11-2, P11-4, P11-6, P11-8 |
| /WE, /CE0, /CE1 | P5-16, P5-27, P5-29 |
| nwX287 /AS, /DS, R/W, /CS | P5-17, P5-15, P5-13, P5-11 |
| pHLDA | P7-10 (T15) → lifted U11-3 pad → U17-9; U17-11 → JP2-1 (R1 out, no JP2) |
| microSD | P6-2→P6-7, P6-4→P6-1, P6-6→P6-9, P6-8→P11-10 |
| CP2102N TXD / RXD | P6-12 / P6-10 |
| VI0–VI7 | P3 even pins 2–16 (ribbon) |

The diagnostic selector needs no flying wires: the board's SW2 drives
P5-19/21/23/25 directly.

The microSD move frees F_BAR0–7 for the debug bar.  Do **not** fit the
P63 F_V0/F_V1 straps; P6-7/9 are the F_V0/F_V1 module pins, and P6-1
is the P65 direction pin (U13 stays disabled).  P11-10 (ball P16) is
the card's /CS; D9 (P7-18, K15) is the board-active heartbeat.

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
