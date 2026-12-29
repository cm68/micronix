# Replacing the T80/MPZ80 core with a Z280 core (8-bit bus mode)

Investigation note, 2026-12-29.  No RTL was changed.

## Conclusion

A Z280-compatible FPGA core in 8-bit external-bus mode (`OPT = 0`, the
Z80 Bus configuration) is the right bus model for this board: the Z280
then has a 24-bit address and an 8-bit data bus, with Z80-compatible
`MREQ`/`IORQ`/`RD`/`WR`/`M1`/`RFSH`/`HALT`/`WAIT`/`INT`/`NMI`/
`BUSREQ`/`BUSACK` control.  The low address byte shares `AD0-AD7`;
`A8-A23` are separate address pins.  The V1.1a's S-100 path is already
separate 24-bit address and 8-bit data (`F_A`, `F_DO`, `F_DI`), so an
on-FPGA core does not need external latches if it emits a demultiplexed
internal bus.  A core that exposes real Z280 pins needs an `/AS` address
latch and `/DS`/direction glue (small, roughly a few dozen LEs).

There is **no drop-in synthesizable Z280 core** available for this
project.  A local search and a GitHub repository search found board,
assembler, compiler, OS and software-emulator projects, but no
Verilog/VHDL Z280 CPU core.  The work is therefore a new core (or a
substantial extension of T80), not a drop-in replacement.  It is
technically feasible for the Micronix subset, has a plausible fit
budget because the MPZ80 sequencer goes away, but is a large RTL and
software-port project.

## Resource impact

Measured in the current build (`RESOURCES.md`):

- `t80_wrap`: 2,143 LEs, 356 registers.
- `mpz80_seq`: 4,007 LEs, 2,880 registers.
- Combined replaced CPU logic: **6,150 LEs, 3,236 registers**.
- Remaining non-CPU design: 2,907 LEs, 1,385 registers.
- Ceiling for a replacement CPU: **7,413 LEs and 8,935 register slots**
  on the EP4CE10, with timing/routing to be rechecked because the
  current design already touches 641 of 645 LABs.

