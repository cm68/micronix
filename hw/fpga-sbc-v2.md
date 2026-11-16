# FPGA SBC V2: MPZ80 with a DMA-capable 1 MB memory shield

Design study.  The target is the S100Computers **FPGA Board V2**
(John Monahan's second-generation FPGA S-100 board), carrying the
Morrow MPZ80 CPU-board contract from `fpga-sbc.md`, plus a shield
holding **1 MB of RAM** that an S-100 bus master can write by DMA.

The V1.6 board cannot do the memory part: its S-100 buffers are
master-only, it has no address, DO or control receivers, and its
on-board RAM is on a private bus (`fpga-sbc.md` section 3.15).  The
V2 is different in exactly the way needed: its S-100 level shifters
are bidirectional, and the FPGA drives their direction and output
enables, so the board can also be a bus slave.

## 1. The V2 board

| item | detail |
|---|---|
| FPGA | same WaveShare CoreEP4CE10 module, Cyclone IV **EP4CE10F17C8**: 10,320 LEs, 423,936 RAM bits, 46 M9K, 180 user I/O, 2 PLLs |
| clocks | the module's 50 MHz oscillator; a socketed **2.000 MHz** oscillator P9 on the base board |
| S-100 | connector P13, all 100 pins, every IEEE-696 bus line buffered to the FPGA |
| bus role | permanent master, **or slave/temporary-master target**; P21 selects the static direction, F_DIRECTION_SET switches it dynamically |
| shields | four 8x2 "FPGA shield" sockets plus a 16-pin 3.3 V direct socket; most shield pins pass through 74LVC245 level shifters |
| also on board | ATmega328 (U8) with Arduino headers and an FT231X USB serial, microSD, 4-position DIP SW2, LEDs, buzzer |

There is **no on-board SRAM** on the V2; the 1 MB comes from the
shield.  The MPZ80's local page and map still live in FPGA block RAM.

### 1.1 The S-100 clock lines

The V2 already implements the clock split from `z180-cpu.md` and the
S-100 clock change:

- **PHI, pin 24** is driven from the FPGA (`F_FPGA_PHI`, P7 pin 13)
  through U17/U16 and can be read back (`F_S100_PHI`, P8 pin 7).  In
  the single-clock build the MPZ80 drives it from the CPU clock; in
  the scaled build of section 8 it is the 6 MHz S-100 bus clock.
- **CLOCK, pin 49** is not connected to the FPGA at all: the 2.000 MHz
  oscillator P9 feeds a 74LS04 (U12) and jumper **JP4**, which drives
  pin 49.  It is a fixed timebase with no relationship to the CPU
  clock, as IEEE-696 2.2.9.3 requires.

### 1.2 The S-100 interface seen by the FPGA

From the V2.1b KiCad netlist.  "Module pin" is the WaveShare header
pin (P7/P8); the ball mapping comes from the module pinout (the V2
page cites L16 for the direction read and G16 for F_DIRECTION_SET).

| group | signals | buffer | FPGA-side net | module pins |
|---|---|---|---|---|
| address | A0–A23 | U5/U6/U7 74LVC245 | F_A0–F_A23 | P8 4–22 even, 26–34 even, 36–52 even |
| data in | DI0–DI7 | U3 74LVC245 | F_D8–F_D15 | P8 41,39,37,35,33,31,29,27 |
| data out | DO0–DO7 | U4 74LVC245 | F_D0–F_D7 | P8 25,21,19,17,15,13,11,9 |
| bus control | pSYNC, pSTVAL*, pWR*, pDBIN | U20 74LVC245 | F_pSYNC, F_pSTVAL*, F_pWR*, F_pDBIN | P7 36,53,30,28 |
| status | sMEMR, sWO*, sINP, sOUT, sM1, sINTA, sHLTA, MWRT | U14 74LVC245 | F_s* | P7 54,46,52,50,48,44,42,40 |
| inputs | HOLD*, XRDY, RDY, INT* | U10 74LVC245 | F_HOLD*, F_XRDY, F_RDY, F_INT* | P7 14,4,6,8 |
| inputs | PHI, pHLDA, SIXTN* | U11 74LVC245 | F_S100_PHI, F_pHLDA, F_SIXTN* | P8 7; P7 10,34 |

`BOARD_RESET*` is not on the FPGA module header: it reaches the FPGA
only through the P6/P82 jumper area ("can be brought directly into
the FPGA" on the V2 page).  The MPZ80 build needs only pRESET/pPOC
from the bus plus the FPGA's own reset button; wire BOARD_RESET if
the board's button must reset the machine.

The direction and enable controls are FPGA outputs:

| control | FPGA-side net | module pin | drives |
|---|---|---|---|
| direction override | F_DIRECTION_SET | P7 22 | the P21 direction circuit |
| address buffer OE | F_ADD_OE* | P8 54 | U5/U6/U7 OE |
| DI direction | F_DATA_HIGH_DIRECTION | P8 49 | U3 DIR |
| DI enable | F_DATA_HIGH_OE* | P8 47 | U3 OE |
| DO direction | F_DATA_LOW_DIRECTION | P8 53 | U4 DIR |
| DO enable | F_DATA_LOW_OE* | P8 51 | U4 OE |
| bus control enable | F_BUS_CTL_OE* | P7 20 | U20 OE |
| status enable | F_BUS_STATUS_OE* | P7 38 | U14 OE |
| PHI buffer / master enable | F_FPGA_MASTER_OE* | P8 5 | U16/U17 |

`/DIRECTION` itself is readable on P7 pin 15.  The static strap and
the dynamic override are the V2's P21/K2 "master/slave transfer"
circuit; the exact polarity and the XFER handshake need to be taken
from the V2 schematic before use.

## 2. The memory and VI shield

Two 512K×8, 5 V, 25 ns asynchronous SRAMs (**ISSI
IS61C5128AS-25TLI**), giving **1 MB**.  Each has A0–A18, D0–D7, /CE,
/OE, /WE.  Addresses and data are shared; the two /CE pins select the
bank from A19, or the FPGA drives them directly.

Signal count: 19 address + 1 bank (A19) + 8 data + /OE + /WE + 2 /CE
= 32.  The shield sockets are the V2's paired 8-pin halves; from the
FPGA Shields Pinout:

| shield socket | V2 half | type | use |
|---|---|---|---|
| P16 | P16 | 8 out, 3.3 V | A0–A7 |
| P15 | P15 | 8 out, 3.3 V | A8–A15 |
| P11 | P11 | 16 direct 3.3 V | A16–A18, A19, /OE, /WE, /CE0, /CE1, data DIR |
| P19 | P19 | 8 in/out; pins 1–3 direct 3.3 V, 4–8 5 V | D0–D7 |
| P17 | P17 | 8 input-only, 5 V | VI0–VI7 |
| P60 | P60 | power | +5 V (13/14), +3.3 V (11/12), GND (15/16) |
| P12 | P21 | 8 input-only | unused |
| P65 | P65 | 8 in/out, DIR on the V2's P6 | spare / second shield |

**Address and control** come out at 3.3 V: P16/P15 are the output
halves' level-shifted 3.3 V side, and P11 is the direct 3.3 V group.
The 5 V SRAM inputs accept 3.3 V TTL (VIH 2.0 V), so these lines need
no shield level shifting.  The P11 balls shared with the P19 data
group (T7, R12, R13, R14, R16) are not used for control; the eight
control signals use R9, R8, T8, T9, P16, F16, A12, (D8 or B11), and
one spare P11 ball is the data DIR.

**The data bus needs one shifter.**  P19's pins 1–3 are the direct
FPGA pins N9/D14/C16 (3.3 V only); pins 4–8 are the base board's
5 V-tolerant '245 outputs.  A 5 V SRAM's outputs must not reach the
direct pins, so the shield carries a **3-bit 5 V→3.3 V receiver**
(one 74LVC245, VCC 3.3 V, 5 V-tolerant inputs) between the SRAM's
D0–D2 and P19 pins 1–3, with its DIR from the spare P11 pin.  The
FPGA→SRAM direction passes through at 3.3 V and the SRAM accepts it;
D3–D7 go straight to P19 pins 4–8.  This is the only level shifting
on the shield.

The SRAMs are 32-pin TSOPs; the Zen Room S-100 build mounts each on a
1.27 mm DIP-to-SMT adapter (Mill-Max 3128 pins), so the shield uses
**two 32-pin DIP sockets** for the adapters, wired to the JEDEC
512K×8 pinout (A18, A16, A14, A12, A7..A0, DQ0–DQ7, GND, /CE, A10,
/OE, A11, A9, A8, A13, /WE, A17, A15, VCC).  The 25 ns access fits
the fast CPU's memory cycle (section 8.2).  Decouple each socket and
the receiver; the 5 V and 3.3 V rails come from P60.

### 2.1 The VI lines on the shield

The shield carries the eight VI lines itself with a **2x8 header on
the shield and a 16-pin parallel ribbon to the base board's P3
header**.  The ribbon's even-row wires are VI0–VI7; the odd-row
wires (V_IN_0*/V_IN_1* and the RR9 pull-up nets) ride along but are
left unconnected on the shield.  Shield traces run the eight lines
to the shield's **P17 plug**.  P17's pins are the 5 V side of the
base board's input level shifters (U22), so no shifter is needed on
the shield.

Fit an **8×10 kΩ bussed resistor network** (SIP-9, pin 9 common) to
5 V on the eight VI lines.  The base board's RR9 pull-up network is
on the P3 odd-row nets, not on the even-row VI lines, so it is out
of the shield's path; the S-100 backplane may have its own, but the
shield should not depend on it.

If the lines are routed to P11 rather than P17, put a 5 V→3.3 V
receiver on the shield — the VI lines are 5 V open-collector and P11
is not 5 V tolerant.

The stock V_IN_0*/V_IN_1* path (P3 pins 1/15 through U11 and the P63
jumpers) is unused: remove the P3 jumpers so a line is not driven
into two FPGA inputs.

### 2.2 The SD card and the USB-UART

They are **not on this shield**: P11, the 3.3 V direct group, is
used for the control lines, and only a few of its balls are spare.
The two devices stay on the base board's 328/FT231X path (section
10.1) or move to a **second shield**, which would use the P65 in/out
group for the SD's three outputs and the UART TX, the remaining P11
spares for the SD MISO and UART RX, and the V2's P6 pin 1 to set the
P65 DIR for output.  A one-shield version is possible only if the
memory control moves to P65 and P11 carries the SD/UART; either
split works electrically.

The KiCad board, the bill of materials and the placement drawing are
in `hw/fpga-sbc-v2/shield/`: `shield.kicad_pcb` is placed and netted,
not yet routed; the DRC shows only the unrouted connections and the
Shield_0 socket silkscreen.

## 3. The DMA-in memory function

The FPGA is the only master of the shield RAM.  Two ports are muxed
by bus ownership:

- **CPU port.**  The MPZ80 translator's physical address is compared
  against the 1 MB window.  A hit is served locally, exactly like the
  local page: the S-100 cycle never starts, and the T80 reads/writes
  the shield RAM at full CPU speed.  Task 0's local 1 KB remains in
  block RAM and is not exposed.
- **DMA port.**  When pHOLD is asserted and the T80 grants the bus
  (busak_n), the FPGA raises pHLDA and becomes an S-100 **slave**:
  the address and control buffers are flipped to receive, the DO
  buffer receives the temporary master's write data, and the DI
  buffer is enabled only to return read data.  The FPGA decodes the
  received address; inside the 1 MB window it drives the SRAM, and it
  handshakes RDY/XRDY (or pWAIT) for the access.

### 3.1 Why the V2 can do this

The V1.6 board had a one-way bus interface: the FPGA drove address,
DO and control, received only DI, and could therefore only release
the bus.  The V2 has separate DI and DO 8-bit FPGA groups with
FPGA-controlled direction on each, address buffers with a receive
direction, and control/status buffers that also reverse.  That is
the complete slave path: address in, control in, DO in, DI out.

### 3.2 Memory map

Put the 1 MB at physical bank 0, `0x000000–0x0FFFFF`.  The MPZ80's
bank nibble is A23–A20, so bank 0 is the natural main-memory bank.
The 1 KB local page (`0x000000–0x0003FF`, task 0, virtual below
0x1000) stays private in block RAM; all other addresses in the window
go to the shield.  A disk controller's DMA target is an ordinary
physical address in that window, which the disk driver already
computes from the buffer's PTE.

If the window should not be bank 0, bank-select it with a register or
a compile-time parameter; nothing in the slave path depends on the
choice.

### 3.3 Arbitration and coherency

While the bus is granted the T80 is halted in the T80 busrq/busak
state, so there is never a CPU cycle and a DMA cycle at the same
time; the RAM port mux is the grant state.  There is no cache to
invalidate; a DMA write is visible to the CPU as soon as it resumes.

### 3.4 Wait states

The SRAM is asynchronous, but the path runs through the base board's
level shifters.  The slave asserts RDY/XRDY when write data has been
captured or read data is valid.  The S-100 read/write strobes
(pDBIN/pWR) and pSYNC/pSTVAL are the phase references; the FPGA
samples them on the bus clock (6 MHz in the scaled build) and does
not derive the cycle from PHI.  PHI is the permanent master's timing
signal and is never transferred during a bus exchange (IEEE-696
2.2.9.2), so the MPZ80 must keep driving pin 24 through the grant.

### 3.5 Software

- The kernel's memory size, allocator and PTE map must include the
  1 MB window; with it present the S-100 memory cards can be absent.
- Disk drivers need no change: their DMA address is already the
  buffer's physical address.
- The hwsim needs a model of the new memory region and of the DMA
  slave path; the existing DMA model is the starting point.
- The monitor's boot configuration and memory sizing are the first
  software checks.

## 4. Porting the MPZ80 design

What carries over unchanged:

- `mpz80_seq.v` — translator, map, permissions, trap engine, task
  register and 8-M1 delay;
- the T80 core, local 1 KB RAM and map RAM in block RAM;
- the 8259 pair, the 8250 front ends, the uPD1990/DS1305 clock, the
  MYIDE 82C55/CF decode;
- the bus-cycle state machine, with the local-cycle suppression
  extended to the 1 MB window.

What changes:

- a new top level and Quartus project for the V2 pin map (P7/P8
  header pins to balls);
- the master/slave direction and OE controls of section 1.2;
- the shield RAM controller and the DMA slave port;
- the SS1 support devices and the eight VI inputs (section 9);
- the HDCA-on-SD and the 2651-on-USB devices (section 10);
- the 4.47 monitor in the block ROM, and the console/switch register.

### 4.1 Clocking

The module's 50 MHz feeds the PLL for the CPU.  In the single-clock
build the CPU is 4 MHz and PHI (pin 24) is that clock; in the scaled
build (section 8) the CPU is faster still and PHI is the 6 MHz S-100
bus clock.  CLOCK (pin 49) is the board's 2.000 MHz oscillator,
independent of the FPGA in every build.

### 4.2 Console and front panel

The V2 has no on-board VGA or PS/2; those are on Shield #1, which
would compete with the RAM shield for sockets.  The recommended
console is the on-board ATmega328 plus FT231X USB serial, with the
FPGA's UART wired to a 328 port through the Arduino/shield headers.
That also frees the VGA/PS2 logic (~1,164 LEs) for the memory
controller.

The front-panel switch register at `0x401` needs eight bits; SW2 is
only four.  Use spare shield pins, the 328, or a DIP on the RAM
shield.  This is an open item.

### 4.3 Budgets

| resource | V1.6 image | V2 port estimate |
|---|---|---|
| logic elements | 9,543 / 10,320 (92%) | 8,379 without VGA/PS2 + ~300–500 for the slave memory = 84–86% |
| registers | 5,225 | similar |
| pins | 118 / 180 | S-100 ~76 module pins + RAM shield 32 + console/switches ~12 = ~120 |
| M9K bits | 73,728 (8 M9K) | 8 M9K; the 1 MB is external |

Keeping the VGA/PS2 console would put the design over the EP4CE10;
the serial console is the way to fit both the console and the memory
function.

## 5. Build plan

1. Build the P7/P8 pin-to-ball map for the V2 and create a
   `fpga-sbc-v2` Quartus project; recompile the existing MPZ80 top as
   a master-only design to boot the monitor from the block ROM.
2. Lay out the RAM shield (two 512K×8 SRAMs) and its pin assignment;
   bring up the CPU port with a memory test.
3. Add the slave/DMA port: direction turnaround at pHOLD/pHLDA,
   address decode, DI/DO paths, RDY handshake.
4. Test with a disk controller DMAing into the onboard window; then
   adapt the kernel memory map/boot and the hwsim model.
5. Add the SS1 support devices (the PIC pair, the 8253, the MSM5832,
   the 2651) and the shield's P3→P17 VI path; test the attach and tickle
   on all eight lines.
6. Add the HDCA register model on the SD and the 2651 on the USB
   serial (the 328 service processor); boot the 4.47 monitor from the
   block ROM and the HDCA.
7. Full boot from disk, with no S-100 memory cards installed.

## 6. Open items

- The WaveShare module header-to-ball map: the netlist gives P7/P8
  pin numbers, not balls.  The V2 page identifies L16 (direction
  read) and G16 (F_DIRECTION_SET); build the rest from the module
  pinout before the qsf.
- V2 revision: the production run labelled V2.1b had reversed traces
  and was corrected as V2.1c; confirm which schematic/netlist is in
  hand.
- The shield socket designators differ between the V2 netlist and the
  FPGA Shields Pinout PDF; reconcile them before the shield layout.
- The P21/K2 master-slave transfer circuit and the XFERI/XFERII
  handshake: confirm the polarity, the dynamic direction timing, and
  that the address/control buffers never contend during the
  turnaround.
- The open-collector pHLDA/sINTA drive paths (U23/U28 and the RR2
  resistor network) need schematic verification.
- The DMA read path: the temporary master reads DI; confirm the V2's
  DI buffer can drive the bus while the board is not master, and that
  the DI/DO enables are clean at the transition.
- The V2's PHI buffer enable is part of F_FPGA_MASTER_OE*; the MPZ80
  must keep driving pin 24 through the grant (IEEE-696 2.2.9.2), so
  decouple or override that gate if the V2 circuit drops PHI in slave
  mode.
- The 1 MB window's interaction with the 1 KB local page, the
  monitor's memory sizing, and the kernel's boot parameters.
- Timing through the level shifters plus the 25 ns SRAM at the CPU
  rate (section 8.2).
- The VI path: P3's even pins carry VI0–VI7, the shield's 2x8
  header and 16-pin ribbon carry them to P17, and P17 is the eight
  input-only balls; confirm the pin numbering, the polarity, the
  ribbon connector keying, and that the added pull-ups do not fight
  the bus's open-collector drivers.
- The SD SPI engine: the FPGA's CMD0/CMD8/ACMD41/CMD17/CMD24 sequence,
  the 512-byte sector buffer, the card-detect and write-protect
  inputs, and the SPI clock divider.  The 328/P70 path is the route
  unless a second shield carries the socket.
- The USB-UART: the 328 forwarding or a second shield's part, its
  3.3 V interface, and how the 2651's TxRDY is paced (the UART's
  ready or a fixed rate).
