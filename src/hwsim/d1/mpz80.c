/* Morrow decision 1
 * this emulates the MPZ80
 *
 * Copyright (c) 2019, Curt Mayer
 * do whatever you want, just don't claim you wrote it.
 * warrantee:  madness!  nope.
 *
 * This code is free, do whatever you want with it.
 */

#define	_GNU_SOURCE

#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <dirent.h>
#include <time.h>
#include <errno.h>
#include <termios.h>
#include <unistd.h>
#include <fcntl.h>
#include <limits.h>
#include <string.h>
#include <ctype.h>
#include <sys/time.h>
#include <signal.h>
#include <unistd.h>

#include <setjmp.h>

#include "sim.h"
#include "hwsim.h"

/*
 * the chips Z80 instance and its pin-level tick callback, owned by this
 * machine: mpz80 is hwsim's memory accessor, so the tick lives beside
 * get_byte/put_byte here rather than in a shared library.
 */
#define CHIPS_IMPL
#include "z80glue.h"

z80_t z80;
z80_desc_t context;
unsigned long long sim_cycles;
byte status;
int int_pin;
int nmi_pin;
byte control;
byte unhalt;

uint64_t
z80_tick(int num_ticks, uint64_t pins, void *user_data)
{
	/*
	 * Simulated time is the processor's time, not a count of
	 * instructions: every bus cycle says how many T-states it took,
	 * and the timers (the uPD1990 and the SS1's 8253) are programmed
	 * in hardware time.  A 32 Hz heartbeat is 32 per 4 MHz second,
	 * which is what a device asks recurring_time_out() for.
	 */
	sim_cycles += num_ticks;
	if (int_pin) {
		pins |= Z80_INT;
	}
	if (nmi_pin) {
		pins |= Z80_NMI;
	}
	if (unhalt) {
		status &= ~S_HLTA;
		pins &= ~Z80_HALT;
		z80_set_pc(&z80, z80_pc(&z80) + 1);
		unhalt = 0;
	}
	if (pins & Z80_HALT) {
		status |= S_HLTA;
	}
	if (pins & Z80_MREQ) {
		if (pins & Z80_RD) {
			if (pins & Z80_M1) {
				status |= S_M1;
			}
			Z80_SET_DATA(pins, get_byte(Z80_GET_ADDR(pins)));
			status &= ~S_M1;
		} else if (pins & Z80_WR) {
			put_byte(Z80_GET_ADDR(pins), Z80_GET_DATA(pins));
		}
	} else if (pins & Z80_IORQ) {
		if (pins & Z80_M1) {
			Z80_SET_DATA(pins, int_ack() & 0xff);
		} else if (pins & Z80_RD) {
			Z80_SET_DATA(pins, input(Z80_GET_ADDR(pins)));
		} else if (pins & Z80_WR) {
			output(Z80_GET_ADDR(pins), Z80_GET_DATA(pins));
		}
	}
	return pins;
}

void
z80_init()
{
	context.tick_cb = z80_tick;
	z80init(&z80, &context);
}

#ifndef NODEBUG
static int nfloor;
static void sp_check(vaddr sp);
#endif

static void step_check(word pc);

void
z80_run()
{
	do {
		z80_exec(&z80, 1);
	} while (!z80_opdone(&z80));
	step_check(z80_get_reg16(pc_reg));
#ifndef NODEBUG
	if (nfloor)
		sp_check(z80_get_reg16(sp_reg));
#endif
}
#include "util.h"

extern int listing;

/*
 * memory map of the 0 page
 */
#define RAM         0x000       // 1k of ram
#define REGS        0x400       // registers
#define MAP         0x600       // map ram
#define EPROM       0x800       // half of the eprom
#define FPU         0xc00       // 9511/9512
#define LOCAL       0x1000      // everything below here is on board

/*
 * mpz80 cpu registers and local ram
 */
byte local_ram[0x400];      // used for register save areas and map shadow  - 0x000 - 0x3ff
byte maps[0x200];           // map registers write only                     - 0x600 - 0x7ff
byte eprom[0x400];          // half at a time                               - 0x800 - 0xbff
byte fpu_data;              //                                              - c08
byte fpu_cmd;               //                                              - c00
byte fpu_status;            //                                              - c00

/*
 * mon4.47 and mon 3.75 both were distributed on 2732A's, which are 4kb
 * devices. the rom image file contains 2 copies, org'd at 0x800.
 * the monitor has 2 1k sections, both of which are assembled for 0x800-0xbff
 * the lowest is only enabled after a reset until the trap register is written
 * which then enables the high half.  kind of a waste of half the chip, but
 * I think the 2732A's were faster than the 2716's the board originally was
 * designed for, which is why they did the upgrade.  it may be better to
 * go back to the 2kb part, since AT28C16's are gettable in 120ns.
 */

/*
 * board registers
 */
static char *nullbits[] = { 0, 0, 0, 0, 0, 0, 0, 0 };

/* write */
byte fpseg;
#define FPSEG   0x400       // front panel segment

byte fpcol;
#define FPCOL   0x401       // front panel column

byte next_taskreg;          // taskreg after countdown
byte taskreg;
#define TASK    0x402       // task register

/*
 * Cached from taskreg so the memory accessor does not recompute them on
 * every cycle.  super_flag and segbase are the supervisor bit and the
 * segment selector; maptab points at this task's page table in maps[].
 * taskreg is only ever written through set_taskreg() (dis_byte's
 * temporary look-ahead is the exception, and it uses getpte, not these),
 * so the cache is always in step with it.
 */
static byte super_flag;
static paddr segbase;
static byte *maptab;

byte maskreg;
#define MASK    0x403       // mask register
#define     MASK_STOP   0x01
#define     MASK_AUX    0x02        
#define     MASK_TINT   0x04
#define     MASK_STEP   0x08

/*
 * The mask register's RUN bit is the hardware single-step control:
 * high lets the task run, low lets it execute one instruction and then
 * traps back to task 0 with a STOP trap.  The monitor's 'u' command
 * does exactly this (and 0f6h, clearing STOP ENBL and RUN ENBL).
 *
 * A switch into a stepped task arms one step.  The first user-mode
 * instruction boundary after the switch is the start of the instruction
 * to step; the next one is where the STOP trap is taken.
 */
static byte step_arm;               /* a stepped task has just been entered */
static byte step_seen;              /* the instruction to step has begun */

static void
set_taskreg(byte t)
{
    taskreg = t;
    super_flag = (t & 0xf) == 0;
    segbase = (paddr)(t & 0xf0) << 16;
    maptab = &maps[(t & 0xf) << 5];
    step_arm = 0;
    step_seen = 0;
}

/*
 * The final M1 of the task-switch countdown decides where the switch
 * happened.  If it fetched the monitor's low-memory trampoline, the
 * user instruction to step has not begun yet; if it fetched a user
 * page, that instruction is the one being stepped.
 */
