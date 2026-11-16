# FPGA SBC V2 memory and VI shield

The custom shield for the S100Computers FPGA Board V2 that carries the
1 MB main memory, the VI ribbon, and the one level shifter the data
bus needs.  It plugs into the V2's FPGA shield sockets.

| file | contents |
|---|---|
| `shield.kicad_pcb` | KiCad 10 board: placed and netted, **not routed** |
| `shield.svg`, `shield.png` | placement drawing |
| `build_shield.py` | the `pcbnew` script that generated the board |
| `BOM.md` | bill of materials |
| `README.md` | this file |

## Base

The outline, the V2 mating connectors and the mounting are the
S100Computers **FPGA Shield #0** board (`Shield_0_Board.zip` from the
V2 page), converted to the current KiCad format.  The prototype hole
grid and the Arduino 30x2 headers were removed; the perimeter shield
connectors kept.  `build_shield.py` regenerates the board from that
file (KiCad 10 flatpak; the footprint libraries are at
`/app/extensions/Library/footprints` inside the flatpak).

## Circuit

- **U1, U2**: 32-pin DIP sockets for two ISSI **IS61C5128AS-25TLI**
  (512K×8, 5 V, 25 ns) on 1.27 mm DIP-to-SMT adapters — 1 MB.  The
  sockets use the JEDEC 512K×8 pinout: A18, A16, A14, A12, A7..A0,
  DQ0–DQ7, GND, /CE, A10, /OE, A11, A9, A8, A13, /WE, A17, A15, VCC.
  U1's /CE is /CE0 and U2's /CE is /CE1.
- **U3**: 74LVC245 (DIP-20 socket), the 3-bit 5 V→3.3 V receiver for
  the three direct data pins.  A1–A3 = the P19-side D0–D2 (FPGA),
  B1–B3 = the SRAM-side D0–D2, DIR = the spare P11 pin (ball B11),
  /OE = GND, VCC = +3.3 V.
- **J1**: 2×8 IDC header, the 16-pin parallel ribbon to the V2's P3
  header.  Even pins 2,4,...,16 are VI0–VI7; the odd pins ride along
  unconnected.
- **RN1**: 10 kΩ ×8 bussed SIP-9, pins 1–8 on VI0–VI7, pin 9 to +5 V.
- **C1–C3, C5**: 0.1 µF; **C4**: 10 µF.

## V2 interface pin map

| shield socket | pin(s) | net |
|---|---|---|
| P16 | 1–8 | A0–A7 |
| P15 | 1–8 | A8–A15 |
| P11 | 1, 3, 7, 9 | A16, A17, A18, A19 |
| P11 | 10, 11, 12, 13 | /OE, /WE, /CE0, /CE1 |
| P11 | 14 | DIR (data receiver) |
| P11 | 15, 16 | spare |
| P11 | 2, 4, 5, 6, 8 | not used (shared with the P19 data balls) |
| P19 | 1–3 | D0–D2, FPGA side (direct 3.3 V pins) |
| P19 | 4–8 | D3–D7 |
| P17 | 1–8 | VI0–VI7 |
| P60 | 11, 12 | +3.3 V |
| P60 | 13, 14 | +5 V |
| P60 | 15, 16 | GND |

P12 (the V2 P21 input-only half), P65, P4, P23 and P10 are unused on
this shield.

## Ball notes (from the V2 FPGA Shields Pinout)

- P11 pads 1–16 = R9, R12, R8, R13, T7, R14, T8, R16, T9, P16, F16,
  A12, D8, B11, A13, D9.
- P19 pins 1–8 = N9, D14, C16 (direct) then T7, R12, R13, R14, R16
  (level-shifted).
- The five balls T7, R12, R13, R14, R16 appear on both P11 and P19;
  they are used for the data bus (P19), so the control group avoids
  those P11 pads.
- The address and control lines come out at 3.3 V (P16/P15 through
  the base board's '245s; P11 direct).  The 5 V SRAM inputs accept
  3.3 V TTL, so no shield shifter is needed for them.
- P19 pins 1–3 are direct FPGA pins: the 5 V SRAM must not drive
  them, hence U3.  P19 pins 4–8 are the base board's 5 V-tolerant
  245 outputs, so D3–D7 connect directly.
- P17 is the V2's input-only group; the base board's U22 translates
  the 5 V VI lines.  The shield supplies its own 10 kΩ pull-ups.

## Status and next steps

- The board is **placed and netted, not routed**.  The DRC reports
  only the unrouted connections (106) and silkscreen-clearance
  warnings from the Shield_0 socket silks — no shorts, clearance or
  courtyard errors.
- Next: route the memory bus, clean the silkscreen, confirm the V2
  socket mechanical fit and the P11/P19 ball mapping against the V2
  schematic, and check U3's DIR polarity against the FPGA's data
  direction.
- The SD card and USB-UART are not on this shield (P11 carries the
  memory control); they stay on the base board's 328/FT231X path or
  go to a second shield (`../fpga-sbc-v2.md` section 2.2).