- The SD image: HDCA geometry, the label and slices, and a host-side
  image builder; the HDCA register model must match `sys/hdca.h` and
  the hwsim's `hdca.c`.
- The 2651 model: the status/command bits the SS1 driver reads and
  writes, and the TxRDY/RxRDY wiring to the slave's IR6/IR7.
- The 4.47 monitor `.mif` and the restored `rom2k` block ROM; confirm
  the monitor's switch-register boot values and the HDCA load path.

## 7. Feasibility

The MPZ80 core and the V2's pin budget fit on the same EP4CE10 if
the console moves off the VGA.  The 1 MB shield needs 32 shield I/O,
which the V2's P16/P15/P12/P19 groups supply.  The feature that the
V1.6 board lacks — a slave path into on-board memory for a DMA disk
controller — is present on the V2 in the buffering and direction
controls.  The work is a new top level and pin map, a small RAM
shield, and a slave-memory controller; no change to `mpz80_seq.v` or
the operating system's use of DMA addresses.

## 8. Clock scaling: fast CPU, 6 MHz S-100 bus

The CPU and the S-100 bus no longer have to run at one rate.  Run the
CPU as fast as the FPGA and the 25 ns local memory allow, and run
every S-100 cycle at **6 MHz** — the fastest rate that still meets the
IEEE-696 166 ns minimum period (1/6 MHz = 166.7 ns).  The CPU is
wait-stated whenever it touches the bus; local memory, the local
page and I/O on the shield run at the CPU rate.