static void
step_enter(byte t, word fetchaddr)
{
    step_arm = 0;
    step_seen = 0;
    if ((t & 0xf) != 0 && !(maskreg & MASK_STEP)) {
        step_arm = 1;
        /*
         * Low memory is the monitor's return trampoline (the jp at
         * 'user'); a final M1 there is not the instruction to step.
         * A final M1 in the user's own pages is.
         */
        step_seen = (fetchaddr >= 0x1000);
    }
}

#define     MASK_HALT   0x10
#define     MASK_SINT   0x20
#define     MASK_IO     0x40
#define     MASK_ZIO    0x80
static char *mask_bits[] = { "nostop", "aux", "notint", "run", "nohalt", "sint", "noio", "zio" };
static byte *wregp[] = { &fpseg, &fpcol, &next_taskreg, &maskreg };
static char **wregbits[] = { 0, 0, 0, mask_bits };

/* read */
byte trapreg;
#define TRAP    0x400       // trap address register

byte keybreg;
#define KEYB    0x401       // front panel keyboard connector 12C
#define     KB_UNUSED   0x01        // P1 - 12
#define     KB_DIAG     0x02        // P1 - 13 if high, run diagnostics
static char *keyb_bits[] = { 0, "diag", 0, 0, 0, 0, 0, 0 };

extern void syscall_at(word pc);
extern void syscall_return(word pc);
char *dis_space(word addr, char *buf, int len);
char *get_symname(word addr);
char *nearest_sym(word addr, unsigned short *offp);

// this register is negated:  if the switch is on, the value reads low
byte switchreg;
#define SWT     0x402       // switch register board location 16D
/* the software-defined bits mon500 and init read */
#define     SW_MULTI    0x04        // multiuser after the single-user timeout
#define     SW_FLOPPY   0x08        // enable boot from the floppy
#define     SW_HDC      0x10        // enable boot from hdcdma/disk3
#define     SW_IDE      0x20        // enable boot from ide
#define     SW_SCSI     0x40        // enable boot from scsi
#define     SW_HDCA     0x80        // enable boot from hdca/disk2
#define     SW_RESET    0x01
#define     SW_IPEND    0x02
static char *swt_bits[] = { "reset", "ipend", "multi", "floppy",
                            "hdc", "ide", "scsi", "hdca" };

#ifndef NODEBUG
int trace_mpz80;
int trace_map;
int trace_mem;
int trace_syscall;
#endif

byte trapstat;
#define STAT    0x403       // trap status register
#define     ST_VOID     0x01
#define     ST_IORQ     0x02
#define     ST_HALT     0x04
#define     ST_INT      0x08
#define     ST_STOP     0x10
#define     ST_AUX      0x20
#define     ST_R10      0x40
#define     ST_READ     0x80
#define ST_RESET    (ST_VOID | ST_IORQ | ST_HALT | ST_INT | ST_STOP | ST_AUX | ST_READ)

static char *stat_bits[] = { "void", "iorq", "halt", "int", "stop", "aux", "r10", "read" };

static char **rregbits[] = { 0, keyb_bits, swt_bits, stat_bits };
static char *rregname[] = { "trap", "keyb", "switch", "trapstat" };
static byte *rregp[] = { &trapreg, &keybreg, &switchreg, &trapstat };

/*
 * fpu is given little more than a tickle here
 */
static char *fpustatb[] = { 0, "expover", "expunder", "diveerr", 0, "zero", "sign", "busy" };
static char *fpucmd[] = { 
    "CLR", "SADD", "SSUB", "SMUL", "SDIV", "CHSS", "PTOS", "POPS",  // 00 - 07
    "XCHS", 0, 0, 0, 0, 0, 0, 0,                                    // 08 - 0F
    0, 0, 0, 0, 0, 0, 0, 0,                                         // 10 - 17
    0, 0, 0, 0, 0, 0, 0, 0,                                         // 18 - 1F
    0, 0, 0, 0, 0, 0, 0, 0,                                         // 20 - 27
    0, "DAD", "DSUB", "DMUL", "DDIV", "CHSD", "PTOD", "POPD",       // 28 - 2F
    0, 0, 0, 0, 0, 0, 0, 0,                                         // 30 - 37
    0, 0, 0, 0, 0, 0, 0, 0                                          // 38 - 3F
};

/*
 * copy the appropriate half of the rom into the executable address space
 * this is rare, so it's ok to make slow.
 */
void
setrom(int page)
{
    static int last = 0xff;
    if (last != page) {
        trace(trace_map, "enable page %d of eprom\n", page);
        memcpy(eprom, rom_image + (page * 0x400), 0x400);
        last = page;
    }
}

char *wregname[] = { "fpseg", "fpcol", "trap", "mask" };
char *pattr[] = { "no access", "r/o", "execute", "full" };

/*
 * The SIGUSR2 map dump.  Prints the task register and the full 16-task x
 * 16-page mapping ram, so a boot that went wrong can be read after the
 * fact: which physical segment each page of each task maps to.  This is
 * the same data the monitor's 'm' command prints for one task, but every
 * task at once and safe to call from the SIGUSR2 latch in kdump.c.
 */
void
mpz80_map_dump(void)
{
    int t, p;
    byte seg, attr;

    printf("\n== mapping registers (taskreg=0x%02x %s maskreg=0x%02x switchreg=0x%02x) ==\n",
        taskreg, super() ? "super" : "user", maskreg, switchreg);
    printf("    page 0..f:  0   1   2   3   4   5   6   7   8   9   a   b   c   d   e   f\n");
    for (t = 0; t < 16; t++) {
        printf("    task %02x:   ", t);
        for (p = 0; p < 16; p++) {
            seg = maps[(t << 5) + (p << 1)];
            attr = maps[(t << 5) + (p << 1) + 1];
            if ((attr & 0x3) == 0)
                printf("  -- ");
            else
                printf("  %02x%c", seg, (attr & 0x4) ? '*' : ' ');
        }
        printf("\n");
    }
    printf("    (-- = no access; * = r10; page 9 = 0x9000 overlay, d = 0xd000, e = 0xe000)\n");
}

#ifndef NODEBUG
// dump out memory map
int
map_cmd(char **sp)
{
    int i;
    byte task;
    byte attr;
    int page;

    skipwhite(sp);
    if (**sp) {
        i = strtol(*sp, sp, 16);
    } else {
        i = taskreg & 0xf;
    }

    task = i & 0xf;

    printf("task %d map\n", task);
    for (i = 0; i < 16; i++) {
        page = task * 32 + (i << 1);
        attr = maps[page + 1];
        printf("0x%04x 0x%06x %s%s\n",
            i << 12,
            maps[page] << 12,
            pattr[attr & 0x3], (attr & 0x4) ? " r10" : "");
    }
    return 0;
}
#endif

int 
super()
{
    return (taskreg & 0xf) == 0;
}

/*
 * the MPZ80 actually does something tricky:  the first 15 M1 reads are
 * satisfied from 0xbf0 - 0xbff.  we don't actually modify the PC at all, 
 * it just merrily counts as usual, and we feed it opcodes from bf0-bff in rom.
 * the Z80 still thinks it is executing at it's normal PC.
 * but since the task register also got reset, all the memory writes go to
 * to supervisor space
 *
 * to makes things even clearer, I'm going to call various state flags by the
 * name used in the mpz80 manual.
 *
 */

