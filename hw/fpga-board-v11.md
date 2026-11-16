# The FPGA Board V1.1a as a single-board SS1 Micronix machine

The S100Computers **FPGA Board V1.1a** (the 4-layer general FPGA board,
not the FPGA Z80 SBC) plus a USB-serial adaptor, the 1 MB memory and
the VI ribbon is a complete Micronix machine on one board.  The FPGA
runs the MPZ80, the CompuPro SS1 support devices (two 8259s, the 8253,
the MSM5832 and the 2651), the HDCA controller on the microSD, and the
4.47 monitor from block ROM.  The S-100 bus stays available for the
other disk controllers.

**Duplicate-ball caution (section 7):** the V1.1a is electrically the
V2's board at the module connector, but it routes some FPGA balls to
two headers (the P5 odd row duplicates the P6; the P65 group is all
shared with P17/P19) and the P11 6×2 pairs cross balls.  The
documented configurations avoid these.  The plan below uses each ball
once; section 7 lists the duplicates and the allocation.

This is the V2 study's machine (`fpga-sbc-v2.md`) built on the older
board.  The reason to prefer it: no shield to fabricate.  The V1.1 has
the same FPGA module, the same bidirectional S-100 buffers and the same
six level-shifted groups; they are brought out as 8-pin headers plus
the P5/P6 FPGA-ball headers and a large prototyping area, instead of
shield sockets.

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
| VI | P3: VI0–VI7 + `/V_IN_0*`/`/V_IN_1*` + RR9 pull-ups, P63 jumpers |
| SD | P20 adaptor; the four SD signals on the P6 header |
| FPGA I/O breakout | P5/P6 (16×2 each) expose the FPGA balls; P11 6×2 (R9, R8, T7, T8, T9, F16, VCC33) |
| prototyping | P22–P62 (large grid) |
| not present | ATmega328, USB-serial, onboard SRAM, DS1305 RTC |

The V1.1's group balls differ from the V2's and overlap: P17 and P65
share L7/M8/K8/L9, P19 and P65 share T3–T6.  The P5/P6 headers expose
the same FPGA balls directly at 3.3 V, so the memory's address and
control can be wired there and the overlaps do not bind.

## 2. The memory, the VI and the resource budget

The 1 MB is the same two ISSI IS61C5128AS-25TLI 512K×8 parts (25 ns,
5 V) on DIP-to-SMT adapters, socketed in the P22–P62 proto area.

Using each duplicated ball once (section 7), the V1.1's routed pins
for the whole machine are:

| function | pins | notes |
|---|---|---|
| A0–A7 | **P15** (8) | the U33 output group, module-connected |
| A8–A15 | **P16** (8) | the U34 output group |
| D0–D7 | **P19** (8) | the U15 group; T3–T7 driven from here, the P5 duplicates NC |
| A16–A19, /OE, /WE, /CE0, /CE1 | **P17's B9/B8/A7/C8** (4) + **P11's R12/R13/R14/R16** (4) | the P17's four unique balls; the P11 even-row module pins |
| VI0–VI7 | **P12** (8) | the U32 input group; 16-pin ribbon from P3 |
| UART TX/RX | **P6** pins 10/12 (R9/R8) | the FT231X in the proto area |
| microSD | **P6** pins 2/4/6/8 | the onboard P20 adaptor |
| DS1305 SPI | **P6's F_BAR0–F_BAR3** (4) | the diagnostic LED pins, reused |
| switch register | **SW1–SW4** (4) | the front-panel switches; the rest of the 8-bit register from F_V0/F_V1/spare |

That is 31 memory + 8 VI + 2 UART + 4 SD + 4 RTC + 4 switches = **53
new I/O**.  The V1.1's usable group balls are 40 distinct (P12 8, P15
8, P16 8, P17∪P19∪P65 16), plus the P11 even-row's five module pins
(R12–R16, P16) and the P5/P6 extras (SD 4, SW 4, F_V0/1 2, F_BAR 8,
BOARD_RESET, P65_DIR); the S-100 bus uses its own dedicated buffers
on P7/P8 (A0–A23, DI/DO, control/status) and is unaffected.  The
allocation above fits with the P11's P16, the F_BAR4–7 and the F_V0/1
left spare.

The FPGA is the only master of the SRAM (CPU port at the CPU rate;
the DMA port at the 6 MHz bus with the V1.1's bidirectional buffers,
as in `fpga-sbc-v2.md` sections 3 and 8).

## 3. The USB-serial adaptor and the SS1 2651