### 8.1 Clock domains and the PLL

| domain | rate | source |
|---|---|---|
| CPU, sequencer, 1 MB local port | as fast as it closes; target 20.000 MHz | PLL c0 |
| S-100 bus controller | 6.000 MHz | PLL c1 |
| S-100 PHI, pin 24 | 6 MHz, the bus clock | bus domain |
| S-100 CLOCK, pin 49 | 2.000 MHz | base board P9 oscillator via JP4 |
| VGA, if used | 25.000 MHz | PLL c2 |

The CPU rate is the highest PLL output that closes timing after the
bus bridge and the memory controller are added.  The current image's
worst-case Fmax is 22.79 MHz (slow 85 °C), so **20 MHz** is the first
target with margin, and 25 MHz is the stretch after retiming.  The
next lower rates (18, 16.67, 15, 12.5 MHz) are available by PLL
setting; the CPU clock is a parameter, not a hard-coded 4 MHz.

**Pin 24 changes meaning in this build.**  In the single-clock
designs PHI was the CPU clock.  With the bus deliberately slower, the
S-100 master timing signal is the bus clock: PHI = 6 MHz, because
IEEE-696 2.2.9.2 derives the bus-cycle control timing from the system
clock.  The CPU's internal clock is not a bus signal.  Pin 49 stays
the independent 2.000 MHz.