/*
 * these count down bus cycles of a certain kind to facilitate task switches
 * and implement the trap function
 */
int trapcount;
#ifndef NODEBUG
int trace_trap;
#endif

/*
 * Addresses to report writes to, from -W.  A watchpoint in the monitor
 * stops the machine, which is the right thing when you are driving it by
 * hand and the wrong thing when the question is who writes to a byte
 * during a boot - the answer to that is a list, and stopping at the
 * first entry hides the rest.
 *
 * The virtual address is what you give it and the physical is what gets
 * printed beside it, because the same virtual address is a different
 * byte in every task, and knowing which physical byte was hit is how you
 * tell a process writing its own memory from something writing through
 * it.
 */
#ifndef NODEBUG
int lowmem_reported;    /* the rst 38 report below has been made */
#endif

#ifndef NODEBUG
#define NWATCH 8
static vaddr watchlo[NWATCH];
static vaddr watchhi[NWATCH];
static int nwatch;
static paddr pwatchlo[NWATCH];
static paddr pwatchhi[NWATCH];
static int npwatch;

/*
 * A range rather than an address, because the thing worth watching is
 * usually a buffer and the byte that matters moves about inside it.
 */
void
add_write_watch(vaddr lo, vaddr hi)
{
    if (nwatch < NWATCH) {
        watchlo[nwatch] = lo;
        watchhi[nwatch] = hi;
        nwatch++;
    }
}

/*
 * The same, keyed on the 24 bit physical address the MMU resolves rather
 * than the virtual address the cpu drove.  The buffer cache moves through
 * the 0xe000/0xd000 windows, so a physical range is the way to pin a
 * specific buffer or segment without guessing which virtual offset it is
 * mapped at this instruction.
 */
void
add_phys_watch(paddr lo, paddr hi)
{
    if (npwatch < NWATCH) {
        pwatchlo[npwatch] = lo;
        pwatchhi[npwatch] = hi;
        npwatch++;
    }
}

/*
 * A watchpoint answers "did anything write this byte"; a floor answers
 * "how far down did this range get used".  That is a measurement and not
 * an event, and it exists for the stacks: a watchpoint on a stack prints
 * a line per push and still leaves the deepest one to be found by reading
 * a screenful of addresses.
 *
 * The stack pointer is read at the end of every instruction, in the
 * debug build's one-instruction-at-a-time path.  That is the measurement
 * itself rather than an address that has to be interpreted: no pushes to
 * count, no DD/FD prefix subtleties, and no confusion between a stack and
 * the same addresses used as anything else.  An earlier version watched
 * memory writes in a range instead, and the u page range drew 39M of them
 * from a user task's own segment 14 - which is a different address space
 * that happens to use the same numbers.  Sampling SP and asking which
 * mode the cpu is in separates the two.
 *
 * No instruction leaves SP lower in the middle than it does at the end
 * (push is the only thing that lowers it, and nothing pops what it just
 * pushed), so the sample at an instruction boundary sees the deepest the
 * stack ever was.  Supervisor and user are tracked apart, and -K/-G add
 * named ranges (-K supervisor only, -G any mode) reported once, at exit,
 * beside the run speed.  The cycle count of the deepest hit is kept so a
 * floor left by the loader can be told from one left by the kernel.
 */
#ifndef NODEBUG
#define NFLOOR 4
struct floor {
    char *name;
    vaddr lo, hi;
    int superonly;              /* ignore user-mode samples */
    int notrap;                 /* the boot floor: no trap window, no kernel */
    vaddr pclo, pchi;           /* and samples outside this pc range */
    int set;
    vaddr min;                  /* the lowest sp seen in the range */
    unsigned long n;            /* samples in the range */
    vaddr minpc;                /* the pc that got there */
    int minmode;                /* was it supervisor mode there */
    int mintask;
    unsigned long long mincycles;
    unsigned long long lastcycles;  /* the last sample taken, to show the span */
};
struct spill {
    int set;
    vaddr min;
    unsigned long n;
    vaddr minpc;
    int mintask;
    unsigned long long mincycles;
};
static struct floor floors[NFLOOR];
static int nfloor;
static struct spill supspill;   /* every supervisor-mode sample */
static struct spill userspill;  /* every user-mode sample */

/*
 * "symbol+offset" for a report line.  The address is inside a function,
 * so the exact-match lookup answers nothing; one static buffer is enough
 * because each line asks once.
 */
static char *
pcsym(vaddr pc)
{
    static char buf[40];
    unsigned short off = 0;
    char *s = nearest_sym(pc, &off);

    if (s)
        snprintf(buf, sizeof(buf), "%s+%u", s, off);
    else
        snprintf(buf, sizeof(buf), "no symbol");
    return buf;
}

void
add_floor(char *name, vaddr lo, vaddr hi, int superonly, vaddr pclo, vaddr pchi)
{
    struct floor *f;

    if (nfloor >= NFLOOR) {
        fprintf(stderr, "floor: %s not watched, %d ranges is the limit\n",
            name, NFLOOR);
        return;
    }
    f = &floors[nfloor++];
    f->name = name;
    f->lo = lo;
    f->hi = hi;
    f->superonly = superonly;
    f->pclo = pclo;
    f->pchi = pchi;
}

/*
 * The boot floor.  Every trap entry runs the firmware's fifteen byte
 * sequence on the *trapping* stack pointer before it loads the kernel's,
 * and that sequence runs at the trapping program's pc, so neither the pc
 * nor the task register separates it from the loader - trap() zeroes the
 * task register on the way in, and a user process traps from whatever
 * address it likes.  trapcount is the one signal that does: it is nonzero
 * exactly across those fifteen fetches and zero everywhere else.  The task
 * switch is the other such path (it loads the outgoing task's sp while the
 * task register is already clear), and both are post-kernel, so the floor
 * stops at the kernel's entry as well.
 *
 * Note the mode: the loader runs with a nonzero task register, so it is a
 * *user* sample by the simulator's reckoning and a supervisor-only filter
 * sees none of it.
 */
void
add_boot_floor(char *name, vaddr lo, vaddr hi)
{
    add_floor(name, lo, hi, 0, 0, 0xffff);
    floors[nfloor - 1].notrap = 1;
}

/*
 * "boot" is the loader's stack, and only the loader's.  Two firmware paths
 * run a *user's* stack pointer in supervisor mode: the fifteen byte trap
 * entry, caught by trapcount, and the task switch, which loads the outgoing
 * task's sp into the register while the task register has already been
 * cleared.  Both are after the kernel has started, so the floor stops at
 * the kernel's entry - the jump to textoff, which is the first fetch of
 * 0x1000 and happens before any kernel code can run.
 */
static int kernel_in;

