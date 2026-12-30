# z280-tiny

A deliberately small, microcoded Zilog Z280-compatible CPU core for the
Micronix FPGA work.  It targets the 8-bit Z80 bus configuration
(`OPT = 0`), uses a decoupled fetch/decode front end and a compact
microsequencer, and balances area against short microcode sequences.

This is an initial bring-up implementation, not a complete Z280.  It
already executes a useful Z80 base subset plus the Z280 system/MMU/trap
mechanism needed by the monitor and kernel port.  The microarchitecture
and microcode toolchain are built so missing instructions can be added
without designing random-logic FSMs.

## Structure

| path | contents |
|---|---|
| `rtl/z280_tiny.v` | front end (`z280_front`), bus interface, microsequencer/datapath (`z280_exec`), and combinational MMU translator (`z280_mmu_xlate`) |
| `rtl/z280_alu.v` | shared 8/16-bit ALU with Z80 S/Z/H/PV/N/C flag generation |
| `rtl/z280_dma.v` | four-channel on-chip DMA controller and register file |
| `rtl/z280_cache.v` | 256-byte fully-associative on-chip cache and fixed-address memory |
| `gen/gen_core.py` | microcode assembler + decoder-table generator |
| `rtl/z280_ucode.hex` | generated 4096 x 48-bit control-store image (inspection) |
| `rtl/z280_ucode_lo.hex`, `rtl/z280_ucode_hi.hex` | two 21-bit block-ROM halves used by the fitter |
| `rtl/z280_decode.hex` | generated 2048 x 16-bit prefix/opcode decoder table |
| `rtl/z280_defs.vh` | generated trap microcode entry addresses |
| `sim/tb_basic.v` | base load/store/ALU/CALL/RET/PUSH/POP smoke test |
| `sim/tb_isa.v` | indexed IX/IY, CB bit/rotate, DJNZ, conditional CALL test |
| `sim/tb_z280.v` | control registers, user/system stacks, privileged trap, SC, RETIL, flat/split MMU, access violation/PFI |
| `sim/tb_local.v` | fast local memory port: local fetch/data/stack/cache/write-buffer traffic with no S-100 bus cycles, non-local fallback, BTI strap/LM wait states and software speed change |
| `sim/tb_int.v` | mode-3 interrupts, vectored line A, single-step trap |
| `sim/tb_more.v` | 16-bit arithmetic, EX (SP), block memory/I/O, LDUD/LDUP, byte/word multiply/divide and divide trap |
| `sim/tb_async.v` | asynchronous core/bus clock CDC test |
| `sim/tb_precise.v` | precise-trap writeback inhibit, tagged PC, and divide-reason preservation |
| `sim/tb_alu16.v` | 16-bit pair register file, pair flags, EX AF/EXX, POP AF |
| `sim/tb_edext.v` | LDA/ED extended addressing, word loads/stores, RLD/RRD, IN/OUT r,(C), TSTI, I/R |
| `sim/tb_ea.v` | embedded effective-address SP+d16 wrap, indexed byte/word forms, word +1, RMW write-back |
| `sim/tb_irq2.v` | interrupt modes 0/1/2, HALT/NMI wake, privilege checks, breakpoint/single-step SSP |
| `sim/tb_superext.v` | DD/FD super-extended SR/X/BX/RA/DA byte and word operand fields |
| `sim/tb_superext2.v` | prefixed stack/exchange, JP/CALL and relative forms |
| `sim/tb_superext3.v` | prefixed ED word, EX, LDUD/LDUP, IN/OUT, MUL/DIV/ADDW/CPW forms |
| `sim/tb_dma.v` | DMA registers, flowthrough/flyby transfers, RDY/burst/continuous, priority, linking, EOP and interrupts |
| `sim/tb_cache.v` | cache hit/miss, write-through, write buffer, nonblocking burst fill, PCACHE, instruction/data enables, fixed mode, LRU, TSET and MMU cacheable inhibit |

Build and run the simulations from this directory:

    make            # generate ROMs and run all testbenches
    make gen        # only regenerate microcode/decoder ROMs
    make clean

The `$readmemh` paths are relative (`rtl/...`), so run the simulator from
this directory.

## Architecture

### Clock domains and the asynchronous bus bridge

The core has two clock inputs:

- `clk_core` runs the front end, decoder, microsequencer, datapath, MMU
  and traps.  On the V1.1a this can be the 50 MHz oscillator; it is not
  tied to the bus timing.