### 8.2 Local memory at the CPU clock

The 1 MB shield is two **ISSI IS61C5128AS-25TLI** parts: 512K × 8,
5 V, **25 ns**, 32-pin TSOP.  The Zen Room S-100 build mounts each on
a 1.27 mm DIP-to-SMT adapter with Mill-Max 3128 pins so the board can
take a DIP socket; the shield can do the same, or place the TSOP
directly.  Eight such boardlets give 4 MB with no wait states on an
S-100 system, so the two here are comfortable.

The CPU port is: T80 address → map BRAM (1 clk) → physical address →
level shifter → IS61C5128 (25 ns) → level shifter → FPGA.  At 20 MHz
the T80's 3-T-state memory cycle is 150 ns; the map lookup is one
50 ns clk and the SRAM plus the two level-shifter passes are about
40 ns, so the access fits with the map read pipelined.  The local
page and map are BRAM and one cycle.  If the path misses at the
chosen rate, add one CPU wait state before lowering the clock.

### 8.3 The S-100 bus at 6 MHz and the CPU wait

The bus controller is a 6 MHz state machine.  It latches the CPU's
MREQ/IORQ, address and write data, runs the S-100 cycle
(pSYNC/pSTVAL/pDBIN/pWR, RDY sampling), returns read data to the CPU
domain, and releases wait_n.  A 6 MHz cycle is 166.7 ns, so a 20 MHz
CPU (50 ns a T-state) spends several extra T-states in every S-100
access — the 166.7 ns cycle plus the request/completion handshake.
The bridge crosses 20↔6 MHz with handshakes; nothing combinatorial
crosses the domains.