static void
sp_keep(struct spill *s, vaddr sp)
{
    s->n++;
    if (!s->set || sp < s->min) {
        s->set = 1;
        s->min = sp;
        s->minpc = z80_get_reg16(pc_reg);
        s->mintask = taskreg & 0xf;
        s->mincycles = sim_cycles;
    }
}

static void
sp_check(vaddr sp)
{
    struct floor *f;
    vaddr pc = z80_get_reg16(pc_reg);
    int i;

    if (super_flag)
        sp_keep(&supspill, sp);
    else
        sp_keep(&userspill, sp);

    for (i = 0; i < nfloor; i++) {
        f = &floors[i];
        if (f->superonly && !super_flag)
            continue;
        if (f->notrap && (trapcount || kernel_in))
            continue;
        if (sp < f->lo || sp > f->hi)
            continue;
        if (pc < f->pclo || pc > f->pchi)
            continue;
        f->n++;
        f->lastcycles = sim_cycles;
        if (!f->set || sp < f->min) {
            f->set = 1;
            f->min = sp;
            f->minpc = pc;
            f->minmode = super_flag != 0;
            f->mintask = taskreg & 0xf;
            f->mincycles = sim_cycles;
        }
    }

    if (super_flag && pc == 0x1000)
        kernel_in = 1;
}

static void
spill_report(char *who, struct spill *s)
{
    if (!s->set) {
        printf("floor: %s sp never sampled\n", who);
        return;
    }
    printf("floor: %s deepest sp %04x (%lu samples; lowest at %04x %s, "
        "task %d, cycle %llu)\n", who, s->min, s->n, s->minpc,
        pcsym(s->minpc), s->mintask, s->mincycles);
}

void
floor_report(void)
{
    struct floor *f;
    int i;

    spill_report("supervisor", &supspill);
    spill_report("user", &userspill);
    for (i = 0; i < nfloor; i++) {
        f = &floors[i];
        if (!f->set) {
            printf("floor: %s %04x-%04x never used\n",
                f->name, f->lo, f->hi);
            continue;
        }
        printf("floor: %s %04x-%04x deepest sp %04x, %u bytes below %04x "
            "(%lu samples; lowest at %04x %s in %s mode, task %d, "
            "cycle %llu%s)\n",
            f->name, f->lo, f->hi, f->min, f->hi - f->min, f->hi,
            f->n, f->minpc, pcsym(f->minpc),
            f->minmode ? "supervisor" : "user", f->mintask,
            f->mincycles, f->notrap ? ", trap-free" : "");
        if (f->notrap)
            printf("floor:   %s samples span cycle %llu to %llu\n",
                f->name, f->mincycles, f->lastcycles);
    }
    fflush(stdout);
}
#endif /* NODEBUG */

/*
 * Called from physwrite() on every byte that reaches physical memory, so
 * the physical watch covers the DMA's copyin/copyout as well as the cpu's
 * own stores - the virtual -W cannot see a controller moving a disk block
 * into the buffer cache.
 */
void
phys_watch_check(paddr p, unsigned char v)
{
    int w;

    if (npwatch == 0)
        return;
    for (w = 0; w < npwatch; w++) {
        if (p < pwatchlo[w] || p > pwatchhi[w])
            continue;
        {
            char sbuf[16];

            printf("pwatch: physical %06x <- %02x %s from %s\n",
                p, v,
                (v >= 0x20 && v < 0x7f) ? (char[]){'\'', v, '\'', 0} : "   ",
                dis_space(z80_get_reg16(pc_reg), sbuf, sizeof(sbuf)));
        }
    }
}
#endif /* NODEBUG */

/*
 * the program counter when the trap hit
 */
int trapaddr;

/*
 * a counter set by writing the task register and decremented by M1
 * if nonzero, also inhibits interrupt detection and traps
 */
static byte delay;

/*
 * task 0 is accessing less than 0x1000.  null bus cycles go out to the bus.
 */
static byte local;

static void
trap_at(byte trapbits, word from, int advance)
{
    /*
     * `from` is the address of the trapping instruction, passed by the
     * caller.  It cannot be read back from pc_reg here: in a batch the
     * cpu's stored pc is only written at the end of z80_exec(), so by the
     * time a trap is taken mid-batch pc_reg still holds the address the
     * batch started at, and the trap window would be built in the wrong
     * place.  get_byte knows the real address it is fetching.
     */

    /*
     * Everything that enters the kernel comes through here, and the same
     * mechanism carries all of it: a halt out of user mode is a system
     * call, an interrupt is the same trap with a different bit cleared.
     * The cause is which bit is missing, not which is set, so say it in
     * words - and say where it came from before taskreg is zeroed and
     * there is no longer any way to know.
     *
     * The place it prints is the place -T takes, so a trap worth looking
     * at can be handed straight back as a trace trigger.
     */
#ifndef NODEBUG
    if (traceflags & trace_trap) {
        char sbuf[16];
        char *why;

        if (!(trapbits & ST_INT)) {
            why = "interrupt";
        } else if (!(trapbits & ST_HALT)) {
            why = "halt";
        } else if (!(trapbits & ST_STOP)) {
            why = "stop";
        } else {
            why = "reset";
        }
        trace(trace_trap, "trap: %-9s from %s\n", why,
            dis_space(z80_get_reg16(pc_reg), sbuf, sizeof(sbuf)));
    }
#endif
    trace(trace_mpz80, "trap 0x%x %s\n", trapbits, bitdef(trapbits, stat_bits));
    set_taskreg(0);
    trapcount = 15;
    /*
     * The window starts at the instruction AFTER the trapping one, not at
     * it.  The halt's own M1 does not read the window at all - the board
     * turns the data driver off and forces a nop in, which is why the
     * manual says 0bf0 has to contain one.  The fifteen byte sequence is
     * fetched from the M1 cycles that follow, so the call at the end of
     * it pushes trapaddr+16 counting from the halt, and trappd's
     *
     *     ld de,-15 / pop hl / add hl,de / ld (u.pc),hl
     *
     * recovers the instruction after the halt.  That is what the manual
     * means by "the program counter ... contains the location of the
     * next instruction which would have been executed had the trap not
     * occurred", and what the kernel relies on: task0() never touches
     * u.pc, it just returns through the firmware, and start() expects to
     * come back to the ret behind its hlt().
     *
     * Starting the window one too low gave the kernel back the address
     * of the halt itself, so resuming re-executed it forever.
     *
     * That plus one belongs to the halt and to nothing else.  An
     * interrupt is taken between instructions, where the pc is already
     * the next instruction to execute - the window starts there, and
     * adding one puts it a byte into the middle of it.
     *
     * The damage is not the resume address, which is what you would
     * expect.  It is that trapaddr is also where the window is: get_byte
     * only substitutes the rom for addresses from trapaddr up, so a
     * trapaddr one too high leaves the first fetch after the trap
     * reading ordinary memory at the pc instead of the first byte of the
     * sequence.  The trap does not run at all.  The machine had taskreg
     * zeroed and a trap pending, and executed whatever the supervisor
     * happened to have at the user's pc - here d2, a jp into unmapped
     * space, and from there a nop slide, a wrecked stack and a reboot.
     */
    trapaddr = from + advance;
    trapstat = trapbits;
}