- `clk_bus` runs the external bus cycle generator and the asynchronous
  CDC bridge.  On the V1.1a this is the 4 MHz PLL/bus clock (S-100 PHI
  timing and board peripherals).

`z280_tiny` synchronizes reset release independently into each domain
and crosses the bus interface with a request/acknowledge toggle
protocol.  The core-domain arbiter latches a fetch or data/IO request
(`pa`, `we`, `io`, `m1`, write data), holds the payload stable for one
core clock, then toggles the request bit.  The bus domain synchronizes
the toggle, runs the external cycle at `clk_bus` with `wait_n`, captures
the read byte, and toggles the acknowledge back; the core domain
synchronizes that acknowledge, captures the stable read byte, and
returns `done` to the requester.  The multibit payload and read data are
held stable across the handshake, so no multi-bit synchronizer is
needed.

This makes microcode execution asynchronous to the bus clock: register
micro-ops, trap/MMU sequencing and decoder activity run at `clk_core`,
while only actual bus cycles wait for `clk_bus` (and external `wait_n`).
The simulation testbenches drive both clocks from the same source for
speed; `sim/tb_async.v` runs `clk_core` at 50 MHz against an
asynchronous `clk_bus` to exercise the CDC path.

### Fast local memory path

`z280_tiny` exposes a synchronous fast-local-memory port in the
`clk_core` domain:

    local_addr[23:0]   request physical address
    local_sel          board decode: this address is local
    local_req          local access request
    local_we           write enable
    local_wdata[7:0]   write data
    local_rdata[7:0]   read data
    local_ready        board: access complete / read data valid

Cache fills, uncached data reads/writes, write-buffer drains and
non-flyby DMA memory requests assert `local_req` and complete on
`local_ready` when `local_sel` is set.  They never enter the
asynchronous S-100 bus bridge or drive the external bus pins.  The
board computes `local_sel` combinationally from `local_addr`; it can
tie `local_ready` high for a zero-wait-compatible local memory or hold
it low for wait states.  The request address/control/data remain stable
until `local_ready`; for writes the board should perform the write when
`local_req && local_we && local_ready`.  I/O, interrupt acknowledges and
DMA flyby cycles always use the normal bus path.  The local port can
therefore serve local ROM/selector or on-board SRAM at core speed while
everything else remains an S-100 cycle.

Local access timing is controlled by the Z280-visible Bus Timing
registers: **BTI.LM** (`BTI[3:2]`, 0-3 automatic wait states for
A23=0 local accesses) and **BTC.HM** (`BTC[3:2]`, 0-3 for A23=1).  The
wait states delay assertion of `local_req`; `local_ready` can add board
wait states after that.  At reset, if WAIT is asserted (`wait_n` low)
during reset release, `di`/AD0-AD7 is captured as the BTI strap (for
example `0x8E` = CS/CPU÷4, LM=3 waits); otherwise BTI resets to `0x80`
(LM=0).  Software `LDCTL` writes to BTI update LM and MP while
preserving CS/BS and reserved bits, so a board can strap slow for bring
up and later clear LM for zero-wait local memory.

### Decoupled front end (`z280_front`)

The front end owns the architectural program counter and fetches the
instruction stream.  It handles `DD`/`FD`/`CB`/`ED` prefixes, looks up
`{prefix_table, opcode}` in the decoder ROM, fetches up to three operand
bytes into a bundle, and hands the execution engine:

    entry (11-bit microcode address), pfx (0/1/2), ir, op0..op3,
    bundle_pc (instruction address), next_pc (address after operands)

Instruction fetch goes through the same combinational MMU translator as
data accesses, with `program=1` and the current user/system mode.  A
fetch page fault enters the access-violation trap bundle directly.

The decoder and execution engine are separate clocked state machines
with a valid/retire handshake.  The front end also supports limited
operand-read pipelining: when the decoder supplies the exact operand
count, it publishes the decoded entry/tag/length immediately and
streams the operand bytes while the engine starts operand-independent
setup.  `op_rdy[3:0]` marks which operand bytes are present; the engine
stalls only a micro-op that depends on an operand byte not yet ready,
and always waits for the complete operand bundle before retiring.  For
example, `CALL nn` can push the already-known `PC_NEXT` return address
while the target address bytes are fetched, and `PUSH imm16` can
compute `SP-2` before the immediate arrives; the byte writes wait for
those operand bytes.  Early start is restricted to instructions whose
operand bytes remain in the same already-valid 4K page as the fetched
opcode/prefix byte, preserving precise fetch-fault behavior.