The adaptor sits in the **proto area** with everything else, not on a
header.  Use a SparkFun FT231X breakout (or equivalent): its VCC from
the proto area's 5 V rail (the breakout's own 3.3 V regulator feeds the
chip), GND from the proto ground, and TX/RX wired to two spare FPGA
balls on the **P6** header:

| adaptor | proto wiring | use |
|---|---|---|
| VCC | proto 5 V | breakout regulator |
| GND | proto GND | |
| TXO | P6 pin 12 (R8) | FPGA receive |
| RXI | P6 pin 10 (R9) | FPGA transmit |
| CTS/DTR | P5 pin 16 (C8) | optional |

R9 and R8 are direct 3.3 V balls, in none of the level-shifted groups;
C8 belongs to the unused P17 group.  The **P11 header is left free**.

The FPGA implements the **SS1 2651** at 0x7c (data), 0x7d (status),
0x7e (mode), 0x7f (command): TxRDY 0x01, RxRDY 0x02; TXEN 0x01,
RXEN 0x04; the transmitter stays enabled.  TxRDY is the slave 8259's
IR6 and RxRDY its IR7.  A small UART engine (shift register + baud
divider from the 50 MHz module clock) carries the bytes to R9/R8; the
2651 has no baud register, so the engine runs at a fixed rate matched
to the host's FT231X setting (e.g. 115200), and the TxRDY/RxRDY
handshake is independent of it.

This is the console for both the monitor's polled `condrv` and the
kernel's SS1 tty — one 2651, as on the real SS1.

## 4. The rest of the SS1 set

- **The 8259 pair** at 0x70/0x71 (master) and 0x72/0x73 (slave),
  CAS-cascaded, master IR7 the cascade; master IR0–IR6 = VI0–VI6,
  slave IR0 = VI7, IR1 the 8253, IR6/IR7 the 2651.  The kernel's
  built-in SS1 probe finds it; all eight VI lines are sources.
- **The 8253** at 0x74/0x77: counter 0, 62500 counts of a 2 MHz
  reference = 32 Hz, which `mio.s` divides to the 8 Hz tick.  Count
  the FPGA's own 2 MHz (the PLL output or a divider), CPU-rate
  independent.
- **The MSM5832 RTC** at 0x7a/0x7b: thirteen BCD digits addressed a
  digit at a time.  The V1.1 has no RTC, so add a **DS1305 module** on
  the FPGA SPI (the P5/P6 spare balls; the same part the V2 carries)
  and back the MSM5832 model with it; the kernel's `ss1_rtcinit` reads
  the year from the chip.  An FPGA-only year counter is the fallback
  if no DS1305 is fitted; it loses the date at power-off.
- **The HDCA** at 0x50–0x53, port-mapped and non-DMA, backed by the
  microSD on the onboard P20 adaptor.  The four SD signals come out on
  the P6 header pins 2/4/6/8; wire them to four FPGA balls (share the
  SPI with the DS1305, separate CS) and implement the SD SPI block
  engine.  The monitor 4.47 boots the HDCA at switch value 0.
- **The monitor** (mon447, 2 KB) in the FPGA block ROM (`rom2k.vhd`
  and a `.mif` from `mon447.bin`), as in `fpga-sbc-v2.md` section 10.4.

## 5. The complete machine

The board plus the proto memory, the VI ribbon, the FT231X adaptor, the
microSD and the DS1305 module is the whole machine:

- MPZ80 CPU, MMU, trap and task engine (`mpz80_seq.v`);
- 1 MB main memory (the two SRAMs);
- the SS1 PIC pair, 8253, MSM5832 and 2651;
- the HDCA disk on the SD;
- the 4.47 monitor in block ROM;
- the S-100 bus master for the other controllers (HD-DMA, DJ-DMA,
  NCR, IDE), with the V1.1's bidirectional buffers, so DMA to the
  onboard memory works as it does on the V2.

The kernel's SS1 profile is its boot path; the disk driver is the
existing `sys/hdca.c`; no new kernel driver is needed.  The hwsim's
SS1 and HDCA models (`d1/ss1.c`, `d1/hdca.c`) already exist; add the
board profile that maps the SD image and the USB-UART stream, as
`fpga-sbc-v2.md` section 10.6 describes.

## 6. Build plan

1. Wire the two SRAM sockets in the proto area: address/control to the
   P5/P6 balls, data to P19; add the decoupling and the 5 V/3.3 V
   rails.
2. Wire the VI ribbon from P3 to P12 with the 10 kΩ pull-ups; remove
   the P63/V_IN jumpers.
