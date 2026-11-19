# V1.1a proto wiring — the definitive pin map

This is the authority for the prototype-area wiring.  The board's own
designators (U1–U34, R1–R12, C1–C54, SW1/SW2, P1–P67) are **not**
reused; the proto parts are named by function.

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
| A0-A7 | P15-1..8 | RAM0-12,11,10,9,8,7,6,5  | RAM1 same |
| A8-A15 | P16-1..8 | RAM0-27,26,23,25,4,28,3,31 | RAM1 same |
| A16   | P11-2    | RAM0-2                   | RAM1-2    |
| A17   | P11-4    | RAM0-30                  | RAM1-30   |
| A18   | P11-6    | RAM0-1                   | RAM1-1    |
| /OE   | P11-8    | RAM0-24                  | RAM1-24   |

## Data

| net | from  | RAM0    | RAM1    | CLOCK0 (AD) |
|-----|-------|---------|---------|-------------|
| D0  | P19-1 | RAM0-13 | RAM1-13 | CLOCK0-4    |
| D1  | P19-2 | RAM0-14 | RAM1-14 | CLOCK0-5    |
| D2  | P19-3 | RAM0-15 | RAM1-15 | CLOCK0-6    |
| D3  | P19-4 | RAM0-17 | RAM1-17 | CLOCK0-7    |
| D4  | P19-5 | RAM0-18 | RAM1-18 | CLOCK0-8    |
| D5  | P19-6 | RAM0-19 | RAM1-19 | CLOCK0-9    |
| D6  | P19-7 | RAM0-20 | RAM1-20 | CLOCK0-10   |
| D7  | P19-8 | RAM0-21 | RAM1-21 | CLOCK0-11   |

## SRAM and RTC control

| net   | from  | to               |
|-------|-------|------------------|
| /WE   | P5-16 | RAM0-29, RAM1-29 |
| /CE0  | P5-27 | RAM0-22          |
| /CE1  | P5-29 | RAM1-22          |
| /AS   | P5-17 | CLOCK0-14        |
| /DS   | P5-15 | CLOCK0-17        |
| R/W   | P5-13 | CLOCK0-15        |
| /CS   | P5-11 | CLOCK0-13        |
| /RST  | RRST-2 | CLOCK0-18        |
| MOT   | GND   | CLOCK0-1         |

CLOCK0 pins 2, 3, 19, 20, 21, 22, 23: leave alone (RCL 5 V / EXTRAM GND
if fitted).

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

| net          | from           | to     |
|--------------|----------------|--------|
| CP2102N GND  | CP2102N GND    | P33-1  |
| CP2102N TXD  | CP2102N TXD    | P6-12  |
| CP2102N RXD  | CP2102N RXD    | P6-10  |
| SD CLK       | P6-2           | P6-7   |
| SD DO/MISO   | P6-4           | P6-1   |
| SD DI/MOSI   | P6-6           | P6-9   |
| SD CS        | P6-8           | P11-10 |

CP2102N's 5V/3V pins are outputs; leave them open.  Do not fit the P63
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
| direction readback | P5-31 → P21-2                           |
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
- U13 (P65) and U22 (P17) stay disabled; do not wire those headers.
- RAM0/RAM1: DIP-32, pin 1 square pad, rows along X; CLOCK0: DIP-24
  likewise.