### Instruction tags and precise traps

Every front-end bundle carries an explicit instruction tag: a rolling
sequence number, the fetch-time privilege bit, the 16-bit instruction
start/next PC, and a 3-bit MMU/control epoch.  Prefixes and operand
bytes share one tag; the execution engine latches it when accepting a
bundle and uses the latched PC/mode for relative branches, trap frames,
single-step, data translation and stack selection.  Writes to MSR,
control registers or MMU state bump the epoch; a bundle whose tag no
longer matches the current privilege or epoch is rejected by asserting
`front_flush`, which discards any prefetched state and restarts from the
tagged instruction boundary.

The async bridge carries the same tag with each fetch/data/IO request
and echoes it back with the acknowledge; the core accepts a response
only when the returned tag matches the outstanding request.

Architectural register/flags state is double-buffered: micro-ops update
a working bank (`rf`/`f_reg`) while committed architectural state lives
in `rf_arch`/`f_arch`.  A normal `RETIRE` commits the working bank.  A
synchronous trap enters through `WB_ABORT`, which inhibits the faulting
instruction's pending writeback by discarding the working bank back to
the committed state before trap entry; the `TRAP_DIV` path keeps the
working flags (the exception reason) while still discarding register
writes, matching the Z280 divide-exception rule.  No per-write undo log
is needed, and memory writes are preflighted by translation before the
bus cycle starts.

### Microcode engine (`z280_exec`)

- Control store: 48-bit microinstructions in M9K block ROM:
  `op[4:0]`, `a[5:0]`, `b[5:0]`, `opt[6:0]`, `cond[5:0]`,
  `target[11:0]`, `useq[1:0]` (none/call/uret/retire) and `hctl[3:0]`
  (main-result-to-MAR and main-result-to-PC horizontal bypasses).
- `z280_ucode_lo/hi.hex` currently have **1766 valid microcode words**
  (padded to 4096); the 24-bit halves let Quartus infer the control store
  as M9K block ROMs rather than logic.  The decoder ROM has separate
  base, DD, FD, ED, DD+ED, FD+ED and CB tables for Z280's
  super-extended prefixed addressing forms.
- Register file: 16 x 16-bit flip-flop pairs with two pair-read muxes
  and one pair-write port with byte-lane enables, plus the separate
  active-flags register (the AF pair splits A and F across the pair and
  flag registers).  Pairs are `BC`, `DE`, `HL`, `AF`, their alternates,
  `IX`, `IY`, `SSP`, `USP`, and four temporary pairs.  The same 256
  storage bits as the earlier 32 x 8 file now support full 16-bit
  operand reads/writes; byte micro-ops use low/high lane selects and
  byte write enables.
- User and system stack pointers are fixed physical pair registers
  (`SSP` pair 10, `USP` pair 11); the currently active logical `SP`
  is selected dynamically from the MSR user bit (and a trap-entry
  `FORCE_SYS` flag).  Mode changes and `RETIL` therefore switch stacks
  without copying registers.
- One shared 16-bit ALU performs all 8-bit and 16-bit arithmetic, logic,
  rotates/shifts and DAA.  8-bit operations use the low byte path with
  the original Z80 flag rules; 16-bit operations include the Z80
  `ADD HL,rr` flag-preserve mode and full Z280 16-bit flags.  Pair
  inc/dec, pair loads/stores, `ADD/ADC/SBC HL,rr`, `ADDW/SUBW/CPW`,
  block pointer updates and word multiply/divide steps each map to one
  or two pair ALU micro-ops instead of byte-pair chains.  `MAR` remains
  a 24-bit byte register.