Memory and I/O are both 6 MHz but are different S-100 cycles.  A
memory cycle drives sMEMR/sWO (and MWRT for a write) with the full
24-bit address; an I/O cycle drives sINP/sOUT with A0–A7 (or A8–A15
when the MPZ80's I/O mask is set) and A16–A23 zero.  The controller
decodes the latched MREQ/IORQ, asserts the matching status strobes,
and runs the same pSYNC/pSTVAL/pDBIN/pWR and RDY handshake for both.
The CPU waits the same way for either; the 1 MB local RAM never
enters the bus state machine and runs entirely at the CPU rate.
On-board I/O — the 8250s, the uPD1990, the IDE — is decoded locally
like the local page and is full speed too; only S-100 memory and
S-100 I/O take the 6 MHz cycle.

The 6 MHz cycle meets the 166 ns minimum; the maximum is 2000 ns, so
the RDY timeout must be at most 2 µs (11 bus clocks), not the 15 CPU
clocks used at 4 MHz.  A slave that needs longer than the 166.7 ns
slot asserts RDY/XRDY and the controller holds the cycle; the timeout
is the give-up.  The pSYNC/pSTVAL/pDBIN/pWR pulse widths and the
70/40 ns address and status setup are generated by the 6 MHz state
machine and checked against Table 8.

The DMA slave memory is on the 6 MHz side too: the temporary master's
cycle is sampled by the bus controller, the SRAM is read or written,
and XRDY is asserted when the data is valid.  The CPU is halted for
the grant, so the fast CPU port and the DMA port never contend.

### 8.4 The machine simulator

Make the CPU rate a runtime parameter: config `cpu.hz` (default
4000000) and `-C <hz>`, e.g. `-C 20m`.  `CPU_HZ` (hwsim.c:889) is the
only conversion from simulated microseconds to T-states; replace its
uses (simnow64 :911, the exit ratio :960, recurring_time_out :1045,
time_out :1124, the fast build's batch bound :1157) and the comments
in d1/mpz80.c:44-59.  Every device turnaround that goes through
simnow64()/time_out() scales; the wall-clock timers (uPD1990, 8253)
stay host-time; the T-states are clock-independent.

The hwsim models the CPU at the configured rate but **not** the
6 MHz bus: there is no pHLDA or ready/wait model (ARCHITECTURE.md),
and I/O completes inside the instruction.  So the hwsim validates the
OS and drivers at the CPU rate; the bus latency and the bridge are
RTL simulation only.  The 1 MB is the flat physical memory (`-m 1m`).

Run the boot and the disk-controller matrix at `-C 20m` and at the
4 MHz baseline with the same test set; the timing-sensitive drivers
(disk step/settle, boot timeouts, console) must not regress.  The
bus-rate effect on throughput is not visible here.

### 8.5 RTL simulation

Two clocks: the CPU rate (20 MHz target) and 6 MHz.  Testbench: the
sequencer, the CPU/1 MB port, the 6 MHz bus controller, an S-100
temporary-master model and the SRAM model.  The T80 is VHDL and the
rest Verilog; use Questa/ModelSim-Intel, or a Verilog testbench
around the sequencer with a behavioral CPU and the T80 verified
separately.

Tests: local memory at the CPU rate; map, trap window and task
switch; an S-100 access with the CPU wait-stated (measure the added
T-states); the 6 MHz pulse widths against Table 8; the RDY timeout
≤ 2 µs; the DMA slave writing the 1 MB at 6 MHz; the grant
turnaround.

Static: `create_clock` 20 MHz (50 ns) and 6 MHz (166.667 ns); re-fit
after the bridge and memory controller.  The current worst case is
22.79 MHz, so 20 MHz closes with margin; 25 MHz needs a re-fit and
possibly retiming.  The SRAM and level-shifter paths are board-level
I/O constraints.

### 8.6 Software timing

The monitor's delay loops and the kernel's startup delays shorten
with the CPU rate; the disk step and settle rates are programmed
values and do not.  S-100 I/O is now slower relative to the CPU than
on a 4 MHz machine, so boot and console timing change.  The 20 MHz
hwsim run shows the OS side; the RTL sim shows the bus side.

### 8.7 Acceptance and risks

- **hwsim:** `-C 20m` boots and the disk matrix passes with no new
  retries; the 4 MHz run is unchanged.
- **RTL:** the 20/6 MHz testbench passes; every S-100 cycle is at
  least 166 ns (or longer when wait-stated); the local memory is
  no-wait at 20 MHz; the fit closes.
- Risks: the CPU rate versus the fit after the bridge; the
  map-plus-SRAM path at 20 MHz; the 20↔6 MHz handshake; the 6 MHz
  pulse widths; the RDY timeout; the monitor constants; the
  pin-24 decision above.

## 9. Vectored interrupts: the SS1 pair and all eight VI lines

The S-100 bus has eight vectored-interrupt lines, VI0–VI7 (active
low, open collector).  The MPZ80 replaces the machine's support board
with the FPGA's own devices.  The kernel already has a full-eight-line
profile for exactly the support board wanted here — the CompuPro
SS1 — and its probe runs first.

### 9.1 What the V2 routes, and the shield path

All eight VI lines — S-100 pins 4–11 (VI0–VI7, active low, open
collector) — reach the **P3** 8x2 header, one per even pin:

```
 P3 pin  2  4  6  8 10 12 14 16
 VI      0  1  2  3  4  5  6  7
```

The odd row is the selector side: P3 pin 1 is V_IN_0*, pin 15 is
V_IN_1* (through U11 to the P63 jumpers and the FPGA), and pins
3/5/7 and 9/11/13 are the RR9 pull-ups.  The base board therefore
brings only **two** VI lines to the FPGA; the stock setup jumpers two
of the even pins across to V_IN_0*/V_IN_1*.

For all eight, the **shield carries them**: a 2x8 header on the
shield and a 16-pin parallel ribbon to P3; the ribbon's even-row
wires are the eight VI lines, and the shield's traces run them to
its P17 plug (section 2.1).  P17 is eight 5 V input-only pins (U22;
balls C8/A7/B8/B9/A14/E11/B14/E9), is free (the SRAMs use
P16/P15/P11/P19; the SD/UART are not on this shield), and the base
board's U22 does the 5 V→3.3 V translation — no shifter on the
shield.

If the lines are routed to P11's direct 3.3 V pins instead of P17,
put a 5 V→3.3 V receiver on the shield (P11 is not 5 V tolerant).
The shield fits its own 10 kΩ pull-ups to 5 V on the eight lines
(section 2.1); remove the P3 jumpers to V_IN_0*/V_IN_1* so a line is
not driven into two FPGA inputs, and ignore the stock V_IN_0/1 path.

A 74AHCT244 rework to eight spare balls, or the P65 in/out group
with its DIR strapped to input by the shield, are the remaining
alternatives.  The lines are active low and the 8259 IR inputs are
edge-sensitive: invert in the FPGA as the present design does, or
program the edge polarity.

### 9.2 The SS1 pair: the full set in one existing profile

Emulate the SS1's support devices at their ports and the kernel needs
no new discovery:

| device | ports | role |
|---|---|---|
| master 8259 | 0x70, 0x71 | IR0–IR6 = VI0–VI6; IR7 = the slave's cascade |
| slave 8259 | 0x72, 0x73 | IR0 = VI7; IR1 = the 8253 heartbeat; IR6/IR7 = the 2651 |
| 8253 | 0x74, 0x77 | counter 0, 2 MHz, count 62500 = 32 Hz, slave IR1 |
| MSM5832 RTC | 0x7a, 0x7b | the calendar, backed by the DS1305 |
| 2651 USART | 0x7c–0x7f | the console, on the USB serial (section 10.2) |

The pair is CAS-cascaded with master IR7 as the cascade.  The kernel's
`pic_init` SS1 probe (the first block in `sys/pic_init.c`) programs
and probes it; the line table is the SS1 one — VI0–VI6 on the master,
VI7 on the slave — and the console, timer and RTC init are
`ss1_uart_init`, `ss1_clockinit` and `ss1_rtcinit`.  **All eight VI
lines are sources; no board-ID probe and no new kernel profile are
needed.**

The SS1's on-board sources on the slave (IR1 the timer, IR6/IR7 the
UART) are the SS1's own; the S-100 VI lines are the master's IR0–IR6
and the slave's IR0.  The real SS1 is a separate S-100 card; the FPGA
presents its devices on the CPU board, which the kernel cannot tell
apart.

This is also the natural home for the board's two real devices: the
USB serial becomes the 2651, and the HDCA disk on the SD is the SS1
machine's disk (section 10).

### 9.3 Kernel and simulator

- No new kernel profile: the SS1 probe already exists, and the SS1
  UART/timer/RTC drivers (`sys/ss1_uart.c`, `sys/ss1_clock.c`,
  `sys/ss1clk_init.c`) work unmodified against the emulated ports.
- The hwsim already models the SS1 devices (`d1/ss1.c`, the 8253 and
  2651) and the HDCA (`d1/hdca.c`).  Add the board profile that
  combines them, so the simulator boots the single-card machine the
  same way (section 10.6).
- The vector table and the INTA path are unchanged: the master's
  table at 0x200, the slave's CAS table at its 32-byte boundary, and
  the 3-byte CALL.
- The VI path (P3 → P17) is still required: the board itself
  buffers only V_IN_0/1.

### 9.4 Build plan addition

The shield's P3→P17 VI path, the SS1 PIC pair and its support devices,
then the attach and tickle test with a source on each of the eight
lines.

## 10. The two on-board devices: SD as the HDCA, USB serial as the 2651

The FPGA board plus the RAM shield is then a complete Micronix
machine: MPZ80 CPU, 1 MB local RAM, the SS1 support devices, an HDCA
disk on the microSD card, and the console on the USB serial.  The
S-100 bus remains for the other controllers.

### 10.1 The SD card as the HDCA

The HDCA is the port-mapped, non-DMA Winchester controller
(`sys/hdca.h`, `sys/hdca.c`): 0x50 control/PSR, 0x51 command/SSR,
0x52 function/interrupt clear, 0x53 data; 1 KB of controller RAM (512
header + 512 data) with an auto-incrementing pointer; commands
RAMDATA/RAMHDR/READSEC/READHDR/WRITESEC/WRITEHDR; PSR/SSR status;
the 512-byte sector reached at data pointer + 2.  The FPGA implements
that register model; the SD card holds the image, one 512-byte
sector per SD block, with the HDCA geometry and the Micronix disk
label and slices.

Because the HDCA is **non-DMA**, the 4.47 monitor's HDCA boot works
with plain port I/O: the monitor's switch register value 0 selects
the HDCA boot (`mon447.s`).  The DMA controllers (HD-DMA, DJ-DMA,
NCR, IDE) remain supported on the bus, and the HDCA — the least
likely real card — has no real counterpart to conflict with.

The SD hardware: the memory/VI shield does not carry a microSD —
P11's direct pins are the memory control group (section 2).  The
board's own microSD adaptor (P20, brought out at P70) stays the
route: the 328 runs the SD and serves blocks to the FPGA over the
header pins, or a second shield carries the socket on P65 + the
spare P11 pins.  Confirm the P70 pinout before using the board's
adaptor directly.

The image format is the HDCA disk image the hwsim's `hdca.c` model
also reads (label block 0, slice table, Micronix filesystem).  Build
it on the host with the Micronix tools, or format it in the guest.

### 10.2 The USB serial as the SS1 2651

The SS1 console is the 2651 USART at 0x7c (data), 0x7d (status),
0x7e (mode), 0x7f (command): TxRDY 0x01 and RxRDY 0x02 in the status,
TXEN 0x01/RXEN 0x04 in the command, no baud programming.  The
transmitter stays enabled; the kernel's SS1 console driver
(`sys/ss1_uart.c`) paces the queue by masking/unmasking the slave's
IR6 (TxRDY), and RxRDY is the slave's IR7.  The FPGA implements the
2651 register model; the byte stream is the board's FT231X, wired to
the 328's UART, so the 328 must forward the bytes to the FPGA (or a
jumper takes the FT231X lines to the FPGA, or a second shield carries
its own USB-UART).