void
trap(byte trapbits, word from)
{
    /*
     * The plus one belongs to the halt and to the reset, not to anything
     * taken between instructions (an interrupt, a single step, a memory
     * fault).  The caller's trap bits say which this is.
     */
    trap_at(trapbits, from, (trapbits & ST_INT) ? 1 : 0);
}

/*
 * register state changes could cause delayed interrupts to become deliverable
 * check if we can assert the int pin - the s100 interrupt line is controlled by
 * the pic, and the z80 interrupt line is controlled by us.
 */
/*
 * An interrupt is recognised between instructions, never inside one.
 *
 * This is called from the middle of bus cycles - a register write, the
 * countdown of the trap window - and it used to trap from there.  The
 * program counter at that moment is not an instruction address: the
 * emulator is part way through fetching or executing, and what comes out
 * of pc_reg is whatever it happens to be holding.  trap() takes that as
 * the address to resume from, the rom window's call pushes trapaddr+16,
 * and trappd subtracts fifteen and stores the result in u.pc.
 *
 * So a stale pc becomes the address the kernel will resume the process
 * at, and it does not look wrong - it looks like an address.  Once it
 * came out as 0092, which is not code the program has and never was: the
 * djdma's bootstrap sector sat there, left over from a boot the card no
 * longer runs, and the byte it landed on is d7, rst 10.  Init was
 * blamed for jumping into nothing for most of a day.
 *
 * So set a flag and let the main loop take it, which is the same
 * correction the djdma interrupt needed: deliver the event after the
 * instruction that caused it, not inside it.
 *
 * This is right for interrupts and would be wrong for faults, and the
 * difference matters as soon as anything models memory management.  An
 * interrupt is asked for and answered when the processor is between
 * instructions, so deferring it loses nothing.  A page fault is not: the
 * instruction cannot finish, the trap has to happen where it happened,
 * and what the kernel needs is the address of the faulting instruction
 * rather than of the next one - possibly part way through a parcel, with
 * the instruction to be restarted afterwards.  A fault must therefore
 * trap from inside the cycle and carry its own address, and cannot use
 * this path or trapaddr's "pc plus one" without being wrong in the same
 * way this was.
 */
static int int_pending_trap;
static int mem_pending_fault;
static byte fault_trapreg;      /* trap-address latched at the faulting reference */

/*
 * The RUN bit (mask bit 3) is the MPZ80's single-step control.  When it
 * is low the task executes one instruction and traps back to task 0 with
 * a STOP trap (status 2Fh; the monitor's 'u' command tests bit 4).  It is
 * a trap between instructions, so trapaddr is the next pc with no +1.
 */
#define STEPTRAP (ST_RESET & ~ST_STOP & ~ST_READ)

static int step_pending_trap;
static word step_trap_pc;

/*
 * Called at every instruction boundary.  step_enter() has already
 * noticed the RUN bit on entry to a task.  The first user-mode boundary
 * is the start of the instruction to step; the next one is where the
 * STOP trap is taken.  Supervisor boundaries in between are ignored.
 */
static void
step_check(word pc)
{
    if (!step_arm)
        return;
    if (super_flag || (maskreg & MASK_STEP)) {
        step_arm = step_seen = 0;
        return;
    }
    if (step_seen) {
        step_arm = step_seen = 0;
        step_trap_pc = pc;
        step_pending_trap = 1;
    } else {
        step_seen = 1;
    }
}

void
take_pending_trap()
{
    if (mem_pending_fault) {
        mem_pending_fault = 0;
        step_pending_trap = 0;          /* the fault happened first */
        trapreg = fault_trapreg;        /* the shift register kept shifting since the fault */
        trap((ST_RESET & ~ST_INT) | ST_R10, z80_get_reg16(pc_reg));
    } else if (int_pending_trap) {
        int_pending_trap = 0;
        step_pending_trap = 0;          /* the interrupt is taken first */
        trap(ST_RESET & ~ST_INT, z80_get_reg16(pc_reg));
    } else if (step_pending_trap) {
        step_pending_trap = 0;
        trap_at(STEPTRAP, step_trap_pc, 0);
    }
}

#ifdef NODEBUG
/*
 * The fast build runs many instructions per host-loop pass, so the
 * per-instruction overhead - the signal mask, the timeout scan, the
 * device polls - is paid once a batch instead of once an instruction.
 * The trap callback fires at the end of every instruction and is where
 * the batch decides to stop.  Two things force it:
 *
 *   - a trap is pending.  mem_pending_fault and int_pending_trap are
 *     latched inside get_byte/put_byte during the instruction, and
 *     take_pending_trap() in the main loop must see them before the
 *     NEXT instruction runs, or the fault/interrupt is taken one
 *     instruction late.
 *
 *   - sim_cycles has reached batch_stop.  The main loop sets that to
 *     the next device timeout, so a timeout fires on its exact cycle
 *     rather than at the end of a longer batch, or to a short
 *     input-service bound, so the console is polled often enough -
 *     whichever comes first.
 *
 * sim_cycles is counted in z80_tick(), from the T-states the core
 * reports for each bus cycle, and not once per instruction: the timers
 * are in hardware time and need the processor's time, not instruction
 * count.  Both builds count it there.
 */
unsigned long long batch_stop;

static int
batch_trap(uint16_t pc, int ticks, uint64_t pins, void *user_data)
{
    (void)ticks; (void)pins; (void)user_data;
    step_check((word)pc);
    if (mem_pending_fault || int_pending_trap || step_pending_trap)
        return 1;                       /* a trap must be taken before the next instruction */
    return sim_cycles >= batch_stop;
}

void
z80_run_batch()
{
    z80_trap_cb(&z80, batch_trap, 0);
    z80_exec(&z80, 0xffffffffu);
}
#endif

void
interrupt_check()
{
    if (!int_line) {
        trace(trace_mpz80, "clear int_pin\n");
        int_pin = 0;
        return;
    }
    if (!super()) {
        if (maskreg & MASK_TINT) {      // no user interrupts, trap!
            // this goes to supervisor, which will assert int_pin later
            int_pending_trap = 1;
            return;
        }
    } else {
        if (maskreg & MASK_SINT) {   // block interrupts
            return;
        }
    }
    trace(trace_mpz80, "assert int_pin\n");
    int_pin = 1;
}

/*
 * do a virtual lookup of address and return the physical address and page attributes
 */
static void
getpte(word addr, paddr *paddrp, byte *attrp)
{
    byte taskid = taskreg & 0xf;
    byte page = (addr & 0xf000) >> 12;
    byte pte = (taskid << 5) + (page << 1);

    *paddrp = ((taskreg & 0xf0) << 16) | (maps[pte] << 12) + (addr & 0xfff);
    *attrp = maps[pte + 1];
}

static int prefix;      // was the last M1 a prefix instruction
#ifndef NODEBUG
int inst_disabled = 0;
extern int trace_inst;
#endif

