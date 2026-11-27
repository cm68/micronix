# V1.1a proto wiring — the definitive pin map

This is the authority for the prototype-area wiring.  The board's own
designators (U1–U34, R1–R12, C1–C54, SW1/SW2, P1–P67) are **not**
reused; the proto parts are named by function.

**Tie-in order:** 0.1" headers first (P15, P16, P19, P65; P56 is the
free 2x13 by the RAMs), then the buffer DIPs, then the 2 mm headers
(P5/P6/P11).

## Placement

| name      | part                    | position (mm)      | note                      |
|-----------|-------------------------|--------------------|---------------------------|
| RPDIP     | 10 kΩ ×8 SIP-9          | 178, 44            | boot-DIP pull-ups to 5 V  |
| SW3       | 2×8 DIP switch          | 178, 51            | boot DIP, bottom row GND  |
| BUF0      | 74LS245 (DIP-20)        | 178, 66            | boot DIP onto P19         |
| CLOCK0    | 24-pin nwX287 RTC       | 178, 81            | clock/calendar            |
| RAM0      | 32-pin SRAM socket      | 178, 101           | /CE0                      |
| RAM1      | 32-pin SRAM socket      | 178, 121           | /CE1                      |
| VICONN    | 2×8 IDC header          | 243, 58            | VI ribbon landing         |
| RPVI      | 10 kΩ ×8 SIP-9          | 243, 72            | VI pull-ups to 3.3 V      |
| CP2102N   | Adafruit Friend         | 230, 29            | console, USB top edge     |
| RRST      | 10 kΩ                   | 240, 120           | CLOCK0 /RST pull-up       |
| ROE       | 10 kΩ                   | 222, 69            | BUF0 /OE pull-up to 3.3 V |
| CAP0      | 0.1 µF                  | 240, 100           | memory band               |
| CAP1      | 0.1 µF                  | 245, 100           | memory band               |
| CAP2      | 0.1 µF                  | 250, 100           | memory band               |
| CAP3      | 10 µF                   | 255, 100           | bulk 5 V                  |
| CAP4      | 0.1 µF                  | 260, 100           | memory band               |

The sheets are drawings of this file: `proto-wiring-addr.png`,
`-data.png`, `-io.png`, `-pwr.png` and `-dip.png`.

Every proto pin is on a hole.  The board's X grid is the true 2.54 mm
one; the Y rows are slightly off, so the socket rows run along X and
the second row of each socket is bent to fit.

## Power

| rail | source | destinations                              |
|------|--------|-------------------------------------------|
| 5V   | P33-40 | RAM0-32, RAM1-32, CLOCK0-24, BUF0-20      |
| 5V   | P33-40 | RPDIP-9, RRST-1                           |
| 5V   | P33-40 | CAP0-1, CAP1-1, CAP2-1, CAP3-1, CAP4-1    |
| GND  | P33-1  | RAM0-16, RAM1-16, BUF0-10                 |
| GND  | P33-1  | CLOCK0-12, CLOCK0-16, CLOCK0-1            |
| GND  | P33-1  | CP2102N-GND, SW3 9-16, VICONN odd 1-15    |
| GND  | P33-1  | CAP0-2, CAP1-2, CAP2-2, CAP3-2, CAP4-2    |
| 3V3  | P33-2  | RPVI-9, ROE-2                             |

## Address

| net   | from     | RAM0                     | RAM1      |
|-------|----------|--------------------------|-----------|
| A0-A7 | P15-1..8 (U33 B1-B8) | RAM0-12,11,10,9,8,7,6,5  | RAM1 same |
| A8-A15 | P16-1..8 (U34 B1-B8) | RAM0-27,26,23,25,4,28,3,31 | RAM1 same |
| A16   | P65-1 (U13-18) | RAM0-2                   | RAM1-2    |
| A17   | P65-2 (U13-17) | RAM0-30                  | RAM1-30   |
| A18   | P65-3 (U13-16) | RAM0-1                   | RAM1-1    |
| /OE   | P65-4 (U13-15) | RAM0-24                  | RAM1-24   |

