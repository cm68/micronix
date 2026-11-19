# V1.1a proto wiring — the definitive pin map

This is the authority for the prototype-area wiring.  The overlay
sheets are drawings of it:

- `proto-wiring-addr.png` — A0–A18, /OE
- `proto-wiring-data.png` — D0–D7, SRAM/RTC control, boot DIP
- `proto-wiring-io.png` — VI, console, SD, P3 ribbon
- `proto-wiring-pwr.png` — power and the bodges
- `proto-wiring-dip.png` — the boot DIP / 74LS245 block
- `proto-wiring-legend.png` — the same tables in print form

Every proto part pin is on a hole; the board's X grid is the true
2.54 mm one, the Y rows are slightly off, so the socket rows run
along X and the second row of each socket is bent to fit.

## Placement

| ref | part | top-left (mm) | note |
|---|---|---|---|
| RN2 | 10 kΩ ×8 SIP-9 | 178, 44 | DIP pull-ups to 5 V |
| SW3 | 2×8 DIP switch | 178, 51 | boot DIP, bottom row GND |
| U4 | 74LS245 (DIP-20) | 178, 66 | boot DIP onto the P19 bus |
| U3 | 24-pin nwX287 RTC | 178, 81 | clock/calendar |
| U1 | 32-pin SRAM socket | 178, 101 | /CE0 |
| U2 | 32-pin SRAM socket | 178, 121 | /CE1 |
| J1 | 2×8 IDC | 243, 58 | VI ribbon |
| RN1 | 10 kΩ ×8 SIP-9 | 243, 72 | VI pull-ups to 3.3 V |
| CP2102N | Adafruit Friend | 230, 29 | console, USB at the top edge |
| R1 | 10 kΩ | 240, 120 | nwX287 /RST pull-up |
| R2 | 10 kΩ | 222, 69 | U4 /OE pull-up to 3.3 V |
| C1,C2 | 0.1 µF | 240, 100 / 245, 100 | memory band |
| C3 | 0.1 µF | 250, 100 | memory band |
| C4 | 10 µF | 255, 100 | bulk 5 V |
| C6 | 0.1 µF | 260, 100 | memory band |

## Power

| net | from | to |
|---|---|---|
| 5V | P33-40 | U1-32, U2-32, U3-24, U4-20, RN2-9, C1-1, C2-1, C3-1, C4-1, C6-1, R1-1 |
| GND | P33-1 | U1-16, U2-16, U3-12, U3-16, U3-1, U4-10, CP-GND, SW3 9–16, J1 odd 1–15, C1-2, C2-2, C3-2, C4-2, C6-2 |
| 3V3 | P33-2 | RN1-9, R2-2 |

## Address

| net | from | U1 | U2 |
|---|---|---|---|
| A0–A7 | P15-1..8 | U1-12,11,10,9,8,7,6,5 | U2 same |
| A8–A15 | P16-1..8 | U1-27,26,23,25,4,28,3,31 | U2 same |
| A16 | P11-2 | U1-2 | U2-2 |
| A17 | P11-4 | U1-30 | U2-30 |
| A18 | P11-6 | U1-1 | U2-1 |
| /OE | P11-8 | U1-24 | U2-24 |

## Data

| net | from | U1 | U2 | U3 (AD) |
|---|---|---|---|---|
| D0 | P19-1 | U1-13 | U2-13 | U3-4 |
| D1 | P19-2 | U1-14 | U2-14 | U3-5 |
| D2 | P19-3 | U1-15 | U2-15 | U3-6 |
| D3 | P19-4 | U1-17 | U2-17 | U3-7 |
| D4 | P19-5 | U1-18 | U2-18 | U3-8 |
| D5 | P19-6 | U1-19 | U2-19 | U3-9 |
| D6 | P19-7 | U1-20 | U2-20 | U3-10 |
| D7 | P19-8 | U1-21 | U2-21 | U3-11 |

## SRAM and RTC control