#ifndef NODEBUG
byte
fubyte(word addr)
{
    paddr pa;
    byte attr;

    getpte(addr, &pa, &attr);
    return physread(pa);
}
#endif

#ifndef NODEBUG
/*
 * Which space an address is in, for display.  Three answers here: the
 * trap window while a trap sequence is running, the supervisor's on
 * board memory and map, or a numbered task.  The trap window reports the
 * offset into itself, since the pc it is running under means nothing.
 */
char *
dis_space(word addr, char *buf, int len)
{
    byte tr = (delay == 1) ? next_taskreg : taskreg;

    if (trapcount && (addr >= trapaddr) && (addr <= (trapaddr + 15))) {
        snprintf(buf, len, "trap:%02d", addr - trapaddr);
    } else if ((tr & 0xf) == 0) {
        snprintf(buf, len, "sys:%04x", addr);
    } else if (prog_name[tr & 0xf][0]) {
        char *b = prog_name[tr & 0xf], *p;
        for (p = prog_name[tr & 0xf]; *p; p++)
            if (*p == '/')
                b = p + 1;
        snprintf(buf, len, "%s:%04x", b, addr);
    } else {
        snprintf(buf, len, "tsk%d:%04x", tr & 0xf, addr);
    }
    return buf;
}
#endif

#ifndef NODEBUG
/*
 * The inverse of dis_space: normalise what someone typed into the string
 * dis_space would print, so a caller can watch for a place by comparing
 * the two.  The address is hex, except in the trap window where it is
 * the decimal offset dis_space reports.
 */
int
dis_parse(char *spec, char *buf, int len)
{
    char *colon = strchr(spec, ':');

    if (!colon || !colon[1])
        return 0;

    if (strncmp(spec, "trap:", 5) == 0) {
        int off = strtol(colon + 1, 0, 10);

        if (off < 0 || off > 15)
            return 0;
        snprintf(buf, len, "trap:%02d", off);
        return 1;
    }
    if (strncmp(spec, "sys:", 4) == 0) {
        snprintf(buf, len, "sys:%04x", (unsigned)strtol(colon + 1, 0, 16));
        return 1;
    }
    if (strncmp(spec, "tsk", 3) == 0 && isdigit((unsigned char)spec[3])) {
        snprintf(buf, len, "tsk%d:%04x", atoi(spec + 3),
            (unsigned)strtol(colon + 1, 0, 16));
        return 1;
    }
    return 0;
}
#endif

#ifndef NODEBUG
/*
 * The disassembler's fetch.  It has to decode an address exactly the way
 * get_byte does - supervisor sees the on board ram, registers, eprom and
 * fpu below 0x1000, everyone else goes through the map - because showing
 * mapped ram where the monitor's eprom actually is turns the whole
 * listing into nonsense.
 *
 * What it must not do is any of get_byte's other work: no trap sequence
 * redirection, no counting that sequence down, no task switch countdown,
 * no substituting a nop for a halt, no tracing.  Listing an instruction
 * is not the cpu asking for it, and must not move the machine along.
 */
byte
dis_byte(word addr)
{
    paddr pa;
    byte attr;
    byte tr;

    /*
     * Which task register applies is not simply the current one.  A write
     * to it starts a countdown of M1 fetches, and get_byte applies the
     * switch BEFORE it decodes the address - so when the countdown is
     * down to its last fetch, the opcode about to be read already belongs
     * to the new task.  dumpcpu asks us a moment before that fetch
     * happens, so we have to look ahead the same way, or every listing of
     * the instruction a task switch lands on shows the old space's bytes.
     * That is what made the rst 8 at 0x0009 read as ld (bc),a.
     */
    tr = (delay == 1) ? next_taskreg : taskreg;

    /*
     * A trap in progress is fetching from the rom window rather than
     * from wherever the pc points, so a listing has to follow it there
     * or it shows the memory the sequence is stepping over instead of
     * the sequence itself.  This is the remapping get_byte does - just
     * not the counting down of it, which is the cpu's business and not
     * ours.
     */
    if (trapcount && (addr >= trapaddr) && (addr <= (trapaddr + 15))) {
        addr = 0xbf0 + (addr - trapaddr);
    }

    if (!(((tr & 0xf) == 0) && (addr < LOCAL))) {
        byte save = taskreg;
        byte v;

        /*
         * getpte reads taskreg itself to pick the map, so the look ahead
         * has to be in force while it runs.  Put it back straight away:
         * nothing else may observe this, least of all the cpu.
         */
        taskreg = tr;
        getpte(addr, &pa, &attr);
        v = physread(pa);
        taskreg = save;
        return v;
    }
    switch (addr & 0xe00) {
    case RAM: case RAM + 0x200:
        return local_ram[addr];
    case REGS:
        return *rregp[addr & 3];
    case EPROM: case EPROM + 0x200:
        return eprom[addr - EPROM];
    case FPU:
        return ((addr >> 3) & 1) ? fpu_status : fpu_data;
    case MAP:                   // write only, and reading it is not our business
    default:
        return 0;
    }
}

word
fuword(word addr)
{
    return fubyte(addr) + (fubyte(addr+1) << 8);
}
#endif

/*
 * the mpz80 inhibits reads and writes for a fixed number of memory cycles after a trap
 * it also lets some instructions fetch from task 0 when doing a task switch
 */