The monitor's polled console (`condrv`) and the kernel's SS1 tty both
use this one 2651.  With no VGA on the V2 the LE budget improves too
(section 4.3).

### 10.3 The rest of the SS1 set

- **8253 heartbeat:** counter 0 at 0x74, control at 0x77; the kernel
  programs 62500 for a 2 MHz clock = 32 Hz, and `mio.s` divides by
  four to the 8 Hz tick.  The model counts a fixed 2 MHz reference
  (the PLL or a divider), not the CPU clock, so the rate is
  CPU-rate independent.  Its OUT is the slave 8259's IR1.
- **MSM5832 RTC:** 0x7a command / 0x7b data, thirteen BCD digits
  addressed a digit at a time; backed by the DS1305, which already
  provides the calendar.  The kernel's `ss1_rtcinit` reads the year
  from the chip (unlike the uPD1990), and the DS1305 supplies it.

### 10.4 The ROM

The 4.47 monitor is 2 KB (`mon447.bin`).  Put it in FPGA block RAM,
initialized in the bitstream: restore the 2 KB block ROM
(`rtl/rom2k.vhd`) and build its `.mif` from `mon447.bin` with
`tools/bin2mif.py`.  The V2 has no JEDEC ROM socket; the block RAM
is free (the 1 MB is external and only 8 M9K are used).  The 4.47
monitor boots the HDCA from the switch register (value 0), so the
64 KB mon500 selector image is not needed for the single-card
machine.