- Embedded effective-address generation: `MEM_RD`/`MEM_WR` carry a
  4-bit address mode in `opt[6:3]` and the base source in `b`.  A
  dedicated flagless 16-bit address adder combines the base pair from
  register-file read port B with an operand-bundle addend: base only,
  signed `d8`, full 16-bit `d16` (modulo 64K, used by `(SP+n)` and
  extended forms), absolute `nn`, prefix-conditional `(HL)/(IX/IY+d8)`,
  or the saved `ea_hold` value.  The active `SP` is selected through the
  same user/system alias as other register reads.  The memory word
  launches on the computed address and updates `MAR` (and `ea_hold`) at
  the same time; word accesses use the existing `MAR+1` auto-increment
  for the high byte and `ea_hold` to restore the base address for
  read-modify-write write-back.  Common byte and word `(SP+n)`,
  `(IX/IY+d8/d16)`, `(HL)` and absolute loads/stores need no setup
  micro-words and no extra register-file read port; rare base-plus-index
  pairs still use the main ALU plus the horizontal `MAR` bypass.
- Microcode subroutines use a 4-entry hardware return stack
  (`UCALL`/`URET`), keeping push/pop and multi-instruction memory
  helpers shared across instructions.
- External bus cycles are multi-cycle and stalled by `wait_n`.  The
  shared bus controller arbitrates execution data/I/O cycles over
  front-end fetch cycles, and DMA master cycles over both.

### On-chip cache (`z280_cache`)

The 256-byte on-chip memory is implemented as a Z280-compatible cache
and fixed-address memory.  Organization is 16 fully-associative lines of
16 bytes each, with 20-bit physical tags (address bits `A23:A4`).

- **Fast parallel lookup:** all 16 20-bit tags are held in flip-flops
  and compared in the lookup cycle, so a read hit completes in two core
  clocks (tag lookup plus data read) with no external bus cycle.  Moving
  the tags from ten M9K tag blocks to flip-flops costs about 320
  registers but removes ten tag M9Ks (adding one valid-mask M9K gives a
  net saving of nine), leaving the core at 28 of the device's 46 M9Ks.
- **Storage:** one 256 x 8 M9K holds data bytes and one 16 x 16 M9K holds
  the per-line byte-valid masks.  A 16-bit `line_en` register marks
  allocated tag lines; `PCACHE` and reset invalidate lines without
  clearing the RAMs.  Allocating a read miss writes a one-hot valid mask
  in one cycle (no 16-cycle line-clear loop), so misses are short too.
- **Replacement:** exact LRU order is kept in a 16-entry, 4-bit order
  array in flip-flops; the least-recently-used line is allocated on a
  cacheable read miss.  Reads update LRU when enabled; write hits update
  LRU only when the data cache is enabled.
- **Policy:** read hits return data without an external bus cycle.  Read
  misses fetch one byte from external memory; allocation obeys the
  cacheable/instruction/data controls.  Writes are write-through: every
  data write generates an external bus cycle, and a write hit updates the
  cached byte and marks it valid; a write miss does not allocate.  This
  keeps naturally hot stack/argument traffic cached: once a line is
  allocated, stores to argument slots update the line so subsequent reads
  hit in two clocks.
- **Nonblocking write-through:** cacheable data writes complete through a
  single-entry write buffer: the cache update and buffer enqueue happen in
  the lookup cycle, and the external write drains in the background while
  the CPU continues executing cache hits.  If another write arrives while
  that write is still in flight it blocks until the buffer drains; any
  external bus access (read/fetch miss or direct I/O) also waits for the
  in-flight write so bus ordering is preserved.  Fixed-mode write misses
  and writes to non-cacheable or cache-disabled targets remain blocking
  bus cycles.
- **Controls:** `CCR` bit 7 selects fixed-address mode, bit 6 disables the
  instruction cache, bit 5 disables data caching; bit 4 enables burst for
  the lower 8 MB (A23=0) and bit 3 for the upper 8 MB (A23=1).  Reset
  leaves `CCR=20h` (instruction cache enabled, data disabled, burst off).
  The MMU page-descriptor cacheable (`C`) bit prevents allocation on
  non-cacheable pages.
- **Fixed-address mode:** tag-hit reads/writes are served from on-chip
  memory without external bus cycles and ignore valid bits and cache
  controls; tag misses use the external bus.  As on the Z280, software
  must initialize the tags before entering this mode.