unsigned char
get_byte(vaddr addr)
{
    byte attr;
    byte retval;
    byte m1 = status & S_M1;   /* stable for this fetch */

    vaddr orig = addr;
    paddr pa = addr;
    char *seg = "";
    char *regname = "";
    char *desc = "";

    /*
     * if we are in the middle of a trap sequence, we ignore the proffered address and
     * substitute memory addresses from the rom.
     * an added wrinkle is that if we are running, we count the memory fetches to stop
     * the trap sequence after 15.
     * if we are dumping out the the instruction using the disassembler, we also do the
     * remapping but DONT count down.
     */
#if 1
    // if we are trapping, ignore the passed in address
    if (trapcount) {
        if ((orig >= trapaddr) && (orig <= (trapaddr + 15))) {
            addr = 0xbf0 + (orig - trapaddr);
            //trace(trace_mpz80, "mpz80: trap %x replaced by %x\n", orig, addr);
            if (running) {
                trapcount--;
            }
        }
        if (trapcount == 0) {
            interrupt_check();
        }
    }
#else
    // if we are trapping, ignore the passed in address
    if (trapcount && running) {
        if (traceflags & trace_inst) {
            inst_disabled = 1;
            traceflags &= ~trace_inst;
        }
        addr = 0xbf0 + (15 - trapcount);
        trace(trace_mpz80, "mpz80: trap %x replaced by %x\n", orig, addr);
        trapcount--;
        if (trapcount == 0) {
            interrupt_check();
        }
        if (inst_disabled && !trapcount) {
            traceflags |= trace_inst;
        }
    }

#endif

    // the task register starts a countdown for instruction fetches
    if (delay != 0) {
        if (m1) {
            delay--;
        }
        if (delay == 0) {
            trace(trace_mpz80, "switching taskreg to %02x\n", next_taskreg);
            set_taskreg(next_taskreg);
            step_enter(next_taskreg, orig);
            interrupt_check();          // this may cause an interrupt
        }
    }

    local = super_flag && (addr < 0x1000);

    if (!local) {                           // if we are accessing mapped ram
        {
            byte page = addr >> 12;
            byte *pte = &maptab[page << 1];

            pa = segbase | (pte[0] << 12) | (addr & 0xfff);
            attr = pte[1];
        }
        trapreg = ((addr >> 12) << 4) | (trapreg >> 4);
        seg = "mapped:";
        if (!super_flag) {
            int exec = m1;
            /*
             * MPZ80 manual Table 1-1 and Table 4-9: Read-Only (01)
             * permits execute as well as read, Execute-Only (02)
             * permits execute, and Full (03) everything - so execute
             * is any nonzero attribute.  Testing attr & 0x2 denied it
             * for the Read-Only row, which the manual allows.
             */
            int ok = exec ? (attr & 0x3) : (attr & 0x1);

            if (!ok) {
                fault_trapreg = trapreg;
                mem_pending_fault = 1;      /* violation: block the read */
                retval = 0xff;
            } else {
                retval = physread(pa);
                if (attr & 0x4) {
                    fault_trapreg = trapreg;
                    mem_pending_fault = 1;  /* grow: access completed, now trap */
                }
            }
        } else {
            retval = physread(pa);
        }
    } else switch (addr & 0xe00) {
    case RAM: case RAM + 0x200:             // 1k static ram
        local = 0;
        seg = "ram:";
        pa = addr;
        retval = local_ram[addr];
        break;
    case REGS:                              // on board registers, only 2 bits decoded
        seg = "regs:";
        pa = addr & 3;
        regname = rregname[pa];
        retval = *rregp[pa];
        desc = bitdef(retval, rregbits[pa]);
        break;
    case MAP:                               // the map registers don't allow read
        printf("illegal map register read\n");
        break;
    case EPROM: case EPROM + 0x200:         // eprom
        local = 0;
        pa = addr - EPROM;
        seg = "eprom:";
        retval = eprom[pa];
        break;
    case FPU:                               // fpu has 2 registers
        seg = "fpu:";
        pa = (addr >> 3) & 1;
        if (pa) {
            regname = "status";
            desc = bitdef(fpu_status, fpustatb);
            retval = fpu_status;
        } else {
            regname = "data";
            retval = fpu_data;
        }
        break;
    }

    /*
     * when we encounter a halt instruction with M1 and are not in task 0, we return a NOP to the
     * emulation.  the next M1 after this starts executing at 0xbf0 by disabling the address bus
     * and driving the fetch via a counter.
     *
     * this logic is strictly speaking a hack, in that the returned value, NOP, really is the
     * byte at rom 0xbf0, and not a literal 0; that fetch is not a special case at all, it's just
     * the first byte fetched in the trap sequence.  making that code path flow clean is not
     * that easy, so the brute force here will have to do. - XXX
     */
    /*
     * 0038 is rst 38, and ff - the byte unwritten memory reads as - is
     * the opcode for rst 38.  So a program that runs off into nothing
     * lands in low memory, and the low memory it lands in holds no
     * handler: the djdma's bootstrap stub used to be there (nineteen
     * bytes at 0038, waiting on a flag at 004a), and with the card
     * strapped against bootstrapping it is not.  The rst then recurses
     * into itself and grinds the stack down through memory, at full
     * speed, with nothing to show for it.
     *
     * So say once that this is where the machine went, and let the stack
     * say where from: rst pushed the address after the instruction, so
     * the top of it is the return address of the last real code that ran.
     */
#ifndef NODEBUG
    if (m1) {
        if ((addr >= 0x38) && (addr <= 0x4c)) {
            if (!lowmem_reported) {
                char sbuf[16];

                lowmem_reported = 1;
                printf("rst 38 at %04x (%s), stack top %04x\n",
                    addr, dis_space(addr, sbuf, sizeof(sbuf)),
                    fuword(z80_get_reg16(sp_reg)));
            }
        } else {
            lowmem_reported = 0;
        }
    }

#endif

#ifndef NODEBUG
    /*
     * A call that was traced going in gets its answer reported coming
     * out, which is the first thing fetched back in user mode at the
     * address the caller resumes from.
     */
    if ((!super()) && (m1) &&
        (traceflags & trace_syscall)) {
        syscall_return(addr);
    }
#endif

    if ((!super_flag) &&
        (m1) &&
        (retval == 0x76) &&
        (!prefix) && (maskreg & MASK_HALT)) {
        /*
         * Every system call arrives as a halt trapping out of user mode,
         * but not always with the pc at 8.  A program is free to put its
         * own halt anywhere and reach it from location 8 - init has one
         * at 0x100b with a ret behind it - and upm calls a halt outright
         * because cp/m owns the rst vectors.  Testing for pc == 8 threw
         * away every call that did not take the plainest route, which
         * was all of init's.
         *
         * syscall_at already knows the difference: it looks behind the
         * return address for the rst (0xcf) or the call (0xcd) that got
         * there, and says so if it finds neither.  Let it decide.
         */
#ifndef NODEBUG
        if (traceflags & trace_syscall) {
            syscall_at(fuword(z80_get_reg16(sp_reg)));
        }
#endif
        trap(ST_RESET & ~ST_HALT, orig);
        seg = "nop:";
        retval = 0;
    }

    if ((super_flag) && (m1) &&
        (retval == 0x76) && (!prefix)) {
        /*
         * A halt fetched in task 0.  On real hardware this traps to the
         * monitor, which looks for a "double halt" - two halts in a row
         * - as the test programs' way of handing control back to it.
         * Micronix's reboot() syscall also drops the cpu here in an
         * endless halt loop, and for that the simulation just ends.
         * -H restores the hardware behaviour.
         */
        if (halt_exit) {
            printf("micronix: reboot: system halted\n");
            multio_restore_terminal();
            exit(0);
        }
        trap(ST_RESET & ~ST_HALT, orig);
        seg = "nop:";
        retval = 0;
    }

    if (running && (m1) &&
        ((retval == 0xED) || (retval == 0xDD) || (retval == 0xFD) || (retval == 0xCB))) {
        prefix = 1;
    } else {
        prefix = 0;
    }

#ifndef NODEBUG
    if ((running && ((traceflags & trace_mem)) ||
        (local && (traceflags & trace_mpz80)))) {
        l("mem: read %04x (%s%06x) %s got %02x %s\n",
            orig, seg, pa, regname, retval, desc);
    }
#endif
    return retval;
}