If the mon500 multiboot path is wanted later, its monitor and 64 KB
selector need external storage — the SD card, the 328's flash (too
small for the selector alone), or the FPGA's EPCS16 configuration
flash.  That is a separate build; the 4.47 single-card build does
not depend on it.

### 10.5 The single-card machine and co-existence

The FPGA board plus the shield is the machine: MPZ80 CPU, 1 MB main
memory, the SS1 PIC pair with all eight VI lines, the 2651 console on
USB, the 8253 heartbeat, the MSM5832 RTC, and the HDCA disk on the
SD.  The S-100 bus still carries the other controllers and their VI
lines; the monitor's switch selects the boot (0 = HDCA, 8 = HD-DMA,
0x10 = DJ-DMA, other values jump to the memory address).  No S-100
memory card is needed, and none of the on-board devices is a DMA
controller, so the DMA path (section 3) belongs to the bus.

### 10.6 Kernel, hwsim and tools

- The kernel's SS1 profile is the boot path; the disk driver is the
  existing `sys/hdca.c`; no new driver is required.
- The hwsim already has the SS1 devices (`d1/ss1.c`, the 8253/2651)
  and the HDCA (`d1/hdca.c`).  Add the board profile that maps the
  SD image to the HDCA and the USB-UART byte stream to the 2651, so
  the simulator can boot the single-card machine exactly as the FPGA
  will.