- **Nonblocking burst fill:** on a cacheable instruction-fetch miss, the
  requested byte is fetched and returned to the front end immediately.  If
  the CCR burst capability bit for that physical half is set (`LMB` for
  A23=0, `HMB` for A23=1), a background engine then prefetches the other
  seven bytes of the aligned 8-byte burst block into the same cache line.
  It fetches the following sequential bytes first and wraps to the start
  of the block, then resumes after the block fills, so instruction decode
  has the next bytes ready as soon as possible.  The engine yields the bus
  to CPU bus cycles and write-buffer drains, never overwrites bytes the CPU
  has already updated, and cancels if the victim line is evicted or
  `PCACHE` runs.  CPU cache hits continue executing while the burst fill
  drains.  The fill is issued as sequential byte reads; for local
  addresses those reads use the fast-local-memory port above (no S-100
  cycle), while S-100 fills still use the asynchronous bus bridge.
- **Exceptions/invalidations:** `PCACHE` clears all cache valid state;
  Test-and-Set memory reads always use the external bus; ED-prefixed
  opcode fetches bypass cache lookup so `RETI` always fetches externally.
  DMA coherence is software-managed by flush/invalidate brackets; the
  cache does not snoop DMA writes.

### Z280 state and MMU

Implemented control registers: MSR (user/system mode, interrupt-enable
bits, breakpoint/single-step fields), ITV, SLR, IOP, TCR, ISR, IM,
CCR, BTC, BTI, plus the 16 user and 16 system page-descriptor
registers.  Descriptor valid (V) and modified (M) bits live in compact
32-bit side masks so invalidation and dirty-marking are cheap.
`LDCTL` accesses the control file; `FFxxF0`-`FFxxF5` MMU ports
implement master control, PDR pointer, invalidation, block-move and
descriptor-select I/O.  `z280_mmu_xlate` supports both 4K flat and 8K
split program/data translation, valid/write-protect checks,
modified-bit setting and PFI capture.