| net | from | to |
|---|---|---|
| /WE | P5-16 | U1-29, U2-29 |
| /CE0 | P5-27 | U1-22 |
| /CE1 | P5-29 | U2-22 |
| /AS | P5-17 | U3-14 |
| /DS | P5-15 | U3-17 |
| R/W | P5-13 | U3-15 |
| /CS | P5-11 | U3-13 |
| /RST | R1-2 | U3-18 |
| MOT | GND | U3-1 |

U3 pins 2, 3, 19, 20, 21, 22, 23: leave alone (RCL 5 V / EXTRAM GND if
fitted).

## VI0–VI7

| net | P3 | J1 | P12 | RN1 |
|---|---|---|---|---|
| VI0 | 2 | 2 | 1 | 1 |
| VI1 | 4 | 4 | 2 | 2 |
| VI2 | 6 | 6 | 3 | 3 |
| VI3 | 8 | 8 | 4 | 4 |
| VI4 | 10 | 10 | 5 | 5 |
| VI5 | 12 | 12 | 6 | 6 |
| VI6 | 14 | 14 | 7 | 7 |
| VI7 | 16 | 16 | 8 | 8 |

J1 odd pins 1,3,5,7,9,11,13,15 = GND.  Do not use the P3 odd contacts.

## Console and microSD

| net | from | to |
|---|---|---|
| CP GND | CP2102N GND | P33-1 |
| CP TXD | CP2102N TXD | P6-12 |
| CP RXD | CP2102N RXD | P6-10 |
| SD CLK | P6-2 | P6-7 |
| SD DO/MISO | P6-4 | P6-1 |
| SD DI/MOSI | P6-6 | P6-9 |
| SD CS | P6-8 | P11-10 |

The CP2102N's 5V/3V pins are outputs; leave them open.  Do not fit the
P63 F_V0/F_V1 straps.

## Boot DIP (SW3, 2×8)

SW3's bottom row (pins 9–16) is GND; the top row (pins 1–8) goes to
U4 A1–A8 and RN2.  Position 1 = bit 0 … position 8 = bit 7.  A switch
**on reads 0, off reads 1**, so the MPZ80 boot classes are enabled
with the position **off**:

| position | bit | value | class |
|---|---|---|---|
| 3 | 2 | 0x04 | multiuser |
| 4 | 3 | 0x08 | floppy |
| 5 | 4 | 0x10 | hdcdma/disk3 |
| 6 | 5 | 0x20 | ide |
| 7 | 6 | 0x40 | scsi |
| 8 | 7 | 0x80 | hdca/disk2 |

U4: A1–A8 = pins 2–9; B1–B8 = pins 18–11 → P19 D0–D7; DIR (1) = 5 V;
/OE (19) = P7-18 (K15, `DIP_OE_n`); VCC (20) = 5 V; GND (10).  R2
pulls /OE to 3.3 V so the buffer is off while the FPGA configures.

The FPGA holds the CPU at reset, drives /OE low, waits for the RTC
bridge to be idle, samples P19 through U15 and latches the byte as the
MPZ80 switch register at 0x402.  Change the DIP and reset to boot a
different class.

## Bodges

| bodge | connection |
|---|---|
| direction control | P21-2 ⇄ P21-4 (fit the P21 2-4 jumper) |
| pHLDA drive | lift U11-3; U11-3 pad → U17-9; U17-11 → JP2-1 |
| pHLDA pull-down | 10 kΩ U17-9 → GND |
| board R1 | **do not fit** (150 Ω pHLDA readback series) |
| JP2 | **do not fit** (RR9 pHLDA pull-up) |
| direction readback | P5-31 → P21-2 |
| buzzer | P5-2 → JP15 (fit) → Q1/SP1 |

## Notes

- **SW2** (P5-19/21/23/25) is FPGA-only: the 0-F diagnostic selector
  for the D1–D8 bar.  The CPU sees the 0x402 switch register, never
  SW2.
- D9 (P7-18) is the DIP buffer /OE, not the heartbeat.
- The LED bar shows the monitor status byte until the first task
  register write, then the SW2-selected source (F = console mirror).
- The buzzer plays a 200 ms tone on each task register write, pitched
  by the task nibble.
- U13 (P65) and U22 (P17) stay disabled; do not wire those headers.
- U1/U2: DIP-32, pin 1 square pad, rows along X; U3: DIP-24 likewise.