- The SD image builder and the monitor `.mif` are host tools; keep
  them with the FPGA project.

## 11. References

- `hw/fpga-sbc.md` — the V1.6 MPZ80 design and its DMA limitation.
- `hw/z180-cpu.md` — the PHI/CLOCK pin contract.
- IEEE Std 696-1983, `publicdocs/IEEE_696_1983.pdf` — pins 24 and 49,
  and the bus-exchange rules.
- S100Computers FPGA Board V2 page and design files:
  `s100computers.com/My System Pages/FPGA Board V2/` — the V2.1b
  KiCad netlist, schematic, and `FPGA Shields Pinout.pdf` were used
  for this study.
- `hw/fpga-board-v11.md` — the same machine on the FPGA Board
  V1.1a, with the USB-serial adaptor, the shield-less memory/VI
  wiring and the complete SS1 device set.
- The Zen Room, "25ns DIP SRAM":
  `zen-room.org/the-zen-room/25ns-dip-sram` — the IS61C5128AS-25TLI
  on a 1.27 mm DIP-to-SMT adapter, and the no-wait-state S-100
  boardlet experience.
- Device contracts: `sys/hdca.h`, `sys/hdca.c` (HDCA), `sys/pic_init.c`,
  `sys/ss1_uart.c`, `sys/ss1_clock.c`, `sys/ss1clk_init.c` (the SS1
  pair, 2651 and 8253), `src/hwsim/d1/hdca.c`, `d1/ss1.c` (models),
  `src/micronix/stand/roms/mon447.s` and `mon447.bin` (the monitor).