Traps implemented in microcode: system call (`SC`), privileged
instruction, access violation (data and fetch), single-step (MSR
SS/SSP), breakpoint-on-HALT (vector `0x40`), divide-by-zero/overflow
(vector `0x44`), and maskable external interrupts in modes 0/1/2/3
(including mode 3's vectored line A ISR bit).  Trap entry saves
PC/MSR/reason on the system stack (except interrupt modes 0/1/2, which
save only PC and enter system mode with interrupts disabled), reads the
physical ITV table for mode 3, supports a separate PC vector offset for
vectored line A, and applies source-specific status rules such as
single-step SSP clearing.  Mode 0 decodes an RST/NOP-style INTA byte,
mode 1 uses `0x0038`, and mode 2 reads the vector from `(I<<8)|reason`.
`RETIL` restores MSR and PC and switches stacks.

The front end accepts interrupts/NMI and single-step traps only at
instruction boundaries or wakes from HALT, runs the INTA bus cycle with
`M1`/`IORQ`/`RD` asserted for the 8-bit vector byte, and uses the same
trap microcode as synchronous traps.  The core marks its INTA request as
a word request (matching the Z280's INTA word-request quirk); the cache
and bus bridge turn that into three byte-wide INTA cycles for an
8080-mode 8259 CALL vector on the 8-bit bus: discard the first `0xCD`,
return the second (the 4/8-byte-aligned low vector byte) to the CPU as
the Z280 mode-3 reason/vector, and discard the third high byte.  HALT traps to `TV_BREAK` when
MSR BH is set, traps to `TV_PRIV` in user mode, and otherwise halts
until an enabled interrupt or NMI wakes it, or an enabled on-chip DMA
interrupt wakes it.  Privileged checks cover HALT, RETN/RETI, IM,
LD I/R, DI/EI, LDCTL, LDUD/LDUP and (when TCR I is set in user mode)
all I/O instructions and block I/O.  On-chip UART and counter/timer
emulation remains future work.

### On-chip DMA (`z280_dma`)

The four DMA channels implement the Z280 DMA programming model in I/O
page `FFh` (word I/O, low port `00`..`1F`): each channel has 24-bit
destination and source addresses, a 16-bit count and a 16-bit
transaction descriptor, plus the shared 16-bit DMA Master Control
register at `FFxx1F`.  The register file sits in one true-dual-port
M9K block with a small active-channel working copy in flip-flops.
Address register words return the Z280 fixed-`1111` nibble format
(`{4'hF,A11-A0}`, `{A23-A12,4'hF}`).  Reset state matches the Z280:
DMA0 descriptor/count `0100h`, destination clear, master control clear
(the CPU reset is held for four core clocks after reset release while
the DMA0 reset values are installed).

Current features:

- Flowthrough byte transfers between memory and/or I/O for all four
  channels, including address auto-increment/decrement/fixed per SAD and
  DAD and the ST increment scaling.
- Flyby read (memory-to-peripheral, `TYPE=11`) and flyby write
  (peripheral-to-memory, `TYPE=10`) on DMA0/DMA1, with the on-chip
  automatic wait state, `DMASTB` asserted for the memory cycle and the
  data bus released during flyby writes so the peripheral can drive it.
- Single, burst and continuous bus-request modes; external active-low
  `rdy_n[3:0]` inputs sampled through synchronizers, plus software-ready
  bits SR0/SR1 for DMA0/DMA1.  Burst releases the bus when RDY drops;
  continuous retains it until terminal count/EOP.
- DMA0 > DMA1 > DMA2 > DMA3 priority, terminal-count/TC and EOP/EPS
  status, automatic EN clearing, and IE interrupt requests to the
  existing internal interrupt-mode-3 trap path using vector table
  offsets `24h`/`28h`/`2Ch`/`30h` (reason code = offset, no INTA cycle).
- DMA2->DMA0 and DMA3->DMA1 linking: the linked channel bursts twelve
  byte reads from memory into the master channel's six 16-bit
  registers, LSB first, and the master resumes when its new descriptor
  is loaded.
- Shared Interrupt A / EOP input (`int_n` when master EOP is enabled),
  with external interrupt-A recognition suppressed while the EOP input
  is claimed by an active DMA channel.

Not implemented: UART/timer peripheral emulation and UART-linked DMA
(`D0R`/`D1T` bits are stored but have no effect); external `BUSREQ`
arbitration remains separate.

## Implemented instructions (initial cut)

- `NOP`, `LD r,r'`, `LD r,n`, `LD (HL)/(IX+d),r` and reverse,
  `LD (IX+d),n`, `LD BC/DE/HL/IX/IY/SP,nn`, `LD (nn),A`, `LD A,(nn)`,
  `LD (nn),HL`, `LD HL,(nn)`, `LD (BC/DE),A`, `LD A,(BC/DE)`
- `INC`/`DEC` 8-bit registers and `(HL)/(IX+d)`, 16-bit pairs
- `ADD/ADC/SUB/SBC/AND/XOR/OR/CP A,r/(HL)/(IX+d)/n`
- `RLCA/RRCA/RLA/RRA`, `CPL`, `SCF`, `CCF`, `DAA`
- `JP nn`, `JP cc,nn`, `JP (HL/IX/IY)`, `JR e`, `JR cc,e`,
  `DJNZ`, `CALL nn`, `CALL cc,nn`, `RET`, `RET cc`, `RST`,
  `PUSH`/`POP` BC/DE/HL/IX/IY/AF, `EX AF,AF'`, `EXX`, `EX DE,HL`,
  `EX (SP),HL/IX/IY`, `LD SP,HL/IX/IY`, `DI`, `EI`, `HALT`
- CB prefix: rotations/shifts, `BIT`, `RES`, `SET`, Z280 `TSET`
- 16-bit arithmetic: `ADD HL/IX/IY,rr`, `ADC HL,rr`, `SBC HL,rr`,
  Z280 `NEG HL`, `EXTS A`, `EXTS HL`, `ADD HL,A`, `ADDW`, `SUBW`, `CPW`
- Z280 byte and word multiply/divide `MULT/MULTU/DIV/DIVU`,
  `MULTW/MULTUW/DIVW/DIVUW` with register, `(HL)` or pair sources and
  divide exception traps
- block memory `LDI/LDD/LDIR/LDDR/CPI/CPD/CPIR/CPDR`
- block I/O byte/word `INI/IND/INIR/INDR/OUTI/OUTD/OTIR/OTDR` and the
  Z280 `...W` word variants (including `OTIRW` for MMU descriptors).
  Repeating forms execute one iteration per instruction and leave PC
  pointing at the instruction while the repeat condition remains, matching
  Z80 behavior; interrupts are accepted at the instruction boundary
  between iterations
- `IN A,(n)`, `OUT (n),A`, `ED INW HL,(C)`/`OUTW (C),HL`,
  `ED LDCTL HL,(C)`/`(C),HL`, `LDCTL USP,HL`/HL,USP,
  `LDUD`/`LDUP`, `SC`/`RETIL`, `RETN`/`RETI` pop, `NEG A`, `IM 0-3`,
  `DI/EI` mask forms, mode-3 interrupts and single-step traps

Also implemented: `LDA` and ED extended addressing (memory/PC/SP/
index-relative source forms for `LDA`, `LD (src),A`, `LD (src),HL`,
`LD HL/IX/IY,(src)`), `LD rr,(HL)`/`LD (HL),rr`, `LD (nn),rr`/
`LD rr,(nn)`, `RLD/RRD`, `IN/OUT r,(C)`, `OUT (C),r`, `TSTI (C)`,
`PCACHE`, `LD I/R,A`, `LD A,I/R`, `EX H,L`, `EX A,r/(HL)`, interrupt
modes 0/1/2, HALT wake on interrupt/NMI, MSR BH HALT breakpoint trap,
and the privileged/I/O checks above.  Full Z280 DD/FD super-extended
SR/X/BX/RA/DA/SX/RX addressing and the prefixed-ED word, LDUD/LDUP,
IN/OUT and multiply/divide/ADDW/CPW forms are implemented in the
dedicated DD/FD and DD+ED/FD+ED decoder tables.

Not yet implemented: on-chip UART/timer emulation; the on-chip DMA
controller and 256-byte cache (including nonblocking burst fill) are
implemented in `z280_dma` and `z280_cache`.

## Measured area (initial fit)

Quartus Prime 22.1std.2 Lite, EP4CE10F17C8, no pin/time constraints
(fit probe only, 2026-12-30):

| resource | used |
|---|---:|
| logic elements | 8,844 / 10,320 (86%) |
| combinational functions | 8,106 / 10,320 (79%) |
| dedicated registers | 2,499 / 10,320 (24%) |
| M9K blocks | 30 / 46 (65%) |
| block memory bits | 221,952 / 423,936 (52%) |
| user I/O pins | 120 / 180 (67%, unconstrained) |

The unconstrained slow-corner `clk_core` Fmax estimate is 33.02 MHz at
85 C and 34.89 MHz at 0 C (the previous horizontal core was 35.05 /
37.45 MHz); the critical path is still control-store decode through the
cache/LRU logic, not the address adder or operand-readiness stalls, and
the intended 25 MHz board core clock remains closed with margin.
`clk_bus` is about 290 MHz internally.  The pin count includes the 44
fast-local-memory port pins exposed by the probe top; they are internal
board connections when the core is integrated with local SRAM/ROM.

For comparison, the current T80 + `mpz80_seq` pair in `v11_top` uses
6,150 LEs, 3,236 registers and no M9Ks; the brute-force rest of the
current board uses 2,907 LEs, 1,385 registers and 8 M9Ks.  That gives a
conservative full-board baseline of 7,413 LEs / 8,935 register slots / 38
M9Ks for a replacement CPU core.  The 7,413-LE figure is a conservative
starting point from unoptimized board logic, not an EP4CE10 hard limit;
the device hard limits are 10,320 LEs and 46 M9Ks.  The tiny core with
DMA, cache, write buffer, burst prefetch, horizontal microcode, the
embedded effective-address path, operand-read pipelining, split word
INTA and the fast local-memory path is 8,844 LEs, 2,499 registers and
30 M9Ks: it uses 737 fewer registers than the old pair, and leaves 8 of
the 38 practical core M9Ks unused, so the combined board plus core is
38/46 M9Ks (board ROM/RAM uses 8).  The parallel-lookup cache,
nonblocking write buffer, burst prefetch and horizontal microcode fields
add about 1,355 LEs and 440 registers over the earlier scan-based cache
while using two fewer M9Ks net; the embedded address adder, `ea_hold`
register, operand-readiness pipeline, split-INTA state, fast-local
arbiter and BTI/BTC wait-state control account for about 532 LEs and 33
registers of that increase, with no additional M9Ks.
The cache and DMA are the two largest additions over the initial core;
the 4096-word 48-bit control store, expanded decoder, DMA register file
and cache storage account for 30 of the 46 M9Ks (52% of block memory
bits).
A 100-iteration 16-bit arithmetic loop dropped from
18,405 to 14,599 core clocks under the byte-serialized front-end fetch
measured before the super-extended expansion.  In a cacheless mixed
memory/register loop the embedded address path plus limited
operand-read pipelining cut retire-to-retire cost from 296 to 242 core
clocks per iteration (-18.2%), with individual hot instructions dropping
from 20 to 14 cycles for `LD A,(HL)`/`LD (HL),A`, 27 to 21 for
`INC (HL)`, and 30 to 20 for `LD A,(IX+d)`/`LD (IX+d),A`; the
effective-address work removed 3-4 micro-words from each common
effective-address operation, and the operand pipeline also overlaps
operand fetch with `CALL` stack-address setup and `PUSH imm16` `SP-2`
setup.  Word `(SP+n)` and `(IX+d)` forms reuse the same embedded address
setup and `MAR+1` high-byte increment.  With the fast local-memory port
the 50 MHz-core/4 MHz-bus cache-hot benchmarks drop from 4,286/4,474/
6,599 to 3,027/3,304/4,726 core clocks (about 2.33-2.44 to 3.15-3.45
MIPS), and uncached local memory runs about 5.5-6.2x faster than the
S-100 path with zero external bus cycles.  The fit is purely a resource
probe; pin assignments and timing constraints belong to board
integration.

## Design notes for area

- The control store (two 24-bit halves) and decoder table live in M9K
  block memory.  The split halves let Quartus infer the 4096-word
  control store as block ROM instead of logic cells.
- Why microcode + a decoupled decoder: the Z280 has many irregular
  encodings and a large system/MMU state machine.  A microcoded engine
  shares one 16-bit ALU, one pair-read mux per operand path (with byte
  lane selects) and one pair-write port across all instructions, while
  the front end/decoder table absorbs prefix and operand-length
  irregularity.  Multi-cycle execution is intentional; the 16-bit
  datapath keeps 16-bit math and address updates compact.
- The pair register file is 16 x 16 flip-flops rather than an M9K RAM
  because it needs two combinational reads per cycle for pair operations
  and direct ALU operand access.  The `rf[0:31]` wire view is only a
  simulation/debug alias of the low/high lanes and F.  If more space is
  needed, descriptors or the register file can move to a small M9K or
  MLAB arrangement, at the cost of another microcycle for accesses.
  The same applies to the PDR array (512 flip-flops), currently kept
  combinational for the two MMU translators.
- Multi-write operations (internal word `INW`, ALU result+flags,
  `POP AF`) are handled either by the dedicated flags register or a
  one-cycle pending write, so the register file only needs one write
  port.
- The four-channel DMA register file is a true-dual-port M9K block RAM
  (port A for CPU word I/O and reset initialization, port B for the
  engine) plus a small active-channel working copy in flip-flops.  That
  keeps the DMA addition to about 710 LEs; a flop-based register file
  fit at about 1,550 LEs.
- The cache keeps all 16 tags in flip-flops so every tag compares in
  parallel, with data in one 256 x 8 M9K and per-line byte-valid masks in
  one 16 x 16 M9K.  This gives two-clock read hits and single-cycle
  allocation invalidation using two cache M9Ks; the tag flip-flops add
  about 320 registers but remove ten tag M9Ks (net nine fewer cache
  M9Ks after adding the valid-mask RAM).
- The single-entry write buffer and its drain FSM add about 37 registers
  and 64 LEs; it allows cacheable writes to retire before the external
  write-through cycle completes while still blocking a second write or
  any external bus access until the in-flight write drains.
- Microcode uses horizontal fields aggressively: conditions/branches ride
  on the operation word, ALU/CB flag results and `EVAL_CC` results forward
  into the same-word branch condition, the main result can load `MAR` or
  `PC` in the same cycle (`hctl`), and `useq` folds call/return/retire
  sequencing onto an operation word.  Memory words also carry their fault
  branch, embedded effective-address calculation, `MAR`/`ea_hold` update
  and `MAR+1` auto-increment at bus launch.  Horizontal folding cut the
  control store from 2,790 to 1,872 words at the cost of 216 LEs and two
  M9Ks for the wider control word; embedded addressing removed the
  separate EA setup/helper words for common memory operations and brought
  the image down to 1,766 words.
- Burst fill uses a small background state machine (`P_IDLE`/`P_REQ`/
  `P_GAP`/`P_WR`), an 8-bit remaining-offset mask, and a shadow valid mask
  for the prefetch line.  The shadow mask prevents a late prefetch byte
  from overwriting a CPU store or fill; the engine commits only in cache
  RAM slots that do not disturb the CPU lookup/fill pipeline.  It adds
  about 208 LEs and 69 registers over the non-burst cache.