A16–A18 and /OE are buffered by U13: `P65_OE_n` (B12, P5-8) is low
and `P65_DIR` (N12, P6-1) is high, so P65-1..4 (0.1") are the buffered
outputs; the U13 B1–B4 DIP pins 18–15 are the next choice.  U22 stays
disabled.  P65 pins 5–8
mirror D7–D4 (U13's A5–A8 are on T3–T6); leave them unconnected.

The order of A0–A18 among the SRAM address pins is free — see
**Address and data order**.  The table is the JEDEC reference; /OE is
not free and must be on pin 24.

Header-to-ball order, from the V1.1a netlist (the FPGA pin plan's
vector order must follow these rows):

| header | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 |
|--------|---|---|---|---|---|---|---|---|
| P15 | D16 | F13 | F11 | J11 | J12 | L11 | L14 | M12 |
| P16 | R7 | R6 | J16 | G15 | F15 | M10 | N13 | N14 |
| P19 | N9 | D14 | C16 | T7 | T6 | T5 | T4 | T3 |
| P12 | E10 | F9 | F8 | E7 | C6 | A9 | A8 | E6 |

A reversed vector is invisible on the RAM (the address order is free)
but swaps the S-100 VI lines, so check this table against `v11.qsf`
after any pin-plan edit.

## Data

| net | from  | RAM0    | RAM1    | CLOCK0 (AD) | BUF0 (B1–B8) |
|-----|-------|---------|---------|-------------|--------------|
| D0  | P19-1 (U15-18) | RAM0-13 | RAM1-13 | CLOCK0-4    | BUF0-18      |
| D1  | P19-2 (U15-17) | RAM0-14 | RAM1-14 | CLOCK0-5    | BUF0-17      |
| D2  | P19-3 (U15-16) | RAM0-15 | RAM1-15 | CLOCK0-6    | BUF0-16      |
| D3  | P19-4 (U15-15) | RAM0-17 | RAM1-17 | CLOCK0-7    | BUF0-15      |
| D4  | P19-5 (U15-14) | RAM0-18 | RAM1-18 | CLOCK0-8    | BUF0-14      |
| D5  | P19-6 (U15-13) | RAM0-19 | RAM1-19 | CLOCK0-9    | BUF0-13      |
| D6  | P19-7 (U15-12) | RAM0-20 | RAM1-20 | CLOCK0-10   | BUF0-12      |
| D7  | P19-8 (U15-11) | RAM0-21 | RAM1-21 | CLOCK0-11   | BUF0-11      |

BUF0's B side is the boot-DIP path: B1–B8 are pins 18–11, so the P19
data lines run D0 → B1 … D7 → B8.  The buffer is enabled only while
the FPGA samples the DIP (see Boot DIP); its A side is the switch row.

The order of D0–D7 among the SRAM DQ pins is free, but CLOCK0's AD pins
are not — see **Address and data order**.

## Address and data order

The SRAM sockets are the only devices on this bus whose pin order is
free.  A RAM does not care which CPU address bit lands on which A pin,
nor which CPU data line lands on which DQ pin: every write and every
read uses the same one-to-one mapping, so the byte the CPU stores is
the byte it loads, and addresses alias exactly as they would in JEDEC
order.  The tables above give the **JEDEC order as a reference**; the
board may be wired in any bijection of it.  (An EPROM in those sockets
would be different: its image is fixed, so an arbitrary address or
data order would have to be swizzled before burning.)

**CLOCK0 does not have that freedom.**  The nwX287 is a DS1287
register-compatible part: AD0–AD7 carry both the register address and
the data, and every bit of every register is defined.  Wire it exactly
as the tables show — D0–D7 to CLOCK0-4…11, and /AS, /DS, R/W and /CS
to pins 14, 17, 15 and 13 — or the timekeeper will read and write the
wrong registers.  The same goes for /RST (pin 18) and MOT (pin 1 to
GND).

## SRAM and RTC control

| net   | from  | to               |
|-------|-------|------------------|
| /WE   | P56 (0.1") or U22-9 | RAM0-29, RAM1-29 |
| /CE0  | P56 or U22-6 | RAM0-22          |
| /CE1  | P56 or U22-7 | RAM1-22          |
| /AS   | P11-2 | CLOCK0-14        |
| /DS   | P11-4 | CLOCK0-17        |
| R/W   | P11-6 | CLOCK0-15        |
| /CS   | P11-8 | CLOCK0-13        |
| /RST  | RRST-2 | CLOCK0-18        |
| MOT   | GND   | CLOCK0-1         |

CLOCK0 pins 2, 3, 19, 20, 21, 22, 23: leave alone (RCL 5 V / EXTRAM GND
if fitted).

Tie the controls at P56 (the free 2x13, 0.1") first, then the U22
socket (left empty) pins 9/6/7/8; P5-16/27/29/31 is the 2 mm last
resort.  U22 pins 2–5 are the module side of U13 — for A16–A18//OE use
P65-1..4 (or U13 pins 18–15), not U22 pins 5/4/3/2.

## VI0–VI7

| net | P3 | VICONN | P12 | RPVI |
|-----|----|--------|-----|------|
| VI0 | 2  | 2      | 1   | 1    |
| VI1 | 4  | 4      | 2   | 2    |
| VI2 | 6  | 6      | 3   | 3    |
| VI3 | 8  | 8      | 4   | 4    |
| VI4 | 10 | 10     | 5   | 5    |
| VI5 | 12 | 12     | 6   | 6    |
| VI6 | 14 | 14     | 7   | 7    |
| VI7 | 16 | 16     | 8   | 8    |

VICONN odd pins 1,3,5,7,9,11,13,15 = GND.  Do not use the P3 odd
contacts.

## Console and microSD

| net          | from           | to (ball / P6 pin) |
|--------------|----------------|--------------------|
| CP2102N GND  | CP2102N GND    | P33-1              |
| CP2102N TXD  | CP2102N TXD    | P6-12 (R8)         |
| CP2102N RXD  | CP2102N RXD    | P6-10 (R9)         |
| SD CLK       | P20-4          | P6-2 (R10)         |
| SD DO/MISO   | P20-5          | P6-4 (P9)          |
| SD DI/MOSI   | P20-6          | P6-6 (P11)         |
| SD CS        | P20-7          | P6-8 (R11)         |

The SD adaptor is hard-wired to P6-2/4/6/8 — no jumpers.  CP2102N's
5V/3V pins are outputs; leave them open.  Do not fit the P63
F_V0/F_V1 straps.

## Boot DIP (SW3, 2×8)

SW3's bottom row (pins 9–16) is GND; the top row (pins 1–8) goes to
BUF0 A1–A8 and RPDIP.  Position 1 = bit 0 … position 8 = bit 7.  A
switch **on reads 0, off reads 1**, so the MPZ80 boot classes are
enabled with the position **off**.

| position | bit | value | class     |
|----------|-----|-------|-----------|
| 3        | 2   | 0x04  | multiuser |
| 4        | 3   | 0x08  | floppy    |
| 5        | 4   | 0x10  | hdcdma    |
| 6        | 5   | 0x20  | ide       |
| 7        | 6   | 0x40  | scsi      |
| 8        | 7   | 0x80  | hdca      |

BUF0: A1–A8 = pins 2–9; B1–B8 = pins 18–11 → P19 D0–D7; DIR (1) = 5 V;
/OE (19) = P7-18 (K15, `DIP_OE_n`); VCC (20) = 5 V; GND (10).  ROE
pulls /OE to 3.3 V so the buffer is off while the FPGA configures.

The FPGA holds the CPU at reset, drives /OE low, waits for the RTC
bridge to be idle, samples P19 through U15 and latches the byte as the
MPZ80 switch register at 0x402.  Change the DIP and reset to boot a
different class.

## Bodges

| bodge             | connection                              |
|-------------------|-----------------------------------------|
| direction control | P21-2 ⇄ P21-4 (fit the P21 2-4 jumper)  |
| pHLDA drive       | lift U11-3; U11-3 pad → U17-9; U17-11 → JP2-1 |
| pHLDA pull-down   | 10 kΩ U17-9 → GND                       |
| board R1          | **do not fit** (150 Ω pHLDA series)     |
| JP2               | **do not fit** (RR9 pHLDA pull-up)      |
| direction readback | P56 or U22-8 → P21-2                   |
| buzzer            | P5-2 → JP15 (fit) → Q1/SP1              |

## Notes

- **SW2** (P5-19/21/23/25) is FPGA-only: the 0-F diagnostic selector
  for the D1–D8 bar.  The CPU sees the 0x402 switch register, never
  SW2.
- D9 (P7-18) is the DIP buffer /OE, not a heartbeat.
- The LED bar shows the monitor status byte until the first task
  register write, then the SW2-selected source (F = console mirror).
- The buzzer plays a 200 ms tone on each task register write, pitched
  by the task nibble.
- U22 (P17) stays disabled and its socket is left empty; do not wire
  the P17 header.  U13 (P65) is enabled for A16–A18//OE on P65-1..4
  (0.1"; DIP alternate U13 pins 18–15).
- RAM0/RAM1: DIP-32, pin 1 square pad, rows along X; CLOCK0: DIP-24
  likewise.