void
put_byte(vaddr addr, unsigned char value)
{
    paddr pa;
    byte attr;
    byte local;
    char **bitsp = 0;
    char *seg = "";
    char *regname = "";
    char *desc = "";
    char *cmd;
 
    local = super_flag && (addr < 0x1000);

#ifndef NODEBUG
    if (nwatch) {
        int w;

        for (w = 0; w < nwatch; w++) {
            if (addr < watchlo[w] || addr > watchhi[w])
                continue;
            {
                char sbuf[16];
                paddr wpa;
                byte wattr;

                if (super() && (addr < 0x1000)) {
                    wpa = addr;
                } else {
                    getpte(addr, &wpa, &wattr);
                }
                printf("watch: %04x <- %02x %s (physical %06x) from %s\n",
                    addr, value,
                    (value >= 0x20 && value < 0x7f) ? (char[]){'\'', value, '\'', 0} : "   ",
                    wpa,
                    dis_space(z80_get_reg16(pc_reg), sbuf, sizeof(sbuf)));
            }
        }
    }
#endif

    if (!local) {                           // mapped ram
        seg = "mapped:";
        {
            byte page = addr >> 12;
            byte *pte = &maptab[page << 1];

            pa = segbase | (pte[0] << 12) | (addr & 0xfff);
            attr = pte[1];
        }
        trapreg = ((addr >> 12) << 4) | (trapreg >> 4);
        if (!super_flag) {
            if ((attr & 0x3) != 3) {
                fault_trapreg = trapreg;
                mem_pending_fault = 1;      /* violation: block the write */
            } else {
                physwrite(pa, value);
                if (attr & 0x4) {
                    fault_trapreg = trapreg;
                    mem_pending_fault = 1;  /* grow: access completed, now trap */
                }
            }
        } else {
            physwrite(pa, value);
        }
    } else switch(addr & 0xe00) {
    case RAM: case RAM + 0x200:             // 1k static ram
        local = 0;
        seg = "ram:";
        pa = addr;
        local_ram[addr] = value;
        break;
    case REGS:                              // on-board registers, 2 bits decoded
        seg = "regs:";
        pa = addr & 3;
        desc = bitdef(value, wregbits[pa]);
        regname = wregname[pa];
        *wregp[pa] = value;
        if ((addr & (REGS | 0x3)) == TASK) {
            setrom(1);
            /*
             * The manual says seven, twice: "a hardware delay of seven
             * instruction fetches (M1 cycles) before execution begins in
             * the desired task's memory space.  The 7th instruction fetch
             * after writing into the task register should therefore be a
             * user routine."
             *
             * Eight is right anyway, because those are not the same
             * count.  An ED or CB prefixed instruction is one instruction
             * fetch and two M1 cycles, and micronix's return to user runs
             * ld sp,(0ah) - ED 7B - between the write and the jump.  Seven
             * instructions, eight M1 cycles, and this counts cycles.
             *
             * Setting it to seven does not boot at all, which is the
             * check worth remembering: the count is only meaningful
             * against the instruction sequence that uses it.
             */
            delay = 8;
        }
        interrupt_check();
        break;
    case MAP:                               // access to mapping ram
        seg = "maps:";
        paddr offset = addr & 0x1ff;
        byte task = (addr >> 5) & 0xf;
        byte page = (addr >> 1) & 0xf;
#ifndef NODEBUG
        if (traceflags & trace_map) {
            l("map register %x write %x task %d page %x ", addr, value, task, page);
            if (addr & 0x01) {
                lc("%s %s\n", value & 0x8 ? "r10" : "", pattr[value & 0x3]);
            } else {
                lc("physical 0x%2x000\n", value);
            }
        }
#endif
        maps[offset] = value;
        break;
    case EPROM: case EPROM + 0x200:         // fung wha?!
        printf("write to eprom\n");
        break;
    case FPU:                               // write to fpu registers
        seg = "fpu:";
        pa = (addr >> 3) & 1;
        if (pa) {
            regname = "command";
            desc = fpucmd[value];
            if (!cmd) cmd = "";
            fpu_cmd = value;
        } else {
            regname = "data";
            fpu_data = value;
        }
        break;
    }
#ifndef NODEBUG
    if ((running && ((traceflags & trace_mem)) ||
        (local && (traceflags & trace_mpz80)))) {
        l("mem: write %04x (%s%06x) %s put %02x %s\n", addr, seg, pa, regname, value, desc);
    }
#endif
}

byte
input(portaddr p)
{
    return s100_input(p);
}

void
output(portaddr p, byte v)
{
    s100_output(p, v);
}

/*
 * whenever a trap happens, this address is forced onto the address bus
 */
#define	TRAPADDR	0xBF0

// the bus just changed the s100 interrupt line
void
mpz80_intr(int value)
{
    trace(trace_mpz80, "mpz80: mpz80_intr(%d)\n", value);
    int_line = value;
    interrupt_check();
}

int
mpz80_startup()
{
    setrom(0);
    if (config_sw & CONF_SET) {
        switchreg = config_sw & 0xff;   // could be multiple bytes of config
    }
    z80_set_reg16(pc_reg, 0);
    int_change = mpz80_intr;
    trap(ST_RESET, 0);
    return 0;
}

void
mpz80_usage()
{
    printf("config switch values:\n");
    printf("\t0x04 - multiuser after the single-user idle timeout\n");
    printf("\t0x08 - enable boot from the floppy\n");
    printf("\t0x10 - enable boot from hdcdma/disk3\n");
    printf("\t0x20 - enable boot from ide\n");
    printf("\t0x40 - enable boot from scsi\n");
    printf("\t0x80 - enable boot from hdca/disk2\n");
    printf("\tno 0x08..0x80 bit: enter the monitor\n");
}

/*
 * this sets up our emulator settings before we do argument processing
 */
int 
mpz80_setup()
{
    rom_filename = "mon500.bin";
    rom_size = 4096;
    /*
     * The machine's usual set: the floppy, hdcdma/disk3, ide and
     * scsi enabled, multiuser after the single-user timeout.  The
     * monitor boots when any of 008h..080h is set; 080h (hdca/disk2)
     * is not in the default.  -c replaces the whole register, and -B
     * names one boot device.
     */
    switchreg = SW_MULTI | SW_FLOPPY | SW_HDC | SW_IDE | SW_SCSI;  // 0x7c
    keybreg = 0;
    set_taskreg(0);

#ifndef NODEBUG
    trace_mpz80 = register_trace("mpz80");
    trace_trap = register_trace("trap");
    trace_map = register_trace("map");
    trace_mem = register_trace("mem");
    trace_syscall = register_trace("syscall");
    register_mon_cmd('m', "[task]\tdump memory map", map_cmd);
#endif
    register_output(0xd0, ctrl_out);   /* kernel -> sim control port */
    register_output(0xd1, name_out);   /* kernel -> sim program name */
    return 0;
}

struct driver mpz80_driver = {
    "mpz80",
    &mpz80_usage,
    &mpz80_setup,
    &mpz80_startup,
    0
};

/*
 * this grammar makes the compiler call this function before main()
 * this means we can add drivers by just adding them to the link
 */
__attribute__((constructor))
void
register_mpz80_driver()
{
    register_driver(&mpz80_driver);
}

/*
 * vim: tabstop=4 shiftwidth=4 expandtab:
 */