3. Fit the FT231X adaptor in the proto area: 5 V/GND from the proto
   rails, TX/RX to the P6 header pins 12/10 (R8/R9); implement the 2651
   and the UART engine; prove the monitor's console.
4. Wire the SD adaptor's four signals to the FPGA SPI; implement the
   HDCA and the SD block engine; boot the 4.47 monitor from the SD.
5. Add the DS1305 module on the SPI; prove `ss1_rtcinit`/`ss1_rtcwrite`.
6. Implement the SS1 PIC pair, the 8253 and the eight VI inputs; run
   the kernel's attach/tickle test on all eight lines.
7. Full boot from the SD, then the S-100 controller DMA tests.

## 7. Duplicate ball routings (investigation)

The V1.1a's module connector (`P7`/`P8`) and its S-100 interface are
the **same nets as the V2** — verified pin for pin (P7 19-51, the
address/data/control group, P5/P6).  The defect is not the module
pinout; it is that several FPGA balls are routed **twice**:

- **The P5 odd row duplicates the P6.**  T3, T4, T5, T6, T7, L7, L9,
  K8 and M8 each appear on both 16×2 headers (`FPGA_T7` is P5-1 and
  P6-15, plus P11-5 and U15-5).  The V2 fixed this by giving P5 the
  P17/P11 balls (B14,E11,A14,E9,A13,D8,A12,B11,D9) and P6 the
  P19/P65 balls.

  This is a **board-level tie**: the two module pins are on the same
  copper, so the FPGA has two balls on one net and **only one of them
  may be an output** — the other must be an input or unused, or the
  two drivers contend.  `FPGA_T6` is the concrete case: P5-3 and
  P6-17 are the two module pins (plus U13-9 and U15-6); drive it from
  one header and leave the other undriven.
- **The P65 group is entirely shared.**  Its eight balls L7, M8, K8,
  L9, T3, T4, T5, T6 are the P17 group's four (L7,M8,K8,L9) plus the
  P19 group's four (T3–T6), so the P16/P19/U15 and P65/U13 buffers
  both see the same FPGA pins.  The V2 re-assigned P17 and P19 to
  different balls, giving its six groups 48 distinct signals; the
  V1.1 has 32.
- **The P11 6×2 odd/even pairs cross balls:** P11-1 R9 / P11-2 R12,
  P11-5 T7 / P11-6 R14.  Do not jumper them.

Everything else — the S-100 bus, the P16/P15 outputs, the P12 and
P19 groups, the P5 even row (the P17/P12 balls) and the P6 — is the
V2's wiring and is correct.  That is why the site's documented
configurations work: they use the non-duplicated pins.

### Workaround

Use each ball once.  A workable allocation for this machine:

- **P16** (outputs) A0-A7, **P15** (outputs) A8-A15, **P19** D0-D7,
  **P12** VI0-VI7.  These groups' balls are on the module (P7/P8/P6)
  and do not overlap.
- A16-A19, /OE, /WE, /CE0/CE1 and the UART TX/RX from **P6** (one
  instance of each); the adaptor's R9/R8 are P6 pins 10/12.
- Leave the **P65** group unused (all its balls are duplicates) and
  the **P11** odd/even jumpers unused.
- The P5 even row (the P17/P12 balls) is spare; the P5 odd row is
  the duplicate set and is not used.
- If a shared ball is needed in two groups, enable only one group's
  buffer at a time.
- For every duplicated net, configure the **second tied FPGA ball as
  an input or leave it unused**; never assign it an output.  The
  P5 odd-row module pins (and the P65 buffer, whose OE is on P5-8)
  are the ones to leave alone.

The board works as the documented configurations do; the single-board
plan above simply avoids the duplicated pins.  A continuity check of
any shared ball against its two headers confirms the duplication on a
given PCB.

## 8. Open items

- The exact P5/P6 ball selection for the memory address/control: the
  P5/P6 nets also carry the switches, LEDs, SD and F_V0/V1; finalize
  against the V1.1 schematic and the FPGA pin plan.
- The adaptor's proto-area power: confirm the proto rails carry 5 V
  and GND; the FT231X breakout regulates its own 3.3 V.
- The P19 data group's direction and OE: U15 DIR is the FPGA's
  `/FPGA_P19_DIR`; confirm its polarity against the data direction.
- The SD and DS1305 share the FPGA SPI; confirm the P6 SD header pins
  and the CS decode.
- The MSM5832/DS1305 conversion (BCD digits, the year) as in
  `fpga-sbc-v2.md` section 10.3.
- The monitor ROM `.mif` and the 4.47 switch values.
