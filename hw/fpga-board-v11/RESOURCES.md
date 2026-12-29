# Board and FPGA resource inventory (V1.1a)

Measured from the current `v11` Quartus project (`v11.qsf`, `v11_top.v`)
and the routed `s100-fpga-v1` board on 2026-12-29.  This supersedes the
older HDCA fit figures in `rtl/README.md`.

## Current FPGA fit

Quartus Prime 22.1std.2 Lite, device **EP4CE10F17C8** (Cyclone IV E):

| resource | used | free |
|---|---:|---:|
| logic elements | 9,057 / 10,320 (88%) | **1,263** |
| combinational functions | 7,473 / 10,320 (72%) | 2,847 |
| dedicated logic registers | 4,621 / 10,320 (45%) | 5,699 |
| LABs (partially or completely used) | 641 / 645 (99%) | 4 |
| user I/O pins | 147 / 180 (82%) | 33 |
| M9K blocks | 8 / 46 (17%) | 38 |
| block memory bits | 65,536 / 423,936 (15%) | 358,400 |
| 9-bit multipliers | 0 / 46 (0%) | 46 |
| PLLs | 1 / 2 (50%) | 1 |

The fit closes timing with no failing paths: `clk50` setup slack
+8.607 ns, 4 MHz PLL clock setup slack +189.744 ns, slow-corner hold
slack +0.328 ns, and minimum fast-corner hold slack +0.097 ns.
LAB occupancy is the real constraint: 99% of LABs are touched even
though 88% of LEs are used, so a new block needs to fit into the
remaining LABs and routing, not just the nominal 1,263 free LEs.

The CPU side dominates the design:

| entity | logic elements | dedicated registers |
|---|---:|---:|
| `t80_wrap` (T80s/T80) | 2,143 | 356 |
| `mpz80_seq` | 4,007 | 2,880 |
| **CPU total** | **6,150** | **3,236** |
| rest of `v11_top` | 2,907 | 1,385 |

Removing both the T80 and the MPZ80 sequencer would leave 2,907 LEs of
non-CPU logic, giving a replacement CPU a hard ceiling of **7,413 LEs**
and 8,935 dedicated-register slots (before touching other blocks).  The
MPZ80 sequencer's 4,007 LEs / 2,880 registers come mostly from the
MPZ80 map/task registers and firmware; those disappear in a Z280 port.

## Spare FPGA pins routed on the board

The fitter has 33 user I/O pins unassigned.  Twenty-one of them are
brought out to board nets/headers and are usable without PCB changes.
All are currently reserved as input tri-stated with weak pull-up in
`v11.qsf`.

### Direct module-pin breakouts

| FPGA ball | access | notes |
|---|---|---|
| T3, T4, T5, T6, T7 | P6-23/21/19/17/15 | also mirrored on P11-9/7/3/1/5; same copper, use once |
| T8 | P6-13 | |
| T9 | P6-11 | |
| T10 | P6-9 | net `/F_V1*`, also legacy P63-5/7; leave P63 open |
| T11 | P6-7 | net `/F_V0*`, also legacy P63-1/3; leave P63 open |
| C9 | P11-11, P5-14 | |
| P16 | P11-10, P7-11 | net `N-00000782` |
| L9, K8, M8, L7 | P6-25/27/29/31 | also U22 A2-A5 (U22 unpopulated) |
| F16 | P7-26 only | dual-purpose `nCEO`/configuration pin; check before using |

### Other unassigned module-pin nets

| module net | board route | possible use |
|---|---|---|
| `/F_SS_SWITCH` | P7-17, SW1 pushbutton, RR5 pull-up | spare pushbutton input (assign in qsf) |
| `/F_S100_PHANTOM*` | P7-12, U10-3 | S-100 PHANTOM input, already level-shifted; unused by RTL |
| `/F_sINTA` | P7-44, U11-2, U14-4 | S-100 sINTA input, already level-shifted; unused by RTL |
| `/F_sXTRQ*` | P7-32, U20-8 | S-100 sXTRQ input channel; unused by RTL |
| `/F_P18` | P8-3, U20-7 to P18-1 | spare buffered channel to the P18 single-pin header; unused by RTL |

The P17/U22 group is **not** an independent spare byte.  U22 is
deliberately not fitted and `P17_OE_n` is tied high.  Its A-side nets
are L9/K8/M8/L7 (the four free balls above) plus B9/B8/A7/C8, which are
the live RAM `/CE0`, `/CE1`, direction readback and `/WE` nets.
Populating U22 or enabling P17 while RAM uses those nets would contend.
P17 pins 5-8 are only duplicates of the four spare balls on P6.

## Board resources and limits

- `RAM0`/`RAM1`: both 512Kx8 sockets and all A0-A18, data, `/WE`,
  `/OE` and separate `/CE0`/`/CE1` lines are in use (1 MB total).  The
  sockets do not have higher address lines routed, so 1 MB is the
  practical maximum without PCB rework.
- `CLOCK0` (nwX287): all shared AD0-AD7 and the four control lines are
  in use; only the module's INT/SQW pins are unrouted.
- `MOD1` (CP2102N Friend): TXD/RXD are used; 5V, 3V, CTS and RTS are
  unused (5V and 3V are outputs and must not be tied to board rails).
- `SW3`: all eight positions are readable; bits 2-7 are the monitor's
  boot-class bits, while positions 1-2 (bits 0-1) have no defined boot
  class and are available as software flags.
- `SW2`: all four positions are used as the diagnostic LED-bar selector
  in the current RTL; they can be repurposed only by changing that RTL.
- `P3`/`P63`: VI0-VI7 and the old `V_IN_0*`/`V_IN_1*` path remain as a
  redundant test header and open jumper block; the direct P3/P13-to-P12
  VI routing makes them unnecessary for normal operation.
- `P4`, `P2`, `P14`, `P10`, `P18`, `P66`, `K2`/`K3`/`K5` and the `JP*`
  jumpers are test/JTAG/strap/buzzer access points, not general I/O.
- Three assigned inputs have no fanout in the current logic
  (`F_S100_PHI`, `F_TMAx`, `F_SIXTN_n`); `P17_OE_n` is a constant high.
  Those pins can be recovered by deleting or reusing their RTL ports.
- The FPGA's own `MOD_LED[3:0]` pins are used for the module LEDs and
  are not available on the carrier headers.