A realistic Micronix Z280 subset would extend the T80 execution core
with the Z280 register/instruction extensions, system/user mode, the
16-descriptor-pair MMU, trap/interrupt vectoring and the minimal I/O
needed for console/timer.  That is estimated at roughly 4,000-6,000 LEs
total (T80's 2,143 plus about 2,000-3,500 for the extensions), which
fits the 7,413-LE ceiling and would leave the rest of the SS1/HD-DMA
design intact.  This is an estimate, not a synthesis result; the exact
size depends on whether the Z280 bit/multiply/divide/block-I/O and
indexed modes are implemented in the same microcoded style as T80 or
decoded separately.

A full Z280 clone including the 256-byte on-chip cache, four DMA
channels, three counter/timers and the UART, with 16-bit ALU/multiply/
divide, is unnecessary for this machine and would likely exceed the
remaining budget once MMU/system/trap logic is included.  The on-chip
cache can be ignored (descriptor C bits treated as hints) and the
existing FPGA HD-DMA/SD, 8259 pair, 8253, 2651 and MSM5832 can remain.

## What the Micronix port needs from the core

The Z280 porting plan (`src/micronix/sys280/PORTING.MD`) and the
Z280 monitor port (`stand/roms/mon500.s`, `z280.inc`) require:

1. **CPU modes and registers** - user and system modes, MSR/PSW,
   separate system/user stack pointers, `LDCTL`, system stack limit,
   trap control, and the I/O Page Register (24-bit I/O addresses with
   pages FE/FF reserved for on-chip registers).
2. **MMU** - 16 user and 16 system 16-bit descriptor registers, 4K
   unified mode and 8K split program/data mode (`SPD`/`UPD`), master
   control (`FFxxF0`), PDR pointer (`FFxxF1`), invalidation (`FFxxF2`),
   block move (`FFxxF4`) and descriptor select (`FFxxF5`); V/C/WP/PFN
   fields, access-violation trap with PFI, 24-bit physical addresses
   (16 MB range; board local RAM is 1 MB and S-100 extends the rest).
   The monitor already programs descriptors with low nibble `V=8`,
   `C=2` and PFN in bits 15..4, so the descriptor format is fixed.
3. **Traps and interrupts** - `SC`, `RETIL`, `RETI`, privileged and
   divide exceptions, breakpoint-on-halt, access violation, single
   step, 4K-aligned interrupt/trap vector table (ITV pointer), and
   interrupt mode 3 with the 8-bit bus reason code (vector supplied by
   the existing 8259 pair during INTA).  The current T80 IM0 path and
   `mpz80_seq` task/trap registers are removed.
4. **Instruction set used by `ccc -2`/`asz -2` and the kernel** - full
   Z80 base plus Z280 16-bit loads/ALU, multiply/divide, indexed/short
   indexed/PC-relative (RA) addressing, bit/rotate extensions, block
   I/O and the privileged/system instructions above.  T80 cannot simply
   be reconfigured; its decoder, register file and ALU need extension.
5. **Console/timer choice** - `mon500.s`'s Z280 console currently uses
   the on-chip C/T1 at I/O page FE (`0xE8`-`0xEA`) and the on-chip UART
   (`0x10`-`0x18` in page FE) at 19200 baud, and switches the I/O page
   between 0 and FE.  Either implement those small blocks/register
   window in the core and route the core UART to `UART_RX/UART_TX`
   (muxed against the existing FPGA 2651), or add a V1.1a machine
   profile that uses the existing SS1 2651 at page 0 for both monitor
   and kernel.  The latter is simpler for the existing console wiring
   and avoids two UARTs fighting over MOD1; the loader's user-mode
   I/O-page trap remains a software item to solve.
6. **Board/software integration** - adapt `v11_top` to a 24-bit physical
   CPU address and Z280 bus timing while retaining the S-100 status
   generation, wait-state injection (`rtc_busy`, DMA, S-100 ready
   lines) and the existing pHLDA/U17/P21 DMA-master arbitration
   (replace T80 BUSAK with Z280 BUSACK); keep the on-chip DMA unused.
   The Z280 monitor's `z280.inc` currently assumes the Z280 S-100
   board's flash at `0x400000`; the V1.1a has 1 MB SRAM at
   `0x000000-0x0FFFFF` and its selector ROM decoded at `0xFF0000`
   (`ext_sel` in `v11_top`), so the machine profile and memory map
   (`ROMBASE`, `MONPAGE`, `VECPAGE`, `l1boot` copy) must be adjusted.
   The MPZ80 supervisor-mapped `0x402` switch register is not a Z280
   feature; the SW3 boot DIP needs a V1.1a Z280 access mechanism (I/O
   port or memory-mapped strap in the machine glue), and the diagnostic
   LED-bar sources tied to MPZ80 task/trap registers need replacing.
7. **Software bring-up** - the Z280 port still has the known blockers:
   level-2/3 loader entry runs in user mode and cannot change the I/O
   page via privileged `LDCTL`, and the kernel Z280 entry/trap/MMU/
   memory/context-switch port is incomplete.  These must advance in
   parallel with the core; the core is not useful until the monitor and
   loader can run through the same trap/interrupt ABI as the kernel.

## Options

1. **Recommended: a Micronix-focused Z280 core behind the existing
   board bus wrapper.**  Start from T80 (or a new clean core) and add
   the Z280 subset above, initially without on-chip cache/DMA and with
   either the minimal C/T1+UART or the 2651 console profile.  Keep the
   existing MPZ80 build working until the Z280 core passes `sim280`,
   the monitor and the loader on hardware.  Recheck the fit at each
   step; the available ceiling is 7,413 LEs and only 4 free LABs before
   the old CPU is removed.
2. **Use a real Z280 chip.**  The Z280 is a 5 V part with a multiplexed
   low address/data bus, `/AS`/`/DS`, reset BTI strapping and a
   different clock/reset arrangement.  The V1.1a has no Z280 footprint
   and its FPGA module I/O is 3.3 V, so this means a new/adapter board,
   not a modification of this design; the existing `z280-s100` card is
   the separate hardware path for that option.
3. **Full Z280 clone.**  Implementing the cache, four DMA channels,
   three counter/timers and full Z-BUS behavior is unnecessary for
   Micronix, adds verification cost, and is not expected to fit the
   EP4CE10 headroom alongside the existing SS1/HD-DMA logic.  Do not
   take this path unless a future design replaces the SS1 devices with
   the Z280's internal peripherals.
