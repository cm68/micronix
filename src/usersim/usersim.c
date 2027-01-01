/*
 * micronix. this emulates the micronix user mode 
 *
 * usersim/usersim.c
 *
 * Changed: <2026-08-11 01:50:49 curt>
 *
 * Copyright (c) 2018, Curt Mayer 
 * do whatever you want, just don't claim you wrote it. 
 * warrantee: madness! nope. 
 *
 * plugs into the z80emu code from: 
 *  Copyright (c) 2012, 2016 * Lin Ke-Fong 
 *  Copyright (c) 2012 Chris Pressey This code is free, do
 * whatever you want with it. 
 *
 * vim: tabstop=4 shiftwidth=4 expandtab:
 */

#define	_GNU_SOURCE

#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <sys/fcntl.h>
#include <sys/mman.h>
#include <dirent.h>
#include <time.h>
#include <errno.h>
#include <termios.h>
#include <unistd.h>
#include <limits.h>
#include <string.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <sys/uio.h>
#ifdef __linux__
#include <sys/prctl.h>
#endif
#include <poll.h>
#include <ctype.h>
#include <signal.h>
#define trace xxtrace
#include <curses.h>
#undef trace
#include <pthread.h>

#include "../micronix/include/types.h"
#include "../micronix/include/sys/fs.h"
#include "../micronix/include/sys/ptrace.h"

#include "../include/sim.h"
#include "../include/disz80.h"
#include "../include/util.h"
#include "../include/mnix.h"
#include "../include/fslib.h"
#include "../hwsim/d1/nic.h"
#include "../include/imd.h"
#include "../include/lockfile.h"
#include "../include/gui.h"

/*
 * The on-disk directory entry, which fslib's getdirent hands back.  sys/dir.h
 * defines it but also #defines d_ino/d_name, which clobbers the host
 * <dirent.h>, so spell it here and leave the header alone.
 */
struct dir {
    UINT ino;
    char name[14];
};

#ifdef __APPLE__
    typedef void (*sighandler_t)(int);
#endif

/*
 * The chips Z80 instance and its pin-level tick callback - the raw
 * interface, no longer behind a pluggable shim.  The memory accessors
 * this tick reaches (get_byte, put_byte, input, output, int_ack) are
 * what differ between usersim and hwsim/d1, which is why the CPU lives
 * here rather than in a shared library.  The register accessors the
 * debugger uses are inline in ../include/z80glue.h.
 */
#ifdef Z280
#include "../include/z80glue.h"
#else
#define CHIPS_IMPL
#include "../include/z80glue.h"

z80_t z80;
z80_desc_t context;
#endif
unsigned long long sim_cycles;
/*
 * The running total of Z80 cycles, in a shared mapping rather than a
 * plain global: a plain global is copied by the host fork the guest's
 * fork uses, so a parent would not see its children's cycles.  times()
 * hands this out as tms_cutime and a caller differences it around a
 * wait.
 */
unsigned long long *shared_cycles;
byte status;
int int_pin;
int nmi_pin;
byte control;
byte unhalt;

#ifndef Z280
uint64_t
z80_tick(int num_ticks, uint64_t pins, void *user_data)
{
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

void
z80_run()
{
	do {
		z80_exec(&z80, 1);
		sim_cycles++;
		(*shared_cycles)++;
	} while (!z80_opdone(&z80));
}
#else
void
z80_init()
{
	z280_init();
}

void
z80_run()
{
	z280_step();
	sim_cycles++;
	(*shared_cycles)++;
}
#endif

/*
 * include files from micronix source
 */
#include "../micronix/include/obj.h"

#define	LISTLINES	8
#define	STACKTOP	0xffff
#define MAXIMUM_STRING_LENGTH   100

static int do_exec(char *name, char *guest, char **argv, char **envp, int report);
static void emulate();
void SystemCall();
void int_handler();
void quit_handler();
void catchsig(int hsig, void (*fn)());
void tty_wake();
void initpids();
void initinums();
int hostsig(int gsig);
void initmemdev();
void procroot(int lpid);
void procfork(int child_gpid, int parent_gpid);
void procsetcmd(int gpid, char *name);
void procfree(int gpid);
int selfgpid();
char *base_name(char *p);

/*
 * The terminal as we found it, saved at startup and put back at exit.
 * The guest - upm, say - drives the host tty through the stty syscall,
 * and an exit that skips the guest's own restore (the monitor's q, a
 * fault, a killed process) would otherwise leave the user's tty in
 * raw/cbreak mode.
 */
struct termios orig_tty;
int tty_saved;

void
restore_tty()
{
    if (tty_saved)
        tcsetattr(0, TCSANOW, &orig_tty);
}

#define	DEFROOT	"filesystem"

extern WINDOW **win;

int traceflags;
/*
 * V_CYCLE: what the program cost the Z80.
 *
 * The core has counted clocks all along - z80emu returns the cycles
 * each instruction took and emushim keeps the running total, because
 * hwsim's timers are driven off it.  Nothing on this side ever asked
 * for the number, so the one question a simulator is uniquely able to
 * answer went unanswered: not how long a program took to simulate,
 * which is a fact about this machine, but how long it would take on
 * the one being simulated.
 *
 * Counted from the image, not from the simulator's start.  exec is
 * where a program begins, so that is where the baseline is taken, for
 * the same reason the stack and text-write counters are reset there -
 * otherwise every program is billed for its predecessors.
 */
unsigned long long cyc_base;    /* the count when this image was loaded */
char cyc_name[192];             /* and which image with what args */
int sp_report;                  /* -S: process accounting at exit */
unsigned short sp_lowater = 0xffff;
unsigned short sp_initial;
int sp_overflow;                /* the stack has been below the break */
/*
 * Process accounting, reported at exit under -S.  The disk counters
 * count the guest's read and write system calls against regular files
 * and directories, and the bytes they moved - tty, pipe and /dev/mem
 * traffic is not disk.  brk0 is the break exec established, so the
 * heap the program grew since is brake - brk0.
 */
unsigned long long acct_reads;  /* disk read system calls */
unsigned long long acct_writes; /* disk write system calls */
unsigned long long acct_rbytes; /* bytes read */
unsigned long long acct_wbytes; /* bytes written */
unsigned short brk0;            /* the break at exec, before any sbrk */

/*
 * text segment writes: [tprot_lo, tprot_hi) is the text of the image
 * the loader put in place, for images that have a text segment to
 * speak of.  a store into it is *not* an error - micronix does not
 * write protect text, and whitesmith's puts string literals in among
 * the code, so a program that walks a literal ("0" bumped to "9" to
 * find a man section) writes its own text on purpose.  the count is
 * therefore only a curiosity, reported under -W.
 */
/*
 * the hole between the break and the stack.  memory is mapped in 4K
 * segments, and grow() (sys/malloc.c) maps the segment the break is in
 * on demand - a store there is not an error.  A segment strictly
 * between the break's segment and the stack's is the hole; grow()
 * refuses it and sends SIGSEGV.  This used to let every store through,
 * which is how a libc sbrk that moved its own idea of the break
 * without ever telling the kernel went unnoticed: every allocation
 * past the real break landed in the hole and worked perfectly here.
 *
 * armed only while the guest is running - the loader writes the image
 * in through the same put_byte, before there is a stack to speak of.
 *
 * A store from the cpu into that hole is a memory fault, not a store.
 * The machine leaves the byte unwritten, takes MEMF, and runs the
 * program's handler; the instruction is retried when the handler
 * returns, which is how the Bourne shell grows its arena.  So the cpu
 * state from before the instruction is kept, a faulting store is
 * dropped, and the instruction is re-run after the signal has been
 * delivered.  Stores the simulator itself makes - a copyout at a
 * syscall - have no instruction to retry and still land.
 */
extern unsigned short brake;    /* defined below, used in put_byte */
int gap_check = 1;              /* -B turns it off */
int gap_armed;
int gap_hits;
int memfault;                   /* an instruction store hit the hole */
int cpu_store;                  /* put_byte is inside z80_run */
z80_t inst_start;               /* cpu state at the start of the instruction */

int tprot_report;               /* -W: report writes into text */
unsigned short tprot_lo;
unsigned short tprot_hi;
int tprot_hits;
unsigned short tprot_addr, tprot_pc;
FILE *repfp;                    /* report stream: dup of stderr, immune
                                   to the guest closing fd 2 */
int debug_terminal;
int am_root = 1;
int mypid;
static int trap_pid;
FILE *tty;
extern int logfd;

char curdir[1000] = "";
char *rootdir;
char *execprog;
ino_t rootinode;
char *devdir;                   /* -D: dir holding bdev(maj,min) images */

/*
 * The mount table.  Entry 0 is never used as a mount: a resolver result
 * of -1 means the host tree (the root filesystem), so a live mount is any
 * entry with used set.  A block device maps to <devdir>/bdev(major,minor),
 * which fslib opens with the geometry it reads off the minor number.
 *
 * It is a shared mmap, like the open-file table: the guest forks are real
 * host forks, and a mount made by one command (mount(8) in its own process)
 * has to be visible to the next (ls in a fresh child).  Everything here is
 * a value - no pointers - because a pointer to one process's heap would be
 * a dangling pointer in the next.  The image path is reconstructed from
 * major/minor and devdir, and the filesystem handle is reopened on demand.
 */
#define NMOUNT  8
struct mnt {
    int used;
    int major, minor;
    int ronly;
    char mpath[PATH_MAX];       /* canonical guest mount point, e.g. "/mnt" */
};
struct mnt *mlist;

/* i/o buffer used for real system calls */
char iobuf[65536];

struct stat sbuf;

char *initfile[] = {
    "/bin/sh",
    0
};

#define	V_SYS	(1 << 0)        /* trace system calls */
#define	V_DATA	(1 << 1)        /* dump bulk data from system calls */
#define	V_EXEC	(1 << 2)        /* exec args */
#define	V_INST	(1 << 3)        /* instructions */
#define	V_ASYS	(1 << 4)        /* even small syscalls */
#define	V_SYS0	(1 << 5)        /* dump raw syscall args */
#define	V_ERROR	(1 << 6)        /* perror on system calls */
#define V_SFAIL (1 << 7)        /* breakpoint on syscall fail */
#define V_FUNC  (1 << 8)        /* trace functions */
#define V_FUNC0 (1 << 9)        /* skip tracing c helpers */
#define V_CYCLE (1 << 10)       /* cycles the image cost, at exit */

/*
 * memory driver for trivial 64k used in usersim
 */
unsigned char memory[65536];

#define TRACEN 20
static unsigned char *trace_step;
static unsigned char *trace_stopped;
static unsigned char *trace_exec;
static unsigned char *trace_syscall;	/* per slot: stop at syscalls */
static unsigned char *trace_sysstop;	/* per slot: the stop reason */
static unsigned char *trace_fork;	/* per slot: hold fork children */
static unsigned char *trace_attached;	/* per slot: a tracer holds it */
static unsigned char *trace_event;	/* per slot: it has stopped */
static unsigned char *trace_exit;	/* per slot: it has left */
static unsigned short *trace_exitpid;	/* the pid for that event */
static int trace_slot = -1;		/* this process's slot, cached */
static int fork_follow;			/* a fork child is wanted by -f */

void
put_byte(unsigned short addr, unsigned char value)
{
    if (watchpoint_at(addr)) {
        /*
         * The pc has to be reported here rather than left to the
         * monitor: the stop is deferred to the top of the next
         * instruction, so by the time the monitor runs the pc is no
         * longer the one that did the write.  Old and new value
         * because "who wrote this" and "what did they write" are
         * usually the same question.
         */
        message("watchpoint: write %04x %02x -> %02x at pc %04x\n",
            addr, memory[addr], value, z80_get_reg16(pc_reg));
        watchpoint_touched = 1;
    }
    if (gap_check && gap_armed && brake) {
        unsigned short xsp = z80_get_reg16(sp_reg);
        unsigned short seg = addr >> 12;

        /*
         * Memory is allocated in 4K segments and grow() (sys/malloc.c)
         * grows the segment the break is in on demand: a store there
         * is not a hole at all.  Only a segment strictly between the
         * break's and the stack's is refused, and that is the one
         * that gets SIGSEGV.  The core writes the two bytes of a push
         * before it moves sp, so during one the live sp stands just
         * above the bytes going down - a few bytes of slack covers
         * the instruction in flight.
         */
        if (addr >= brake && xsp > 4 && addr < xsp - 4
            && (brake >> 12) < seg && seg < (xsp >> 12)) {
            if (gap_hits++ < 5)
                message(
                    "segv: write %04x is between the break %04x and sp %04x, at pc %04x\n",
                    addr, brake, xsp, z80_get_reg16(pc_reg));
            /*
             * The byte is not written: the machine faults, the
             * handler runs, and the instruction is retried against
             * whatever the handler did to the break.
             */
            if (cpu_store) {
                memfault = 1;
                return;
            }
        }
    }
    if (tprot_hi && addr >= tprot_lo && addr < tprot_hi) {
        if (tprot_hits++ == 0) {
            tprot_addr = addr;
            tprot_pc = z80_get_reg16(pc_reg);
            if (tprot_report) {
                message("text write: %04x at pc %04x sp %04x\n",
                    addr, tprot_pc, z80_get_reg16(sp_reg));
            }
        }
    }
    memory[addr] = value;
}

void
put_word(unsigned short addr, unsigned short value)
{

    put_byte(addr, value & 0xff);
    put_byte(addr+1, (value >> 8) & 0xff);
}

/*
 * Write a 32-bit value in the guest's long layout: the high word at
 * the lower address (NUXI), which is how ccc's long lives in memory.
 */
void
put_long(unsigned short addr, unsigned long value)
{
    put_word(addr, (value >> 16) & 0xffff);
    put_word(addr + 2, value & 0xffff);
}

/*
 * Read watchpoints.  get_word does not go through get_byte, so the
 * check has to be in both or half the reads are invisible - and a
 * word read of a pointer is exactly the case these are wanted for.
 */
static void
rwatch(unsigned short addr, unsigned short value, int width)
{
    if (!rwatchpoint_at(addr))
        return;
    if (width == 2)
        message("watchpoint: read %04x -> %04x at pc %04x\n",
            addr, value, z80_get_reg16(pc_reg));
    else
        message("watchpoint: read %04x -> %02x at pc %04x\n",
            addr, value, z80_get_reg16(pc_reg));
    watchpoint_touched = 1;
}

unsigned short
get_word(unsigned short addr)
{
    unsigned short v = memory[addr] + (memory[addr + 1] << 8);

    rwatch(addr, v, 2);
    if (rwatchpoint_at(addr + 1))
        rwatch(addr + 1, v >> 8, 1);
    return v;
}

unsigned char
get_byte(unsigned short addr)
{
    addr &= 0xffff;
    rwatch(addr, memory[addr], 1);
    return memory[addr];
}

/*
 * one address space here, so a spec is just an address
 */
int
dis_parse(char *spec, char *buf, int len)
{
    char *p = strchr(spec, ':');

    snprintf(buf, len, "%04x", (unsigned)strtol(p ? p + 1 : spec, 0, 16));
    return 1;
}

/*
 * usersim has one address space, so there is nothing to qualify
 */
char *
dis_space(unsigned short addr, char *buf, int len)
{
    snprintf(buf, len, "%04x", addr);
    return buf;
}

/*
 * the disassembler's fetch: like get_byte but without tripping a read
 * watchpoint, because listing an instruction is not the program
 * reading that byte.
 *
 * everything the simulator reads in order to *describe* the machine -
 * the monitor's dump, the syscall and function traces, a string being
 * shown beside an argument - goes through here rather than through
 * get_byte.  the alternative is a debugger whose own output is what
 * fires the watchpoint it was asked to set, and a trace that reports
 * reads the program never made.
 */
unsigned char
dis_byte(unsigned short addr)
{
    return memory[addr & 0xffff];
}

/*
 * the word form of the same thing.  get_word is not two get_bytes here
 * either, so this cannot be left to the caller.
 */
unsigned short
dis_word(unsigned short addr)
{
    return memory[addr & 0xffff] | (memory[(addr + 1) & 0xffff] << 8);
}

unsigned char
input(unsigned short p)
{
    return 0;
}

void
output(unsigned short p, unsigned char v)
{
}

/*
 * Physical memory hooks for the Z280 MMU.  usersim's memory is one
 * 64K array; an untranslated access remains on get_byte/put_byte (with
 * their watchpoints and fault checks), so this is only reached when the
 * MMU is enabled and maps a page into that array.  Addresses outside
 * the simulated RAM read as open bus.
 */
#ifdef Z280
unsigned char
z280_phys_read(paddr addr)
{
    return addr < sizeof memory ? memory[addr] : 0xff;
}

void
z280_phys_write(paddr addr, unsigned char v)
{
    if (addr < sizeof memory)
        memory[addr] = v;
}
#endif

unsigned char
int_ack()
{
    return 0;
}

void
copyout(byte *buf, paddr pa, int len)
{
    while (len--) {
        put_byte(pa++, *buf++);
    }
}

void
copyin(byte *buf, paddr pa, int len)
{
    while (len--) {
        *buf++ = get_byte(pa++);
    }
}

static void
push(unsigned short s)
{
    unsigned short sp;

    sp = z80_get_reg16(sp_reg);
    sp -= 2;
    z80_set_reg16(sp_reg, sp);

    put_word(sp, s);
}

static unsigned short
pop()
{
    unsigned short i;
    unsigned short sp;

    sp = z80_get_reg16(sp_reg);
    i = get_word(sp);
    sp += 2;
    z80_set_reg16(sp_reg, sp);

    return (i);
}

char *progname;

char *vopts[] = {
    "V_SYS", "V_DATA", "V_EXEC", "V_INST", 
    "V_ASYS", "V_SYS0", "V_ERROR", "V_SFAIL", 
    "V_FUNC", "V_FUNC0", "V_CYCLE", 0
};

char *seekoff[] = { "SET", "CUR", "END" };

int verbose;

unsigned short brake;
volatile int breakpoint;

char namebuf[PATH_MAX];
char workbuf[PATH_MAX];

#define MAXFILE 63

/*
 * A file served out of a mounted Micronix filesystem image (or a raw block
 * device), read and written through fslib.  There is no host descriptor for
 * it; the fd is a placeholder (/dev/zero) that never reaches the guest, and
 * the shared seek pointer lives in the open file table like any other.
 */
struct mopen {
    int isdev;                  /* 1 = raw block device, 0 = inode */
    int writable;               /* opened for writing: iput on close */
    struct super *fs;           /* the open fslib filesystem */
    struct dsknod *ip;          /* iget()'d inode; ifree on close */
    int size;                   /* logical size: file, dir entries, or device */
    int lockfd;                 /* the image lock, -1 when none */
    char blk[512];              /* block scratch buffer */
    unsigned char *dirbuf;      /* directory snarf buffer */
    int dirend;
};

/*
 * colossal hack for special files
 * the file offset to do alternate sector skew
 */
struct openfile {
    int major;
    int minor;
    char dt;
    int special;        // is a special file needing sector hackery
    int memdev;         // the fake /dev/mem: served from the shared image
    int netdev;         // the network card (/dev/net): nic.c's socket face
    int procdev;        // /dev/proc: a process handle
    int procpid;        // its target guest pid, 0 while unbound
    int ofile;          // the open file it names, -1 for none
    int filesize;
    int noseek;         // pipe, tty or socket: the host holds the position
    struct mopen *mo;   // mounted-filesystem / block-device backing
} files[MAXFILE + 1];

/*
 * The open file table.
 *
 * A descriptor is not the file.  sys/file.h is two fields -
 *
 *      struct file {
 *          UINT8 mode;
 *          UINT8 count;
 *          struct inode *inode;
 *          UINT32 rwptr;
 *      } flist[];
 *
 * - a count and a seek pointer, and olist[] in each process points at
 * one of these rather than holding a position of its own.  That is
 * what lets several descriptors name one open file: dup makes a
 * second name for one, and fork gives the child the same ones its
 * parent had.  In both cases the position is shared, and advancing it
 * through one descriptor advances it through all of them.
 *
 * We had it the other way round - a position per descriptor, in
 * memory fork copies - and both halves of that were wrong.  A forked
 * child seeked back to wherever its parent had been at the fork and
 * wrote on top of it, so a background command with its output
 * redirected overwrote whatever the shell wrote next; and dup handed
 * back a private copy of the position, which is the one thing a dup
 * must never do - 2>&1 and >& weld two descriptors together and then
 * expect them to stay welded.
 *
 * So it lives out here, shared the way the pid registry is and
 * counted the way the kernel's is: every descriptor pointing at a
 * slot is one count, and the slot is free when the last one goes.
 */
#define NFILE   60              /* sys/sys.h: the kernel's file table */

struct ofile {
    int count;                  /* descriptors pointing here; 0 is free */
    long rwptr;                 /* the seek pointer - the shared thing */
    int append;                 /* O_APPEND: writes seek to the end */
};

struct ftab {
    pthread_mutex_t mutex;
    struct ofile file[NFILE];
} *ftab;

void
initfiles()
{
    pthread_mutexattr_t attr;
    int i;

    ftab = (struct ftab *)mmap((void *)NULL, sizeof(struct ftab),
        PROT_READ|PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, 0, 0);
    if (ftab == (struct ftab *)-1) {
        perror("initfiles");
        exit(2);
    }
    /*
     * The lock is in memory that other processes hold too, so it has
     * to be a lock they can use.
     */
    pthread_mutexattr_init(&attr);
    pthread_mutexattr_setpshared(&attr, PTHREAD_PROCESS_SHARED);
    pthread_mutex_init(&ftab->mutex, &attr);

    for (i = 0; i < NFILE; i++) {
        ftab->file[i].count = 0;
        ftab->file[i].rwptr = 0;
        ftab->file[i].append = 0;
    }
    for (i = 0; i <= MAXFILE; i++)
        files[i].ofile = -1;
}

/*
 * The mount table is shared the same way: a mount made by one guest
 * process has to be visible to the next.  All-value (no pointers), so
 * nothing in it names a process's own heap.
 */
void
initmnts()
{
    int i;

    mlist = (struct mnt *)mmap((void *)NULL, sizeof(struct mnt) * NMOUNT,
        PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, 0, 0);
    if (mlist == (struct mnt *)-1) {
        perror("initmnts");
        exit(2);
    }
    for (i = 0; i < NMOUNT; i++)
        mlist[i].used = 0;
}

/*
 * A fresh open file, with one descriptor naming it.  -1 when the
 * table is full, which is ENFILE - the whole machine is out, not just
 * this process.
 */
int
falloc()
{
    int i;

    pthread_mutex_lock(&ftab->mutex);
    for (i = 0; i < NFILE; i++) {
        if (ftab->file[i].count == 0) {
            ftab->file[i].count = 1;
            ftab->file[i].rwptr = 0;
            ftab->file[i].append = 0;
            pthread_mutex_unlock(&ftab->mutex);
            return i;
        }
    }
    pthread_mutex_unlock(&ftab->mutex);
    return -1;
}

/*
 * another descriptor names this open file - a dup, or a fork
 */
void
fhold(int slot)
{
    if ((slot < 0) || (slot >= NFILE))
        return;
    pthread_mutex_lock(&ftab->mutex);
    ftab->file[slot].count++;
    pthread_mutex_unlock(&ftab->mutex);
}

/*
 * one fewer.  the last one out frees the slot.
 */
void
frele(int slot)
{
    if ((slot < 0) || (slot >= NFILE))
        return;
    pthread_mutex_lock(&ftab->mutex);
    if (ftab->file[slot].count > 0)
        ftab->file[slot].count--;
    pthread_mutex_unlock(&ftab->mutex);
}

/*
 * the seek pointer of the file a descriptor names
 */
long
getoff(int fd)
{
    long o;

    if ((fd < 0) || (fd > MAXFILE) || (files[fd].ofile < 0))
        return 0;
    pthread_mutex_lock(&ftab->mutex);
    o = ftab->file[files[fd].ofile].rwptr;
    pthread_mutex_unlock(&ftab->mutex);
    return o;
}

void
setoff(int fd, long o)
{
    if ((fd < 0) || (fd > MAXFILE) || (files[fd].ofile < 0))
        return;
    pthread_mutex_lock(&ftab->mutex);
    ftab->file[files[fd].ofile].rwptr = o;
    pthread_mutex_unlock(&ftab->mutex);
}

/*
 * A read or a write moves the pointer by what it transferred, and the
 * whole point is that it moves for everyone naming the file, so this
 * adds to the shared copy rather than reading it and putting it back.
 */
void
addoff(int fd, long delta)
{
    if ((fd < 0) || (fd > MAXFILE) || (files[fd].ofile < 0))
        return;
    pthread_mutex_lock(&ftab->mutex);
    ftab->file[files[fd].ofile].rwptr += delta;
    pthread_mutex_unlock(&ftab->mutex);
}

/*
 * O_APPEND belongs to the open file, not the descriptor: dup and fork
 * share it, the same way they share the position.
 */
int
isappend(int fd)
{
    int a;

    if ((fd < 0) || (fd > MAXFILE) || (files[fd].ofile < 0))
        return 0;
    pthread_mutex_lock(&ftab->mutex);
    a = ftab->file[files[fd].ofile].append;
    pthread_mutex_unlock(&ftab->mutex);
    return a;
}

void
setappend(int fd, int a)
{
    if ((fd < 0) || (fd > MAXFILE) || (files[fd].ofile < 0))
        return;
    pthread_mutex_lock(&ftab->mutex);
    ftab->file[files[fd].ofile].append = a;
    pthread_mutex_unlock(&ftab->mutex);
}

/*
 * Let go of the open file a descriptor named.  Called where a
 * descriptor stops existing: a close, a process exiting, and the
 * paths that opened something of the host's and then found the guest
 * had no room for it.
 */
void
dropfd(int fd)
{
    if ((fd < 0) || (fd > MAXFILE))
        return;
    frele(files[fd].ofile);
    files[fd].ofile = -1;
}

/*
 * A guest descriptor is not a host descriptor.
 *
 * Micronix gives a process NOPEN of them - see olist[] in sys/proc.h -
 * numbered from zero, and open hands back the lowest that is free.  We
 * were returning the host's number instead, and the host's free list is
 * not the guest's: the simulator has its own files open, so a program's
 * first open came back 5 where the machine gives 3, and nothing stopped
 * it opening forty when the kernel stops at sixteen.  A program that
 * hoards descriptors, or one that believes what the number will be, ran
 * here and did something else on the metal.
 *
 * The map is what the process owns.  It survives exec, because the
 * descriptors do.
 */
#define NOPEN   16              /* sys/proc.h: struct file *olist[NOPEN] */

int fdmap[NOPEN];

void
fdmap_init()
{
    int i;

    for (i = 0; i < NOPEN; i++)
        fdmap[i] = (i < 3) ? i : -1;
}

/*
 * the host descriptor a guest one stands for, or -1 if it has none
 */
int
hostfd(int gfd)
{
    if ((gfd < 0) || (gfd >= NOPEN))
        return -1;
    return fdmap[gfd];
}

/*
 * give a host descriptor the lowest free guest number, the way the
 * kernel would.  -1 when the process is full, which is EMFILE.
 */
int
mapfd(int hfd)
{
    int i;

    for (i = 0; i < NOPEN; i++) {
        if (fdmap[i] == -1) {
            fdmap[i] = hfd;
            return i;
        }
    }
    return -1;
}

void
unmapfd(int gfd)
{
    if ((gfd >= 0) && (gfd < NOPEN))
        fdmap[gfd] = -1;
}

/*
 * A fork gives the child the descriptors its parent had, and an exit
 * takes a process's away.  olist is what a process owns, so that is
 * what gets counted: a descriptor duplicated onto another is two
 * entries and two counts, the way the kernel would have it.
 */
void
holdfds()
{
    int i;

    for (i = 0; i < NOPEN; i++)
        if (fdmap[i] >= 0)
            fhold(files[fdmap[i]].ofile);
}

void
relefds()
{
    int i;

    for (i = 0; i < NOPEN; i++)
        if (fdmap[i] >= 0)
            frele(files[fdmap[i]].ofile);
}

/*
 * Learn where a descriptor already is, rather than assuming.
 *
 * seekfile() below pushes the notional offset at the host before every
 * read and write, which is only meaningful for a descriptor that has a
 * position and whose position we set.  A pipe has neither: the lseek
 * fails with ESPIPE and is thrown away, once per I/O, forever.
 */
int
adoptfd(int fd)
{
    off_t o;

    if ((fd < 0) || (fd > MAXFILE))
        return -1;
    /*
     * This descriptor is a new open, so whatever it named before has
     * one fewer name.  The paths that close a host descriptor without
     * coming through here would otherwise strand a slot.
     */
    dropfd(fd);
    if ((files[fd].ofile = falloc()) < 0)
        return -1;              /* the machine is out of files: ENFILE */

    if ((o = lseek(fd, 0, SEEK_CUR)) == (off_t) -1) {
        files[fd].noseek = 1;
        setoff(fd, 0);
    } else {
        files[fd].noseek = 0;
        setoff(fd, o);
    }
    return 0;
}

/*
 * The descriptors we were handed rather than opened.
 *
 * Their notional offset was the static zero, so the first read the
 * emulated program did on stdin seeked the CALLER's own file position
 * back to the start - and a "while read x ; do sim ... done < file"
 * loop restarted from line one forever.  We share the open file
 * description with whoever launched us, so the honest thing is to take
 * the position we find and leave it where the guest leaves it: a child
 * that consumes its stdin is supposed to advance it.
 */
void
adoptfds(void)
{
    int fd;

    for (fd = 0; fd <= MAXFILE; fd++) {
        if (fcntl(fd, F_GETFD) == -1)
            continue;                   /* not open */
        adoptfd(fd);
    }
}

#define SPT 15

int
seekfile(int fd)
{
    int trk;
    int sec;
    int blkno;
    int blkoff;
    long pos;
    long new;

    if ((fd < 0) || (fd > MAXFILE)) {
        errno = EBADF;
        return -1;
    }

    if (files[fd].noseek)
        return 0;

    /*
     * The position belongs to the open file rather than to us, so ask
     * for it rather than remembering it.
     */
    pos = getoff(fd);

    if ((files[fd].dt == 'b') && (pos > files[fd].filesize)) {
        errno = ENXIO;
        return -1;
    }

//message("seekfile fd: %d %d\n", fd, pos);
    if ((files[fd].dt != 'b') || 
        (files[fd].major != 2) || 
        ((files[fd].minor & 0x8) == 0)) {
        lseek(fd, pos, SEEK_SET);
        return 0;
    }
    
    blkno = pos / 512;
    blkoff = pos % 512;

    trk = blkno / SPT;
    sec = blkno % SPT;
    sec *= 2;
    if (!(SPT & 1) && sec >= SPT) sec++;    // always false

    sec %= SPT;

    new = (((trk * SPT) + sec) * 512) + blkoff;
    lseek(fd, new, SEEK_SET);
    return 0;
}

/*
 * translate our sim filename into a native filename
 * by prepending the root - we need to be a little smart
 * about this because relative paths need to first have
 * the current working directory prepended
 * this needs to be hella complicated because chroot is privileged - wtf
 */
char *
fname(char *orig)
{
    char *slash;

    /*
     * empty path is . 
     */
    if (strlen(orig) == 0) {
        sprintf(workbuf, "%s/%s", rootdir, curdir);
    } else if (*orig == '/') {
        sprintf(workbuf, "%s/%s", rootdir, orig);
    } else {
        sprintf(workbuf, "%s/%s/%s", rootdir, curdir, orig);
    }
    /*
     * now we get really stupid. we use symlinks on the last component
     * to fake out cdev and bdevs, so only resolve up to that point
     */
    slash = strrchr(workbuf, '/');
    *slash = '\0';
    if (!realpath(workbuf, namebuf))
        strcpy(namebuf, workbuf);
    *slash = '/';
    strcat(namebuf, slash);
    return (namebuf);
}

/*
 * Collapse ".", ".." and "//" in an absolute guest path, lexically.  A
 * path into a mounted filesystem does not exist on the host, so this
 * cannot use realpath; it is pure string work and needs no host round
 * trip.  dst and src may be the same buffer.
 */
void
canonpath(char *dst, const char *src)
{
    char buf[PATH_MAX];
    char *comp[256];
    char *tok;
    int n = 0;
    int i;

    strncpy(buf, src, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = 0;

    for (tok = strtok(buf, "/"); tok; tok = strtok(0, "/")) {
        if (strcmp(tok, ".") == 0)
            continue;
        if (strcmp(tok, "..") == 0) {
            if (n > 0)
                n--;
            continue;
        }
        comp[n++] = tok;
    }
    if (n == 0) {
        strcpy(dst, "/");
        return;
    }
    dst[0] = 0;
    for (i = 0; i < n; i++) {
        strcat(dst, "/");
        strcat(dst, comp[i]);
    }
}

/*
 * Where a guest path lives: midx is a mount table index, or -1 for the
 * host tree.  rest is the path inside the image ("" or "/x/y"); it is only
 * meaningful when midx >= 0.
 */
struct resolved {
    int midx;
    char rest[PATH_MAX];
};

void
resolve(const char *guest, struct resolved *r)
{
    char abs[PATH_MAX];
    size_t len;
    int i;
    int best = -1;
    size_t bestlen = 0;

    if (*guest == '/')
        strncpy(abs, guest, sizeof(abs) - 1);
    else
        snprintf(abs, sizeof(abs), "%s/%s", curdir, guest);
    abs[sizeof(abs) - 1] = 0;
    canonpath(abs, abs);

    for (i = 0; i < NMOUNT; i++) {
        if (!mlist[i].used)
            continue;
        len = strlen(mlist[i].mpath);
        if (strncmp(abs, mlist[i].mpath, len) == 0 &&
            (abs[len] == 0 || abs[len] == '/') && len > bestlen) {
            best = i;
            bestlen = len;
        }
    }

    r->midx = best;
    if (best < 0) {
        strncpy(r->rest, abs, sizeof(r->rest) - 1);
        r->rest[sizeof(r->rest) - 1] = 0;
    } else {
        strncpy(r->rest, abs + bestlen, sizeof(r->rest) - 1);
        r->rest[sizeof(r->rest) - 1] = 0;
        if (r->rest[0] == 0)
            strcpy(r->rest, "/");
    }
}

/*
 * Find a mount by device number.
 */
static int
mfind(int major, int minor)
{
    int i;

    for (i = 0; i < NMOUNT; i++)
        if (mlist[i].used && mlist[i].major == major &&
            mlist[i].minor == minor)
            return i;
    return -1;
}

/*
 * Does a guest path resolve into a mounted filesystem?  The name-taking
 * syscalls that only know about the host tree (creat, link, unlink, ...)
 * use this to refuse rather than touch the wrong backing store.
 */
static int
inmount(const char *path)
{
    struct resolved r;

    resolve(path, &r);
    return r.midx >= 0;
}

/*
 * namei() into a mounted filesystem, re-opening the image in this
 * process.  Returns the inode (or 0), and on success *fsp/*lockfdp are the
 * open handle the caller must close.  Read-only: path lookup never writes.
 */
static int devopen(int maj, int min, int writable, struct super **fsp,
    int *lockfdp);

static struct dsknod *
mnamei(int midx, const char *rest, struct super **fsp, int *lockfdp)
{
    if (devopen(mlist[midx].major, mlist[midx].minor, 0, fsp, lockfdp) < 0)
        return 0;
    return namei(*fsp, rest);
}

/*
 * Open a block device image, recovering its geometry from the minor
 * number the way fslib does - through a symlink whose target is the
 * literal "bdev(maj,min)" string, which devnum() decodes.  The image is
 * <devdir>/bdev(maj,min), itself a symlink to the data, so the pair of
 * links in a scratch directory gives fslib both the name and the file.
 *
 * A writable open takes the image lock first - the same protocol the
 * host tools and hwsim use, so a simulator and a tool never write one
 * image at once.  The lockfd is handed back for the caller to hold.
 */
static int
devopen(int maj, int min, int writable, struct super **fsp, int *lockfdp)
{
    char dir[64];
    char p[PATH_MAX];
    char t[PATH_MAX];

    *lockfdp = -1;
    if (writable) {
        snprintf(t, sizeof(t), "%s/bdev(%d,%d)", devdir, maj, min);
        if ((*lockfdp = acquire_lock(t)) < 0)
            return -1;
    }

    snprintf(dir, sizeof(dir), "/tmp/usimdev-%d", getpid());
    mkdir(dir, 0700);

    /* <dir>/bdev(maj,min) -> the image data */
    snprintf(p, sizeof(p), "%s/bdev(%d,%d)", dir, maj, min);
    unlink(p);
    snprintf(t, sizeof(t), "%s/bdev(%d,%d)", devdir, maj, min);
    if (symlink(t, p) < 0)
        return -1;

    /* <dir>/x -> "bdev(maj,min)", the name devnum() decodes */
    snprintf(p, sizeof(p), "%s/x", dir);
    unlink(p);
    snprintf(t, sizeof(t), "bdev(%d,%d)", maj, min);
    if (symlink(t, p) < 0)
        return -1;

    if (openfsrw(p, fsp, writable) < 0)
        return -1;
    return 0;
}

void
stop_handler()
{
    message("breakpoint signal\n");
    breakpoint = 1;
}

void
pid()
{
    message("%x: ", mypid);
}

unsigned int
get_reloc(unsigned short addr)
{
    return 0;
}

#define	TTY_FD	64

void
usage(char *complaint, char *arg)
{
    int i;

    fprintf(stderr, "%s%s%s", 
        complaint ? complaint : "", 
        arg ? arg : "",
        (arg || complaint) ? "\n" : "");

    fprintf(stderr, "usage: %s [<options>] [program [<program options>]]\n",
        progname);
    fprintf(stderr, "\t-r\trun as root\n");
    fprintf(stderr, "\t-S\tprocess accounting: cycles, disk i/o, memory at exit\n");
    fprintf(stderr, "\t-W\treport writes into the text segment\n"
	    "\t-B\tallow stores between the break and the stack\n");
    fprintf(stderr, "\t-w <addr>[,<addr>]  write watchpoints\n");
    fprintf(stderr, "\t-T\topen a debug terminal window\n");
    fprintf(stderr, "\t-d <root dir>\n");
    fprintf(stderr, "\t-D <device dir>\n");
    fprintf(stderr, "\t-b\t\tstart with breakpoint\n");
    fprintf(stderr, "\t-v <verbosity>\n");
    for (i = 0; vopts[i]; i++) {
        fprintf(stderr, "\t%2x %-8s", 1 << i, vopts[i]);
        if ((i % 4) == 3) fprintf(stderr, "\n");
    }
    if ((i % 4) != 0) fprintf(stderr, "\n");
    fprintf(stderr, "\t-s [<syscall>[=<count>]\n");
    fprintf(stderr, "\t-t <syscall>\n");
    for (i = 0; syscalls[i].name; i++) {
        fprintf(stderr, "\t%2d %-8s", i, syscalls[i].name);
        if ((i % 4) == 3) fprintf(stderr, "\n");
    }
    if ((i % 4) != 0) fprintf(stderr, "\n");
    exit(1);
}

/*
 * trace and stops are similar: when a system call happens that we registered for,
 * we dump and possibly stop.  we stop if the counter goes to zero
 */
extern char sys_stop[NSYS];
extern char sys_trace[NSYS];

void
pverbose()
{
    int i;

    message("verbose %x ", verbose);
    for (i = 0; vopts[i]; i++) {
        if (verbose & (1 << i)) {
            message("%s ", vopts[i]);
        }
    }
    message("\n");
}

int
main(int argc, char **argv)
{
    char *s;
    char **argvec;
    int i;
    int j;
    char *ttyname;
    struct point *p;
    char rpath[100];

    progname = *argv++;
    argc--;

    while (argc) {
        s = *argv;

        /*
         * end of flagged options 
         */
        if (*s++ != '-')
            break;

        argv++;
        argc--;

        /*
         * s is the flagged arg string 
         */
        while (*s) {
            switch (*s++) {
            case 'h':
                usage(0, 0);
                break;
            case 'T':
                debug_terminal = 1;
                break;
            case 'r':
                am_root = 1;
                break;
            case 'S':
                sp_report = 1;
                break;
            case 'B':
                gap_check = 0;
                break;
            case 'W':
                tprot_report = 1;
                break;
            /*
             * -w <addr>[,<addr>...]: arm a write watchpoint without
             * having to be sitting in the monitor.  The monitor's 'w'
             * command has always been able to do this, but a fault
             * that only shows up in a long batch run - the linker
             * scribbling on malloc's arena, say - is not something you
             * can catch by hand.
             */
            case 'w':
                if (!argc--) {
                    usage("watch address not specified\n", 0);
                    break;
                }
                s = *argv++;
                while (*s) {
                    add_watchpoint((unsigned short)strtol(s, &s, 0));
                    if (*s == ',')
                        s++;
                    else
                        break;
                }
                break;
            case 'd':
                if (!argc--) {
                    usage("directory not specified\n", 0);
                }
                rootdir = *argv++;
                break;
            case 'D':
                if (!argc--) {
                    usage("device directory not specified\n", 0);
                }
                devdir = *argv++;
                break;
            case 'v':
                if (!argc--) {
                    usage("verbosity not specified\n", 0);
                }
                verbose = strtol(*argv++, 0, 0);
                break;
            case 's':
                if (!argc--) {
                    usage("stop syscall not specified\n", 0);
                    break;
                }
                s = *argv++;
                while (*s) {
                    i = get_syscall(&s);
                    if (i == -1) {
                        usage("unrecognized system call\n", s);
                        break;
                    }
                    j = 1;
                    if (*s == '=') {
                        s++;
                        j = strtol(s, &s, 10);
                    }
                    sys_stop[i] = j;
                    if (*s != ',') break;
                    s++;
                }
                break;
            case 't':
                if (!argc--) {
                    usage("trace syscall not specified\n", 0);
                    break;
                }
                s = *argv++;
                while (*s) {
                    i = get_syscall(&s);
                    if (i == -1) {
                        usage("unrecognized system call\n", s);
                        break;
                    }
                    sys_trace[i] = 1;
                    if (*s != ',') break;
                    s++;
                }
                break;
            case 'b':
                breakpoint++;
                break;
	    case 'p':
		argc--;
		execprog = *argv++;
		break;
            default:
                usage("unrecognized option :", --s);
                break;
            }
        }
    }
    if (!argc) {
        argc = 1;
        argv = initfile;
    }

    if (!rootdir) {
        rootdir = getenv("MICRONIX_ROOT");
    }

    if (!rootdir) {
        rootdir = DEFROOT;
    }

    /*
     * something of a hack: let's look for our rootdir if there isnt one
     * right here
     */
    for (i = 0; i < 4; i++) {
        rpath[0] = '\0';
        for (j = 0; j < i; j++) {
            strcat(rpath, "../");
        }
        strcat(rpath, rootdir);
        if ((stat(rpath, &sbuf) == 0) && 
            ((sbuf.st_mode & S_IFMT) == S_IFDIR)) {
            rootdir = strdup(rpath);
            break;
        }
    }

    /*
     * make our shared memory segments
     */
    initpids();
    initfiles();
    initinums();
    initmemdev();
    initmnts();

    /*
     * make our rootdir absolute
     */
    if (chdir(rootdir) < 0 || !getcwd(workbuf, sizeof(workbuf)) ||
        !realpath(workbuf, namebuf)) {
        perror("rootdir");
        exit(2);
    }
    rootdir = strdup(namebuf);
    lstat(rootdir, &sbuf);
    rootinode = sbuf.st_ino;
    allocinum(rootinode);

    if (verbose) {
        pverbose();
        message("emulating %s with root %s\n", argv[0], rootdir);
    }

    mypid = getpid();
    procroot(mypid);

    /* before the tty below, so this only sees what we were handed */
    adoptfds();

    /*
     * The guest starts with the three it is given and nothing else,
     * whatever the simulator has open behind them.
     */
    fdmap_init();

    /*
     * The controlling terminal is the console, a character device, so
     * that fstat(stdin) reports a device number - 0x0101, ttyA - the
     * way the real console does.  ps reads that number and only lists
     * the processes on the same terminal.
     */
    for (i = 0; i < 3; i++) {
        if (files[i].ofile >= 0) {
            files[i].dt = 'c';
            files[i].major = 1;
            files[i].minor = 1;
        }
    }

    /*
     * we might be piping the simulator.  let's get an open file for our 
     * debug output and monitor functions.  finally, let's make sure the 
     * file descriptor is out of range of the file descriptors our emulation
     * uses.
     * this is so that we can debug interactive stuff that might be 
     * writing/reading from stdin, and we want all our debug output to go to 
     * a different terminal, one that isn't running a shell.  
     * also, if we specified to open a debug window, let's connect the 
     * emulator's file descriptors to an xterm or something.
     */
    if (debug_terminal) {
        int pipefd[2];
        char *cmd = malloc(100);
        char *args[30];
        char *s;

        char **argp = args;
        *argp++ = "xterm";
        *argp++ = "-T";
        *argp++ = "debug";
        s = getenv("DEBUG_GEOMETRY");
        if (!s) s = "80x80";
        *argp++ = "-geometry";
        *argp++ = strdup(s);
        *argp++ = "-fa";
        *argp++ = "Monospace";
        *argp++ = "-fs";
        s = getenv("DEBUG_FONTSIZE");
        if (!s) s = "12";
        *argp++ = strdup(s);
        *argp++ = "-e";
        *argp++ = "bash";
        *argp++ = "-c";
        *argp++ = cmd;
        *argp++ = (char *) 0;

        if (pipe(pipefd) < 0) {
            perror("pipe");
            exit(2);
        }
        sprintf(cmd,
            "tty > /proc/%d/fd/%d ; while test -d /proc/%d ; do sleep 1 ; done",
            mypid, pipefd[1], mypid);
        if (fork()) {
            ttyname = malloc(100);
            i = read(pipefd[0], ttyname, 100);
            if (i == -1) {
                perror("pipe");
            }
            ttyname[strlen(ttyname) - 1] = 0;
        } else {
            execvp("xterm", args);
        }
    } else {
        ttyname = "/dev/stdin";
        win = 0;
    }
    tty = fopen(ttyname, "r+");
    if (!tty) {
        perror(ttyname);
        exit(errno);
    }
    dup2(fileno(tty), TTY_FD);
    tty = fdopen(TTY_FD, "r+");
    logfd = fileno(tty);
    setvbuf(tty, 0, _IOLBF, 0);
    signal(SIGUSR1, stop_handler);
    /*
     * Interrupt and quit belong to the simulation from the first
     * instruction, not from the first signal() system call.  Without
     * this, a program that never installs a handler - od on a big
     * file - leaves the host default in place, and ^C kills the
     * EMULATOR: raw exit, no accounting, and when the program was
     * run from the simulated shell, the shell's usersim dies with it
     * and the whole session is gone.  The handlers only schedule;
     * the emulate loop consults the program's own disposition and
     * does what the machine would - deliver, drop, or die.
     */
    catchsig(SIGINT, int_handler);
    catchsig(SIGQUIT, quit_handler);
    catchsig(SIGUSR2, tty_wake);

    /*
     * Remember the terminal so the guest cannot leave it raw.  Saved
     * here, once the debug terminal - which also pokes at tty modes -
     * is in place, and restored on every exit path via atexit.
     */
    tty_saved = tcgetattr(0, &orig_tty) == 0;
    atexit(restore_tty);

    if (debug_terminal) {
        makewins(tty);
    }

    mon_init();

	z80_init();

    /*
     * build argvec 
     */
    argvec = malloc((argc + 1) * sizeof(char *));
    for (i = 0; i < argc; i++) {
        argvec[i] = argv[i];
    }
    argvec[i] = 0;

    /*
     * The root process starts with an empty environment.  A child gets
     * one only when its parent passes it through execve; nothing from
     * the host's environment is handed over.
     */
    if (do_exec(fname(argvec[0]), argvec[0], argvec, 0, 1)) {
        return (EXIT_FAILURE);
    }
    procsetcmd(selfgpid(), base_name(argvec[0]));
    free(argvec);

    z80_set_reg16(pc_reg, pop());
    // dumpcpu();
    repfp = fdopen(dup(2), "w");
    if (!repfp)
        repfp = stderr;

    /*
     * The trace goes out through stdio, and stdio is fully buffered
     * when stderr is a file rather than a terminal.  fork() then
     * duplicates whatever is sitting in that buffer, so the child
     * reprints the parent's last lines and an exec or _exit throws
     * the rest away - which is why a redirected trace of anything
     * that forks came out interleaved, short, and with syscall names
     * spliced into each other.  Line buffering is not enough - one
     * traced syscall is several fprintf calls, so a half-built line
     * is still sitting in the buffer when fork copies it.  Unbuffered
     * means nothing is ever held to be duplicated, at the cost of a
     * write per call, which a debugging aid can afford.
     */
    setvbuf(repfp, NULL, _IONBF, 0);
    setvbuf(stderr, NULL, _IONBF, 0);

    emulate();
    return EXIT_SUCCESS;
}

/*
 * signal stuff
 */
unsigned short signalled;
unsigned short signal_handler[16];

void
schedule_signal(unsigned short a)
{
    signalled |= (1 << a);
}

/*
 * tty io signals are done in a fairly lame way - we poll on an alarm
 */
void
alarm_handler(int i)
{
    fd_set rfd;
    struct timeval tv;

    // message("sigalarm!\n");

    tv.tv_usec = 0;
    tv.tv_sec = 0;
    FD_ZERO(&rfd);
    FD_SET(0, &rfd);

    if (select(1, &rfd, 0, 0, &tv)) {
        schedule_signal(7);
    }
}

void
int_handler()
{
    schedule_signal(2);
}

void
quit_handler()
{
    schedule_signal(3);
}

void
bg_handler()
{
    schedule_signal(6);
}

/*
 * jobctl(JOBTTYOUT) sends this to interrupt a read that is asleep in
 * the terminal.  It is not a guest signal: signalled stays clear, so
 * the read's EINTR retry loop sees nothing pending, retries, and finds
 * the input closed (case 3 reads pids->jtty).
 */
void
tty_wake()
{
}

/*
 * the guest's own alarm clock: signal 14, armed by the alarm
 * syscall.  Without this arm of case 48, a guest that set a handler
 * and an alarm got the HOST default when it rang - the emulator
 * died where the guest had planned to be woken.  Note that guest 7
 * (termio) also rides host SIGALRM, through alarm_handler and the
 * itimer; a program using both at once gets whichever was installed
 * last, which no program in the tree does.
 */
void
galarm_handler()
{
    schedule_signal(14);
}

/*
 * what the exit syscall reports, factored so that a signal death
 * reports it too - a run killed at the terminal is exactly the run
 * whose cycle count was being watched.
 */
void
exit_reports(int status, int signalled)
{
    if (sp_report) {
        unsigned int stack_used = sp_initial - sp_lowater;
        unsigned int heap_used = brake - brk0;

        /*
         * One line per process, so a whole build can be read back as a
         * table.  stack and heap are what grew since exec, memory is
         * their sum, and the gap is the hole between the break and the
         * stack's low-water mark - the memory the process never used.
         */
        fprintf(repfp,
            "acct: %s cycles=%llu io:reads=%llu writes=%llu in=%llu "
            "out=%llu mem:stack=%u heap=%u total=%u gap=%d %s=%d\n",
            cyc_name,
            sim_cycles - cyc_base,
            acct_reads, acct_writes, acct_rbytes, acct_wbytes,
            stack_used, heap_used, stack_used + heap_used,
            sp_lowater - brake,
            signalled ? "signal" : "exit", status);
        fflush(repfp);
    }
    if (verbose & V_CYCLE) {
        fprintf(repfp, "cycles: %llu %s\n",
            sim_cycles - cyc_base, cyc_name);
        fflush(repfp);
    }
    if (tprot_report && tprot_hits) {
        fprintf(repfp,
            "text writes: %d (first: addr %04x pc %04x)\n",
            tprot_hits, tprot_addr, tprot_pc);
        fflush(repfp);
    }
}

/*
 * a signal whose disposition is default kills the process, which is
 * this whole program.  Die the way the machine would: release the
 * descriptors, then take the real signal, so a parent's wait() sees
 * a termination status and not an exit code - the simulated shell
 * reads it through case 7 as d=1, e=signal.
 */
void
sig_death(int sig)
{
    int h = hostsig(sig);

    if (verbose & V_SYS) {
        pid();
        message("killed by signal %d\n", sig);
    }
    exit_reports(sig, 1);
    relefds();
    signal(h, SIG_DFL);
    raise(h);
    exit(128 + h);              /* not reached */
}

/*
 * install a handler for a host signal WITHOUT SA_RESTART, so that a
 * blocked read comes back EINTR when it fires.  signal() gives the
 * BSD semantics, and under those the alarm that guards less's
 * screen-size probe could schedule its guest signal all day while
 * the host restarted the read it was supposed to break.
 */
void
catchsig(int hsig, void (*fn)())
{
    struct sigaction sa;

    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = (void (*)(int))fn;
    sa.sa_flags = 0;
    sigaction(hsig, &sa, 0);
}

/*
 * a blocking system call came back EINTR.  v6 semantics: an ignored
 * signal never wakes a sleeper, a caught one aborts the call with
 * EINTR, and default is death.  Returns nonzero if the guest should
 * see the interruption; zero means everything pending was ignored
 * and the call should simply be retried.
 */
int
sig_pending_action()
{
    int i;

    for (i = 0; i < 16; i++) {
        if (!(signalled & (1 << i)))
            continue;
        if (signal_handler[i] == 0)
            sig_death(i);
        if (signal_handler[i] == 1)
            signalled &= ~(1 << i);
    }
    return (signalled != 0);
}

struct itimerval timer;

void
set_itv_usec(int v)
{
    timer.it_value.tv_sec = 0;
    timer.it_value.tv_usec = v;
    timer.it_interval.tv_sec = 0;
    timer.it_interval.tv_usec = v;
}

void
set_alarm()
{
    setitimer(ITIMER_REAL, &timer, 0);
}

struct symbol
{
    char *name;
    unsigned short value;
    char type;
    struct symbol *next;
};
struct symbol *syms;

/*
 * the function tracer asks for a name once per instruction, and the
 * disassembler asks again for every operand it formats.  the usual
 * answer is "nothing lives here", which walking the list can only give
 * after visiting all of it, so the miss - the common case - cost the
 * whole table.  the guest address space is 16 bits, so index it.
 *
 * the list stays authoritative: lookup_sym searches it by name, and two
 * symbols may share an address, which this index cannot represent.
 * add_sym prepends and get_symname returned the first match, so the
 * newest symbol at an address won; overwriting here keeps that.
 */
char *symindex[65536];

char *
get_symname(unsigned short value)
{
    return symindex[value];
}

void
add_sym(char *name, int type, unsigned short value)
{
    struct symbol *s;

    // printf("add_sym %x %x %s\n", type, value, name);
    s = malloc(sizeof(*s));
    s->name = strdup(name);
    s->value = value;
    s->type = type;
    s->next = syms;
    syms = s;
    symindex[value] = s->name;
}

/*
 * an exec replaces the image, and the symbols describe the image.  they
 * used to just accumulate: every program run left its table behind, so
 * a shell got slower the longer it ran, and a trace could still print a
 * name belonging to a program that had already exited.
 */
static void
free_syms()
{
    struct symbol *s;
    struct symbol *next;

    for (s = syms; s; s = next) {
        next = s->next;
        free(s->name);
        free(s);
    }
    syms = 0;
    memset(symindex, 0, sizeof(symindex));
}

unsigned short
lookup_sym(char *name)
{
    struct symbol *s;

    for (s = syms; s; s = s->next) {
        if (strcmp(s->name, name) == 0) {
            return s->value;
        }
    }
    return 0;
}

/*
 * #! execution: read the line, build
 *	[interp, opt?, script, argv[1..]]
 * and run the interpreter through do_exec again.  The kernel hands this
 * to the execscript service module; this is the host model of it.
 */
static int exec_depth;

static int
execscript_user(FILE *file, char *name, char *guest, char **argv,
    char **envp, int report)
{
    char line[128], *p, *q, *interp, *opt;
    char **av;
    int i, n, ac, ret;

    fseek(file, 0, SEEK_SET);
    if (fgets(line, sizeof line, file) == 0) {
        fclose(file);
        return ENOEXEC;
    }
    fclose(file);
    for (p = line; *p && *p != '\n' && *p != '\r'; p++)
        ;
    *p = 0;

    p = line + 2;
    while (*p == ' ' || *p == '\t')
        p++;
    if (*p == 0)
        return ENOEXEC;
    interp = p;
    while (*p && *p != ' ' && *p != '\t')
        p++;
    if (*p)
        *p++ = 0;
    while (*p == ' ' || *p == '\t')
        p++;
    opt = *p ? p : 0;
    if (opt) {
        q = opt + strlen(opt);
        while (q > opt && (q[-1] == ' ' || q[-1] == '\t'))
            q--;
        *q = 0;
        if (*opt == 0)
            opt = 0;
    }

    if (exec_depth >= 4)
        return ENOEXEC;
    for (ac = 0; argv[ac]; ac++)
        ;
    av = malloc((ac + 3 + (opt != 0)) * sizeof(char *));
    if (av == 0)
        return ENOMEM;
    n = 0;
    av[n++] = interp;
    if (opt)
        av[n++] = opt;
    av[n++] = guest;
    for (i = 1; i < ac; i++)
        av[n++] = argv[i];
    av[n] = 0;

    exec_depth++;
    ret = do_exec(fname(interp), interp, av, envp, report);
    exec_depth--;
    free(av);
    return ret;
}

/*
 * this is the exec function - slightly different from the standard unix
 */
static int
do_exec(char *name, char *guest, char **argv, char **envp, int report)
{
    FILE *file;
    struct obj header;
    int i;
    int isobj;
    int nread;
    int ai;
    unsigned short *ao;
    int argc;
    int envc;
    struct fsym {
        unsigned short v;
        unsigned char t;
        char name[15];
    } fsym;
    int symsize;

    if (verbose & V_EXEC) {
        pid();
        message("exec %s\n", name);
    }
    if (execprog && (strcmp(execprog,argv[0]) == 0)) {
	breakpoint = 1;
    }
    /*
     * count our args from the null-terminated list 
     */
    for (argc = 0; argv[argc]; argc++) {
        if (verbose & V_EXEC) {
            message("arg %d = %s\n", argc, argv[argc]);
        }
    }
    envc = 0;
    if (envp) {
        while (envp[envc])
            envc++;
    }

    if ((file = fopen(name, "rb")) == NULL) {
        /*
         * A failed execve is an ordinary, silent answer: the shell
         * walks PATH and expects ENOENT from the entries that miss.
         * Only the program the simulator was started with is worth
         * reporting, since nothing else will explain the exit.
         */
        if (report || (verbose & V_ERROR))
            message("Can't open file %s!\n", name);
        return (errno);
    }
    /*
     * A directory opens here - fopen on a host directory succeeds -
     * but it is not an image.  The kernel's exec says EACCES for a
     * directory (ENOEXEC is for a text file, which the shell runs as
     * a script); say the same instead of loading the directory's
     * bytes as a program, which is an endless loop.
     */
    {
        struct stat st;

        if (fstat(fileno(file), &st) == 0 && S_ISDIR(st.st_mode)) {
            fclose(file);
            return (EACCES);
        }
    }
    fseek(file, 0, SEEK_SET);
    nread = fread(&header, 1, sizeof(header), file);
    if (nread < sizeof(header))
        memset((char *) &header + nread, 0, sizeof(header) - nread);
    isobj = nread == sizeof(header) && header.ident == OBJECT;
    if (nread >= 2 && header.ident == '#' && header.conf == '!')
        return execscript_user(file, name, guest, argv, envp, report);
    if (isobj) {
        unsigned char arch = header.conf & CONF_ARCH;

#ifdef Z280
        if (arch != CONF_ARCH_Z80 && arch != CONF_ARCH_Z280) {
            fclose(file);
            return ENOEXEC;
        }
#else
        if (arch != CONF_ARCH_Z80) {
            fclose(file);
            return ENOEXEC;
        }
#endif
    }
    if (!isobj) {
        fseek(file, 0, SEEK_END);
        header.text = ftell(file);
        header.textoff = 0x100;
        header.dataoff = header.textoff + header.text;
        header.data = 0;
        header.bss = 0;
        header.heap = 0;
        header.table = 0;
        fseek(file, 0, SEEK_SET);
    }

    if (verbose & V_EXEC) {
        message(
            "exec header: magic: %x conf: %x symsize: %d text: %d data: %d bss: %d heap: %d textoff: %x dataoff: %x\n",
            header.ident, header.conf, header.table, header.text, header.data,
            header.bss, header.heap, header.textoff, header.dataoff);
    }

    /* reset all signal handlers */
    set_itv_usec(0);
    set_alarm();

    /*
     * exec's arrangement, which is v6's: a caught signal resets to
     * default, an IGNORED one stays ignored - the kernel keeps the
     * odd values.  This reset everything, so a shell that ignored
     * interrupt handed every child a ^C target.  And interrupt and
     * quit stay with our handlers regardless: the disposition lives
     * in signal_handler[], and the emulate loop is what acts on it.
     */
    for (i = 0; i < 16; i++) {
        if (signal_handler[i] == 1)
            continue;
        signal_handler[i] = 0;
        signal(i, SIG_DFL);
    }
    catchsig(SIGINT, int_handler);
    catchsig(SIGQUIT, quit_handler);
    catchsig(SIGUSR2, tty_wake);

    /*
     * the new image gets its own accounting: the counters below belong
     * to the program that is being replaced, and leaving them alone
     * blames the next program for the last one's writes.
     */
    tprot_hi = 0;               /* disarmed while the image is loaded */
    tprot_hits = 0;
    tprot_addr = tprot_pc = 0;
    sp_lowater = 0xffff;
    sp_initial = 0;
    sp_overflow = 0;
    gap_armed = 0;              /* the loader is about to write the image */
    gap_hits = 0;
    cyc_base = sim_cycles;      /* the new image starts owing nothing */
    acct_reads = acct_writes = acct_rbytes = acct_wbytes = 0;
    /*
     * the name alone does not say which file this instance worked on,
     * and "c1 cost 666 million cycles" is not actionable without it.
     * keep the arguments too, up to what the buffer holds.
     */
    {
        int ci, cl;

        strncpy(cyc_name, guest, sizeof(cyc_name) - 1);
        cyc_name[sizeof(cyc_name) - 1] = 0;
        cl = strlen(cyc_name);
        for (ci = 1; argv[ci]; ci++) {
            int need = strlen(argv[ci]) + 1;

            if (cl + need >= sizeof(cyc_name))
                break;
            cyc_name[cl++] = ' ';
            strcpy(cyc_name + cl, argv[ci]);
            cl += need - 1;
        }
    }
    free_syms();

    for (i = 0; i < 65536; i++) {
        put_byte(i, 0);
    }

    if (fread(iobuf, 1, header.text, file) != header.text) {
        message("Can't read text from %s!\n", name);
        fclose(file);
        return ENOEXEC;
    }
    copyout(iobuf, header.textoff, header.text);
    if (fread(iobuf, 1, header.data, file) != header.data) {
        message("Can't read data from %s!\n", name);
        fclose(file);
        return ENOEXEC;
    }
    copyout(iobuf, header.dataoff, header.data);

    /*
     * A final executable folds bss into data - the linker emits the zero
     * bytes, so the header carries bss: 0 and the zeros arrive with the
     * data above.  A relocatable object (-r) still has a real bss
     * segment, and crt0 no longer clears it (it relies on the fold), so
     * a non-zero bss has to be cleared here.  The whole 64k was zeroed
     * just above, but say what is happening rather than depend on it.
     */
    if (header.bss)
        memset(memory + header.dataoff + header.data, 0, header.bss);

    if (header.table) {
        if ((header.conf & CONF_SYMASK) == (CONF_9 & CONF_SYMASK)) {
            symsize = 12;
        } else {
            symsize = 18;
        }
        if (verbose & V_EXEC) {
            printf("got %d symbols\n", (int)(header.table / symsize));
        }
        for (i = 0; i < header.table / symsize; i++) {
            if (fread(&fsym, 1, symsize, file) != symsize)
                break;
            add_sym(fsym.name, fsym.t, fsym.v);
        }
    }
    fclose(file);

    z80_set_reg16(sp_reg, STACKTOP);
    put_byte(8, 0x76);

    z80_set_reg16(pc_reg, header.textoff);

    brake = header.dataoff + header.data + header.bss + header.heap;
    /*
     * the break is the highest loaded address, not just the end of the
     * data: upm's layout is backwards, text above data, so the text end
     * is the top.  This is what the kernel's exec()/fit() does - the
     * break is max(dataoff+data+bss, textoff+text) - and a break below
     * the text is why the gap check was complaining about every write
     * to a global in the text segment.
     */
    if (header.textoff + header.text > brake)
        brake = header.textoff + header.text;
    brk0 = brake;               /* the heap starts here, for the -S report */

    /*
     * image is in place: note where its text is.  a raw image has no
     * header to say where text stops and data starts, so the whole
     * file arrives as "text" and there is nothing to watch.
     */
    if (isobj) {
        tprot_lo = header.textoff;
        tprot_hi = header.textoff + header.text;
    } else {
        tprot_lo = tprot_hi = 0;
    }

    ao = malloc((argc + envc) * sizeof(*ao));

    /*
     * now, copy the args to argv and the stack.  The environment
     * strings follow the argument strings in memory, which is the
     * order the kernel's getargs() copies them in; because the stack
     * is filled downward, the environment goes on first, from its
     * last string back to its first.
     */
    for (i = 0; i < envc; i++) {
        int j;
        char *s;

        ai = envc - (i + 1);
        ao[argc + ai] = z80_get_reg16(sp_reg) - (strlen(envp[ai]) + 1);
        z80_set_reg16(sp_reg, ao[argc + ai]);
        s = envp[ai];
        j = ao[argc + ai];
        while (1) {
            put_byte(j, *s);
            if (!*s) break;
            s++;
            j++;
        }
    }
    for (i = 0; i < argc; i++) {
        int j;
        char *s;

        ai = argc - (i + 1);
        ao[ai] = z80_get_reg16(sp_reg) - (strlen(argv[ai]) + 1);
        z80_set_reg16(sp_reg, ao[ai]);
        // printf("copyout %s to %04x\n", argv[ai], ao[ai]);
        s = argv[ai];
        j = ao[ai];
        while (1) {
            put_byte(j, *s);
            if (!*s) break;
            s++;
            j++;
        }
    }
    /*
     * NULL-terminate argv, then lay down envp after it.  The kernel's
     * stack is
     *
     *	argc, argv[0..], 0, envp[0..], 0
     *
     * and crt0 finds envp at argv + 2*argc + 2.  The zero here used to
     * be 0xffff once, which the exec syscall counted as a live
     * argument; it is a real null now.
     */
    push(0);                    /* envp terminator */
    for (i = 0; i < envc; i++) {
        push(ao[argc + envc - (i + 1)]);
    }
    push(0);                    /* argv terminator */
    for (i = 0; i < argc; i++) {
        push(ao[argc - (i + 1)]);
    }
    push(argc);
    push(header.textoff);
    free(ao);
    gap_armed = 1;              /* the image is in; the guest runs now */
    /*
     * A tracer that asked to stop on exec gets control at the new
     * image's entry, before crt0 calls main.
     */
    if (trace_exec[0]) {
        trace_exec[0] = 0;
        trace_stopped[0] = 1;
        kill(getpid(), SIGSTOP);
    }
    /*
     * if (verbose & V_DATA) dumpmem(&get_byte,
     * cp->state.registers.word[Z80_SP], 256); 
     */
    return 0;
}

char
getsim(long addr)
{
    return *(unsigned char *) addr;
}

void
carry_set()
{
    unsigned char f;

    f = z80_get_reg8(f_reg);
    f |= 1;
    z80_set_reg8(f_reg, f);
}

void
carry_clear()
{
    unsigned char f;

    f = z80_get_reg8(f_reg);
    f &= 0xfe;
    z80_set_reg8(f_reg, f);
}

struct cpm_syscall {
    int type; 
    char *name;
} cpmcalls[] = {
    0, "RESET",    // 0
    0, "CONIN",    // 1
    0, "CONOUT",   // 2
    0, "RDR",      // 3
    0, "PUNCH",    // 4
    0, "LIST",     // 5
    0, "CONIO",    // 6
    0, "GETIOBYTE",// 7
    0, "SETIOBYTE",// 8
    0, "OUTSTR",   // 9
    0, "CONREAD",  // 10
    0, "CONSTAT",  // 11
    0, "BDOSVER",  // 12
    0, "DSKRESET", // 13
    0, "SELECT",   // 14
    1, "OPENF",    // 15
    0, "CLOSEF",   // 16
    0, "SFIRST",   // 17
    0, "SNEXT",    // 18
    1, "DELETE",   // 19
    1, "FREAD",    // 20
    1, "FWRITE",   // 21
    1, "FMAKE",    // 22
    0, "RENAME",   // 23
    0, "LOGVEC",   // 24
    0, "GETDRV",   // 25
    0, "SETDMA",   // 26
    0, "ALLVEC",   // 27
    0, "SETRO",    // 28
    0, "GETRO",    // 29
    0, "SETATTR",  // 30
    0, "GETDPB",   // 31
    0, "USER",     // 32
    0, "RREAD",    // 33
    1, "RWRITE",   // 34
    0, "FSIZE",    // 35
    1, "RSEEK",    // 36
    0, "DRESET",   // 37
    0, "DLOCK",    // 38
    0, "DUNLOCK",  // 39
    1, "RWRITEZ",  // 40
    0
};

void
cpmsys()
{
    unsigned char C_reg;
    unsigned short DE_reg;
    char vbuf[200];
    unsigned short from;
    struct cpm_syscall *cs = 0;
    int i;
    char *s;
    char c;

    from = dis_word(z80_get_reg16(sp_reg)) - 3;
    C_reg = z80_get_reg8(c_reg);
    DE_reg = z80_get_reg16(de_reg);

    message("cp/m system call from %x - ", from);

    vbuf[0] = '\0';

    if (C_reg <= (sizeof(cpmcalls) / sizeof(cpmcalls[0]))) {
        cs = &cpmcalls[C_reg];
    }

    s = vbuf;
    if (cs) {
        s += sprintf(vbuf, "call: %s arg: %x ", cs->name, DE_reg);
        if (cs->type == 1) {
            s += sprintf(s, "fcb: %c:", dis_byte(DE_reg) + '@');
            for (i = 1; i < 9; i++) {
                c = dis_byte(DE_reg + i);
                if (c != ' ') *s++ = c;
            }
            *s++='.';
            for (i = 9; i < 12; i++) {
                c = dis_byte(DE_reg + i);
                if (c != ' ') *s++ = c;
            }
        }
        strcpy(s, "\n");
    } else {
        sprintf(vbuf, "call: %d arg: %x\n", C_reg, DE_reg);
    }
    message(vbuf);
    dumpcpu();
    /*
     * Trace only - do not pop the return address.  That was the sim's
     * own BDOS emulation, and it intercepts the guest's CALL 0x0005
     * before the jump to entry it has parked there runs, so a guest
     * that emulates CP/M itself - upm - never sees the call and its
     * programs' output never appears.
     */
}

strdump(int p)
{
#define XBUF 10
    char xbuf[XBUF];
    unsigned char c;
    int i;

    for (i = 0; i < XBUF - 1; i++) {
        xbuf[i + 1] = '\0';
        c = dis_byte(p + i);
        xbuf[i] = c;
        if ((c < ' ') || (c > 0x7e)) xbuf[i] = '.';
        if (!c) break;
    }
    message("%s ", xbuf);
}

static void
funcdump(char *s)
{
#define ADUMP   4

    unsigned short a[ADUMP];
    unsigned short sp;
    int i;

    if ((verbose & V_FUNC0) && (s[0] == 'c' && s[1] == '.')) 
        return;

    sp = z80_get_reg16(sp_reg);
    for (i = 0; i < ADUMP; i++) {
        a[i] = dis_word(sp + (i * 2));
    }
    message("%s(", s);
    for (i = 1; i < ADUMP; i++) {
        message("%04x", a[i]);
        if (i < (ADUMP - 1)) message(",");
    }
    message(") ");
    for (i = 1; i < ADUMP; i++) {
        strdump(a[i]);
        if (i < (ADUMP - 1)) message(" ");
    }
    message("\n");
}

/*
 * Deliver one pending guest signal, if any.
 *
 * The guest's own disposition decides: a handler address is entered
 * with the pc pushed, 1 drops the signal, 0 is default death.  0 and
 * 1 are the two values that mean themselves.  This is called after
 * every z80_run() and again after a system call, so that a call which
 * slept until a signal arrived - pause, or a read cut short by EINTR -
 * leaves the handler running before the instruction after the trap.
 */
static void
deliver_signal(int i)
{
    if (signal_handler[i] > 1) {
        if (verbose & V_SYS) {
            message("invoking signal %d %x\n", i, signal_handler[i]);
        }
        push(z80_get_reg16(pc_reg));
        z80_set_reg16(pc_reg, signal_handler[i]);
        /*
         * Delivery resets the disposition to default, as sig() in
         * sys/sig.c does; SIGTINT is the one that stays installed.
         * The Bourne shell's fault() reinstalls itself for exactly
         * this reason.
         */
        if (i != 7)
            signal_handler[i] = 0;
    } else if (signal_handler[i] == 1) {
        if (verbose & V_SYS) {
            message("ignoring signal %d\n", i);
        }
    } else {
        sig_death(i);
    }
}

static void
deliver_signals()
{
    int i;

    if (!signalled)
        return;
    for (i = 0; i < 16; i++) {
        if ((1 << i) & signalled) {
            break;
        }
    }
    signalled &= ~(1 << i);
    deliver_signal(i);
}

/*
 * If a tracer asked for a step, stop the host process after the next
 * guest instruction.  The flag lives in the shared memdev, so the
 * tracer can find the target's slot without a kernel.
 */
static void
tracecheck()
{
    if (!trace_step[0])
        return;
    trace_step[0] = 0;
    trace_stopped[0] = 1;
    kill(getpid(), SIGSTOP);
}

/*
 * System-call tracing, the usersim model of the kernel's TRACESYS:
 * the target stops itself at the entry of a call, before it runs.  The
 * flag is per process slot, unlike trace_step, because the tracing
 * program is a guest too and makes syscalls of its own while the
 * target's flag is set; a single global would make the tracer stop
 * itself.
 */
static int
syscalltrace()
{
    if (trace_slot < 0)
        trace_slot = procslot(selfgpid());
    return trace_slot >= 0 && trace_syscall[trace_slot];
}

static void
syscallstop(why)
    int why;
{
    if (trace_slot < 0)
        trace_slot = procslot(selfgpid());
    if (trace_slot < 0)
        return;
    trace_sysstop[trace_slot] = why;
    trace_event[trace_slot] = 1;
    trace_stopped[0] = 1;
    kill(getpid(), SIGSTOP);
}

/*
 * this is the actual micronix emulator that emulates all the system calls
 * of micronix. initially, it starts with exec of the named file, and then 
 * jumps to the emulation
 */
static void
emulate()
{
    int i;
    unsigned short pc;
    char *s;

#ifdef __linux__
    prctl(PR_SET_PTRACER, PR_SET_PTRACER_ANY);
#endif
    do {
        pc = z80_get_reg16(pc_reg);

        if (watchpoint_hit()) {
            breakpoint = 1;
        }
        if (breakpoint_at(pc)) {
            pid();
            message("break at %04x\n", pc);
            dumpcpu();
            breakpoint = 1;
        }
        /* cp/m system call */
        if (pc == 0x0005) {
            pid();
            cpmsys();
            breakpoint = 1;
        }
        if (breakpoint == 1) {
            breakpoint = monitor();
        }
        if ((verbose & V_INST) || (breakpoint > 1)) {
            if (breakpoint) breakpoint--;
            pid();
            dumpcpu();
        }

        if (verbose & V_FUNC) {
            s = get_symname(pc);
            if (s) {
                funcdump(s);
            }
        }

        /*
         * Keep the cpu as it was before the instruction.  A store
         * into the hole drops that byte and sets memfault; putting
         * the state back lets the instruction be retried after the
         * handler has grown the break.
         */
        if (gap_check && gap_armed && brake)
            inst_start = z80;
        memfault = 0;
        cpu_store = 1;
        z80_run();
        cpu_store = 0;
        if (memfault) {
            memfault = 0;
            z80 = inst_start;
            /*
             * MEMF is the guest's signal 11.  This is grow(): a
             * default disposition is delivered as a death, an
             * ignored one is dropped by send() and the retried
             * store faults again, and a handler is entered with
             * the faulting pc on the stack.
             */
            if (signal_handler[11] > 1) {
                deliver_signal(11);
            } else if (signal_handler[11] == 0) {
                sig_death(11);
            }
            continue;
        }

        {
            unsigned short xsp = z80_get_reg16(sp_reg);
            if (!sp_initial)
                sp_initial = xsp;
            if (xsp && xsp < sp_lowater)
                sp_lowater = xsp;
            /*
             * this is what a stack overflow actually looks like: the
             * stack has come down past the break and is standing on
             * the heap.  the text is a long way further down still.
             */
            if (xsp && brake && xsp < brake && !sp_overflow) {
                sp_overflow = 1;
                message("stack overflow: sp %04x below break %04x at pc %04x\n",
                    xsp, brake, z80_get_reg16(pc_reg));
            }
        }
        deliver_signals();
        if (z80_get_reg8(status_reg) & S_HLTA) {
            SystemCall();
            deliver_signals();
        }
        tracecheck();
    } while (1);
}

/*
 * we have to be very shady about directories, since the v6 directory is directly read, and
 * the abstract read directory stuff is far in the future.  so what we do when we open a
 * directory, we translate the entire directory into V6 form and keep the buffer around
 * until the directory is closed.
 */
struct dirfd
{
    DIR *dp;
    int fd;
    unsigned char *buffer;
    int bufsize;
    int offset;
    struct dirfd *next;
    int end;
} *opendirs;

/*
 * A micronix pid is a signed sixteen bit quantity, so the only values
 * we are allowed to hand the guest are 2 through 32767.  0 and 1 are
 * not ours to give out, and anything with the top bit set comes back
 * to the guest as a negative number - which every caller of fork
 * reads as a failure.
 */
#define MINPID  2
#define MAXPID  32767
#define NPIDS   (MAXPID + 1)    /* linuxpid[] is indexed BY micronix pid */

/*
 * The jobctl() operation bits, from micronix/include/sys/sys.h.  The
 * kernel is not linked in here, so they are spelled out rather than
 * included; they are the syscall's interface and must not drift.
 */
#define JOBSTOP   01
#define JOBCONT   02
#define JOBTTYOUT 04
#define JOBTTYIN  010

/*
 * The guest's ENOTEMPTY (include/errno.h) is 33; the host's is 39.
 * rmdir is the only call that can return it.
 */
#define MNIX_ENOTEMPTY 33

/*
 * pids are longer in linux, so we need to manage them too in shared memory.
 *
 * This is a registry, not a counter: linuxpid[] is indexed by the pid
 * we gave the guest and holds the linux pid it stands for, 0 meaning
 * the slot is free.  next is only a hint of where to start looking,
 * so pids get reused lazily rather than immediately - a guest that
 * holds a stale pid is much likelier to get ESRCH than somebody
 * else's process.
 */
struct pids {
    pthread_mutex_t mutex;
    int linuxpid[NPIDS];
    /*
     * The kernel's JOBTTYOUT bit, shared by all the host processes
     * that make up the simulation.  jobctl() is called on someone
     * else's pid, so the bit cannot live in the caller.
     */
    unsigned char jtty[NPIDS];
    unsigned short next;
} *pids;

void
initpids()
{
    pthread_mutexattr_t attr;

    pids = (struct pids *)mmap((void *)NULL, sizeof(struct pids), PROT_READ|PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, 0, 0);
    if (pids == (struct pids *)-1) {
        perror("initpids");
        exit(2);
    }
    /*
     * The table is shared with every forked process, so the lock has
     * to be shared too.  A default mutex here is a per-process lock in
     * shared memory: the parent and children disagree about who owns
     * it, and glibc's owner assertion fires under load.
     */
    pthread_mutexattr_init(&attr);
    pthread_mutexattr_setpshared(&attr, PTHREAD_PROCESS_SHARED);
    pthread_mutex_init(&pids->mutex, &attr);
    pthread_mutexattr_destroy(&attr);
    pids->next = MINPID;
}

/*
 * allocate a pid and register it.
 * that means we need to make sure there are no duplicates.
 */
allocpid(int lpid)
{
    int p;
    int i;

    /*
     * A failed fork or wait arrives here as -1.  Registering it would
     * put a sentinel in the table that a later -1 would then "find",
     * so it never gets in.
     */
    if (lpid <= 0)
        return -1;

    pthread_mutex_lock(&pids->mutex);

    /* the same linux process always keeps the same micronix pid */
    for (p = MINPID; p <= MAXPID; p++) {
        if (pids->linuxpid[p] == lpid) {
            pthread_mutex_unlock(&pids->mutex);
            return p;
        }
    }

    /*
     * Take the next free slot, starting from the hint and wrapping.
     * The old code just incremented a counter, which ran off the end
     * of the table after enough forks - and long before that it
     * started handing out values above 32767, which the guest read as
     * a failed fork.
     */
    p = pids->next;
    for (i = 0; i < NPIDS - MINPID; i++) {
        if (p > MAXPID)
            p = MINPID;
        if (pids->linuxpid[p] == 0) {
            pids->linuxpid[p] = lpid;
            pids->jtty[p] = 0;
            pids->next = (p == MAXPID) ? MINPID : p + 1;
            pthread_mutex_unlock(&pids->mutex);
            return p;
        }
        p++;
    }

    /* every pid is in use - the guest gets a failure, not a bad pid */
    pthread_mutex_unlock(&pids->mutex);
    return -1;
}

/*
 * The other direction: what linux process is the guest talking about?
 *
 * allocpid goes from a linux pid to the number we told the guest;
 * kill arrives holding that number and needs the linux one back.  The
 * table is indexed by it, so this is a lookup rather than a search.
 * 0 in the slot means nobody, which is ESRCH.
 */
int
hostpid(int gpid)
{
    int lpid;

    if ((gpid < MINPID) || (gpid > MAXPID))
        return -1;
    pthread_mutex_lock(&pids->mutex);
    lpid = pids->linuxpid[gpid];
    pthread_mutex_unlock(&pids->mutex);
    return lpid ? lpid : -1;
}

/*
 * Has this host process exited but not yet been reaped?
 *
 * micronix's kill(pid, 0) asks whether the process is ALIVE, and a
 * zombie is not - exit() clears the bit.  The host still counts the
 * unreaped child alive, so read the state the host keeps for it.
 * Nothing is reaped here: the guest's wait() still has to collect it.
 */
static int
hostexited(int lpid)
{
    char b[256], *q;
    int f, n;

    sprintf(b, "/proc/%d/stat", lpid);
    if ((f = open(b, O_RDONLY)) < 0)
        return 1;               /* the entry itself is gone */
    n = read(f, b, sizeof(b) - 1);
    close(f);
    if (n <= 0)
        return 1;
    b[n] = 0;
    q = strrchr(b, ')');
    return (q != 0 && q[2] == 'Z');
}

/*
 * The guest's signal numbers are its own - see signame[] in
 * mnix_sys.c - and mean nothing to the host until they are mapped.
 * The four the simulator already knew about are mapped the way
 * case 48 maps them, so that a handler installed for one is raised by
 * the same one.
 */
int
hostsig(int gsig)
{
    switch (gsig) {
    case 0:  return 0;          /* the existence probe */
    case 1:  return SIGHUP;
    case 2:  return SIGINT;
    case 3:  return SIGQUIT;
    case 4:  return SIGILL;
    case 5:  return SIGTRAP;
    case 6:  return SIGTSTP;    /* "bg" */
    case 7:  return SIGALRM;    /* "termio", as case 48 has it */
    case 8:  return SIGFPE;
    case 9:  return SIGKILL;
    case 10: return SIGBUS;
    case 11: return SIGSEGV;
    case 12: return SIGSYS;     /* "sysarg" */
    case 13: return SIGPIPE;
    case 14: return SIGALRM;
    case 15: return SIGTERM;
    }
    return -1;
}

/*
 * Decode a signal trampoline.
 *
 * signal() in libu never hands the kernel a handler.  It hands over
 * the address of a trampoline in _jtab, one per signal, and keeps the
 * real handler in _stab - so the address in the trace is at a fixed
 * offset in every program and says nothing whatever about what was
 * installed.  The current libu trampoline is
 *
 *      push hl                 e5
 *      push de                 d5
 *      ld   de,(_stab+2n)      ed 5b nn nn
 *      ld   hl,n               21 nn 00
 *      jp   sigcall            c3 nn nn / 18 dd
 *
 * and the Whitesmiths original was
 *
 *      push hl                 e5
 *      ld   hl,(_stab+2n)      2a nn nn
 *      jr   sigcall            18 dd
 *
 * Both are recognized.  The operand of the load is the _stab slot,
 * and the word in the slot is the handler.  Reading it out of the
 * guest rather than working it out from symbols means this still
 * reports on a stripped image, and means it reports what is actually
 * there - which is the whole point of looking.
 *
 * Returns the slot address and the handler, or 0 if the bytes are not
 * a trampoline.
 */
static int
sigtramp(unsigned short addr, unsigned short *slotp, unsigned short *funcp)
{
    if (get_byte(addr) != 0xe5)         /* push hl */
        return 0;
    if (get_byte(addr + 1) == 0xd5
        && get_byte(addr + 2) == 0xed
        && get_byte(addr + 3) == 0x5b) {  /* ld de,(nn) */
        *slotp = get_word(addr + 4);
        *funcp = get_word(*slotp);
        return 1;
    }
    if (get_byte(addr + 1) == 0x2a      /* ld hl,(nn) */
        && get_byte(addr + 4) == 0x18) { /* jr sigcall */
        *slotp = get_word(addr + 2);
        *funcp = get_word(*slotp);
        return 1;
    }
    return 0;
}

/*
 * Say what a signal() argument means, on the end of the traced call.
 *
 * 0 and 1 are themselves - the kernel reads them as terminate and
 * ignore and no trampoline is involved.  Anything else should be a
 * trampoline, and the slot it loads from tells us which signal it
 * belongs to.
 *
 * Both tables are indexed by sig-1, not by sig: there is no signal 0
 * - sys/sig.c rejects it - so fifteen signals get fifteen
 * trampolines, and signal.c stores at stab[sig-1] and hands over
 * &jtab[sig-1].  The whitesmiths original computes the same thing
 * the same way.  If the index does not match the signal being
 * registered the program has handed over the wrong trampoline, and
 * the trace says so rather than printing a number that looks fine.
 */
static void
sigannotate(unsigned short sig, unsigned short func)
{
    unsigned short slot;
    unsigned short handler;
    unsigned short stab;
    unsigned short jtab;
    char *name;
    int n = -1;

    if (func == 0) {
        message("[terminate] ");
        return;
    }
    if (func == 1) {
        message("[ignore] ");
        return;
    }
    if (!sigtramp(func, &slot, &handler)) {
        message("[not a trampoline] ");
        return;
    }

    /*
     * Either symbol gives the index; _stab is the direct one, and
     * _jtab covers the case where only the text symbol survived.
     */
    if ((stab = lookup_sym("_stab")) != 0) {
        n = (slot - stab) / 2;
    } else if ((jtab = lookup_sym("_jtab")) != 0) {
        n = (func - jtab) / 6;
    }

    message("[");
    if (n >= 0) {
        message("jtab[%d]%s ", n, (n == sig - 1) ? "" : " MISMATCH");
    }
    message("stab@%04x = %04x", slot, handler);
    if ((name = get_symname(handler))) {
        message(" %s", name);
    }
    message("] ");
}

/*
 * Give a pid back.  A reaped child no longer exists, so its slot is
 * free; without this the registry fills up and never drains.
 */
void
freepid(int lpid)
{
    int p;

    if (lpid <= 0)
        return;

    pthread_mutex_lock(&pids->mutex);
    for (p = MINPID; p <= MAXPID; p++) {
        if (pids->linuxpid[p] == lpid) {
            pids->linuxpid[p] = 0;
            pids->jtty[p] = 0;
            break;
        }
    }
    pthread_mutex_unlock(&pids->mutex);
}
 
/*
 * inumbers are different size, and we need to map between them
 */
struct inums {
    pthread_mutex_t mutex;
    int inumber[65536];
    int hiwat;
} *inums;

void
initinums()
{
    pthread_mutexattr_t attr;

    inums = (struct inums *)mmap((void *)NULL, sizeof(struct inums), PROT_READ|PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, 0, 0);
    if (inums == (struct inums *)-1) {
        perror("initinums");
        exit(2);
    }
    pthread_mutexattr_init(&attr);
    pthread_mutexattr_setpshared(&attr, PTHREAD_PROCESS_SHARED);
    pthread_mutex_init(&inums->mutex, &attr);
    pthread_mutexattr_destroy(&attr);
    inums->hiwat = 2;
}

/*
 * allocate an inumber and register it.
 * that means we need to make sure there are no duplicates.
 */
allocinum(int ui)
{
    int i;

    pthread_mutex_lock(&inums->mutex);
    for (i = 0; i < inums->hiwat; i++) {
        if (inums->inumber[i] == ui) {
            pthread_mutex_unlock(&inums->mutex);
            return i;
        }
    }
    i = inums->hiwat++;
    inums->inumber[i] = ui;
    pthread_mutex_unlock(&inums->mutex);
//    printf("allocinum %d -> %d\n", ui, i);
    return i;
}

/*
 * The fake /dev/mem.
 *
 * ps reads the kernel's process table straight out of physical memory:
 * a two-byte pointer at 0x1003 names the table, and each slot in it is
 * a struct proc, the layout of the tree's own include/sys/proc.h,
 * which is what the ps in cmd/ps was compiled against.  The stride is
 * published at PROCSIZE_ADDR, as the kernel publishes its own, so
 * the readers walk the table by what is there rather than by what
 * they were built with.  We build that image in a shared segment so
 * every simulated process, the root and all its forked children
 * alike, updates the one copy - the same way the pid registry and the
 * file table are shared.
 *
 * The image is the whole 64K address space because that is what ps
 * seeks, and the bookkeeping rides in the same mapping: which guest
 * pid holds each slot, whose child it is, and the command name exec
 * put there.  The table is rendered out of that on every change.
 */
#define MEMSZ       65536           /* the Z80 address space ps seeks */
#define PTAB        0x2000          /* where the process table lives */
#define TTY         0x2a00          /* the one tty struct we hand ps */
#define NPROCSL     20              /* NPROC, as ps and the kernel read it */
#define PROCSTRIDE  127             /* sizeof(struct proc), the fake table's */
#define PROCSIZE_ADDR 0x3ec       /* where the kernel publishes it */

/* mode bits, as ps tests them */
#define P_ALLOC     0001
#define P_ALIVE     0002
#define P_AWAKE     0004
#define P_LOADED    0010

/*
 * Field offsets within struct proc, as ps reads them.  These are
 * include/sys/proc.h's own offsets for the fields ps and init use;
 * PROCSTRIDE below is the whole entry.  A field appended past
 * P_CSTIME changes the stride and nothing here; a field inserted
 * before one of these moves the offsets too.
 */
#define P_ARGS      0
#define P_MODE      14
#define P_UID       15
#define P_EVENT     16
#define P_PARENT    24
#define P_TTY       26
#define P_NICE      98
#define P_PRI       99
#define P_PID       104             /* int, two bytes */
#define P_UTIME     106             /* four longs, the proc table's tail */
#define P_STIME     110
#define P_CUTIME    114
#define P_CSTIME    118

struct memdev {
    pthread_mutex_t mutex;
    unsigned char mem[MEMSZ];
    unsigned short slotpid[NPROCSL];    /* guest pid in the slot, 0 is free */
    unsigned short parent[NPROCSL];     /* parent slot, 0xffff for none */
    char cmd[NPROCSL][8];               /* command name exec put there */
    unsigned long utime[NPROCSL];       /* the times rendered in each slot */
    unsigned long cutime[NPROCSL];
    unsigned short nextslot;            /* where to start looking */
} *memdev;

/*
 * Would a /dev/mem transfer starting at pos reach the CPU board's
 * hardware?  The kernel serves the board's first page as two 1K blocks
 * of memory, RAM at 0x000 and EPROM at 0x800; the rest of the page is
 * the front panel, task and mask registers, the map RAM, the FPU and
 * the unmapped top.  A transfer must end by the top of the block it
 * starts in, and a start in a hardware block is already past it; the
 * kernel then reads zeroes and drops writes, and both report the whole
 * count with no error.  Answer the same way here so a program probing
 * memory sees one behavior on the simulator and the machine.
 */
int
memhw(long pos, int count)
{
    long end;

    if (pos < 0 || pos >= 0x1000 || count <= 0)
        return (0);
    end = pos + count;                  /* exclusive end of the transfer */
    return (end > ((pos & 0x800) + 0x400));
}

/*
 * write a 16-bit value into the fake memory image
 */
void
put16(unsigned char *m, unsigned short v)
{
    m[0] = v & 0xff;
    m[1] = (v >> 8) & 0xff;
}

/*
 * put_long() below goes through put_byte and so writes the guest's own
 * memory - a system call's result.  This writes the fake /dev/mem
 * image instead, where ps and init read the process table.
 */
void
put32mem(unsigned short addr, unsigned long value)
{
    put16(&memdev->mem[addr], (value >> 16) & 0xffff);
    put16(&memdev->mem[addr + 2], value & 0xffff);
}

void
initmemdev()
{
    pthread_mutexattr_t attr;
    int i;

    memdev = (struct memdev *)mmap((void *)NULL, sizeof(struct memdev),
        PROT_READ|PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, 0, 0);
    if (memdev == (struct memdev *)-1) {
        perror("initmemdev");
        exit(2);
    }
    shared_cycles = (unsigned long long *)mmap((void *)NULL,
        sizeof(unsigned long long), PROT_READ|PROT_WRITE,
        MAP_SHARED | MAP_ANONYMOUS, 0, 0);
    if (shared_cycles == (unsigned long long *)-1) {
        perror("shared_cycles");
        exit(2);
    }
    *shared_cycles = 0;
    trace_step = (unsigned char *)mmap((void *)NULL, TRACEN,
        PROT_READ|PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, 0, 0);
    trace_stopped = (unsigned char *)mmap((void *)NULL, TRACEN,
        PROT_READ|PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, 0, 0);
    trace_exec = (unsigned char *)mmap((void *)NULL, TRACEN,
        PROT_READ|PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, 0, 0);
    trace_syscall = (unsigned char *)mmap((void *)NULL, TRACEN,
        PROT_READ|PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, 0, 0);
    trace_sysstop = (unsigned char *)mmap((void *)NULL, TRACEN,
        PROT_READ|PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, 0, 0);
    trace_fork = (unsigned char *)mmap((void *)NULL, TRACEN,
        PROT_READ|PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, 0, 0);
    trace_attached = (unsigned char *)mmap((void *)NULL, TRACEN,
        PROT_READ|PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, 0, 0);
    trace_event = (unsigned char *)mmap((void *)NULL, TRACEN,
        PROT_READ|PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, 0, 0);
    trace_exit = (unsigned char *)mmap((void *)NULL, TRACEN,
        PROT_READ|PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, 0, 0);
    trace_exitpid = (unsigned short *)mmap((void *)NULL,
        TRACEN * sizeof(unsigned short),
        PROT_READ|PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, 0, 0);
    if (trace_step == (unsigned char *)-1 ||
        trace_stopped == (unsigned char *)-1 ||
        trace_exec == (unsigned char *)-1 ||
        trace_syscall == (unsigned char *)-1 ||
        trace_sysstop == (unsigned char *)-1 ||
        trace_fork == (unsigned char *)-1 ||
        trace_attached == (unsigned char *)-1 ||
        trace_event == (unsigned char *)-1 ||
        trace_exit == (unsigned char *)-1 ||
        trace_exitpid == (unsigned short *)-1) {
        perror("trace maps");
        exit(2);
    }
    memset(trace_step, 0, TRACEN);
    memset(trace_stopped, 0, TRACEN);
    memset(trace_exec, 0, TRACEN);
    memset(trace_syscall, 0, TRACEN);
    memset(trace_sysstop, 0, TRACEN);
    memset(trace_fork, 0, TRACEN);
    memset(trace_attached, 0, TRACEN);
    memset(trace_event, 0, TRACEN);
    memset(trace_exit, 0, TRACEN);
    memset(trace_exitpid, 0, TRACEN * sizeof(unsigned short));
    /*
     * The lock lives in memory other processes hold too, so it has to
     * be one they can use.
     */
    pthread_mutexattr_init(&attr);
    pthread_mutexattr_setpshared(&attr, PTHREAD_PROCESS_SHARED);
    pthread_mutex_init(&memdev->mutex, &attr);

    memset(&memdev->mem[0], 0, MEMSZ);
    for (i = 0; i < NPROCSL; i++) {
        memdev->slotpid[i] = 0;
        memdev->parent[i] = 0xffff;
        memdev->cmd[i][0] = 0;
        memdev->utime[i] = 0;
        memdev->cutime[i] = 0;
    }
    /*
     * Slots 0 and 1 stay empty: the ps binary prints "Swapper" and
     * "Init" for them no matter what is there, and neither is a
     * process this simulator actually runs.
     */
    memdev->nextslot = 2;

    /*
     * The one tty struct, dev 0x0101 - ttyA, the console - to match
     * what fstat(stdin) reports, so a process with a controlling
     * terminal is shown by default.
     */
    put16(&memdev->mem[TTY + 8], 0x0101);

    /*
     * The pointer ps chases at 0x1003, and the published entry size
     * at 0x3ec (sys/sys.h's PROCSIZE_ADDR).
     */
    put16(&memdev->mem[0x1003], PTAB);
    memdev->mem[PROCSIZE_ADDR] = PROCSTRIDE;
}

/*
 * Rebuild the process table in the image from the bookkeeping.  Called
 * with the mutex held; the image is shared so every reader sees the
 * same table the writer just made.
 */
void
procrender(int me)
{
    int slot;
    int addr;
    int i;

    /*
     * Refresh the caller's own slot from the live counters before the
     * table is rebuilt.  These are snapshots taken when something in
     * the table changes, which is enough for a reader of /dev/mem.
     */
    slot = procslot(me);
    if (slot >= 0) {
        memdev->utime[slot] = (unsigned long)(sim_cycles - cyc_base);
        memdev->cutime[slot] = (unsigned long)*shared_cycles;
    }

    memset(&memdev->mem[PTAB], 0, NPROCSL * PROCSTRIDE);

    /*
     * Slots 0 and 1 are the two processes this simulator does not
     * run, and ps names them by their pid: 0 is the swapper, 1 is
     * init.  They have to be rendered rather than left empty, because
     * this ps drops any entry without ALLOC set - the older binary
     * printed them regardless, which is why the table used to be
     * cleared and left that way.
     */
    for (slot = 0; slot < 2; slot++) {
        addr = PTAB + slot * PROCSTRIDE;
        memdev->mem[addr + P_MODE] = P_ALLOC | P_ALIVE | P_AWAKE | P_LOADED;
        put16(&memdev->mem[addr + P_PID], slot);
        put16(&memdev->mem[addr + P_TTY], TTY);
        put16(&memdev->mem[addr + P_PARENT], PTAB);
    }

    for (slot = 0; slot < NPROCSL; slot++) {
        if (!memdev->slotpid[slot])
            continue;
        addr = PTAB + slot * PROCSTRIDE;

        for (i = 0; i < 8; i++)
            memdev->mem[addr + P_ARGS + i] = memdev->cmd[slot][i];
        memdev->mem[addr + P_MODE] = P_ALLOC | P_ALIVE | P_AWAKE | P_LOADED;
        put16(&memdev->mem[addr + P_PID], memdev->slotpid[slot]);
        memdev->mem[addr + P_PRI] = 0;
        memdev->mem[addr + P_NICE] = 0;
        put16(&memdev->mem[addr + P_EVENT], 0);     /* not waiting */
        put16(&memdev->mem[addr + P_TTY], TTY);
        /*
         * The parent is the address of its own entry, so that ps's
         * (parent - ptab) / stride yields the parent's slot.  A
         * process with no parent points at slot 0 - the swapper - and
         * ps reads that as ppid 0.
         */
        put16(&memdev->mem[addr + P_PARENT],
            PTAB + ((memdev->parent[slot] != 0xffff)
                        ? memdev->parent[slot] : 0) * PROCSTRIDE);
        memdev->mem[addr + P_UID] = 0;
        /*
         * The times this slot last rendered: its own cycles and the
         * shared total as its children's, so a reader of the proc
         * table sees figures like the ones times(2) hands back.
         */
        put32mem(addr + P_UTIME, memdev->utime[slot]);
        put32mem(addr + P_CUTIME, memdev->cutime[slot]);
    }
}

/*
 * the slot a guest pid holds, or -1
 */
int
procslot(int gpid)
{
    int slot;

    for (slot = 0; slot < NPROCSL; slot++)
        if (memdev->slotpid[slot] == gpid)
            return slot;
    return -1;
}

/*
 * The first process, at startup: the first free slot, nobody's child.
 * Its command name is what exec will overwrite anyway, so the
 * placeholder only has to be printable until then.
 */
void
procroot(int lpid)
{
    int gpid = allocpid(lpid);
    int slot;

    pthread_mutex_lock(&memdev->mutex);
    if (procslot(gpid) < 0) {
        for (slot = memdev->nextslot; slot < NPROCSL; slot++) {
            if (!memdev->slotpid[slot]) {
                memdev->slotpid[slot] = gpid;
                memdev->parent[slot] = 0xffff;
                strncpy(memdev->cmd[slot], "sh", 8);
                memdev->utime[slot] = 0;
                memdev->cutime[slot] = 0;
                memdev->nextslot = (slot == NPROCSL - 1) ? 2 : slot + 1;
                break;
            }
        }
    }
    procrender(gpid);
    pthread_mutex_unlock(&memdev->mutex);
}

/*
 * A fork: the parent makes the child a slot, pointed at the parent's
 * own, and hands it the parent's command name - exec replaces it.
 */
void
procfork(int child_gpid, int parent_gpid)
{
    int slot;
    int pslot;

    if (child_gpid <= 0)
        return;
    pthread_mutex_lock(&memdev->mutex);
    if (procslot(child_gpid) < 0) {
        pslot = procslot(parent_gpid);
        for (slot = memdev->nextslot; slot < NPROCSL; slot++) {
            if (!memdev->slotpid[slot]) {
                memdev->slotpid[slot] = child_gpid;
                memdev->parent[slot] = (pslot >= 0) ? pslot : 0xffff;
                if (pslot >= 0)
                    strncpy(memdev->cmd[slot], memdev->cmd[pslot], 8);
                else
                    strncpy(memdev->cmd[slot], "sh", 8);
                memdev->utime[slot] = 0;
                memdev->cutime[slot] = 0;
                memdev->nextslot = (slot == NPROCSL - 1) ? 2 : slot + 1;
                break;
            }
        }
    }
    procrender(parent_gpid);
    pthread_mutex_unlock(&memdev->mutex);
}

/*
 * exec put a new command name on the process.
 */
void
procsetcmd(int gpid, char *name)
{
    int slot;
    int i;
    int n;

    pthread_mutex_lock(&memdev->mutex);
    if ((slot = procslot(gpid)) >= 0) {
        for (n = 0; name[n] && n < 8; n++)
            ;
        for (i = 0; i < 8; i++)
            memdev->cmd[slot][i] = (i < n) ? name[i] : 0;
        procrender(gpid);
    }
    pthread_mutex_unlock(&memdev->mutex);
}

/*
 * A process is gone: its slot is free.  Called on exit and again on
 * wait, so either path alone is enough.
 */
void
procfree(int gpid)
{
    int slot;

    pthread_mutex_lock(&memdev->mutex);
    if ((slot = procslot(gpid)) >= 0) {
        if (trace_attached[slot]) {
            trace_exit[slot] = 1;
            trace_exitpid[slot] = gpid;
        }
        memdev->slotpid[slot] = 0;
        memdev->parent[slot] = 0xffff;
        memdev->cmd[slot][0] = 0;
        memdev->utime[slot] = 0;
        memdev->cutime[slot] = 0;
        trace_attached[slot] = 0;
        trace_event[slot] = 0;
        trace_syscall[slot] = 0;
        trace_fork[slot] = 0;
        trace_sysstop[slot] = 0;
        procrender(gpid);
    }
    pthread_mutex_unlock(&memdev->mutex);
}

/*
 * halt/reboot: end the whole simulation, not just this process.  Each
 * live guest process is a real host process, so signal them all; the
 * caller exits on its own.  Only live slots are signalled, so a pid the
 * host has since reused is never touched.
 */
void
haltall()
{
    int gpid[NPROCSL];
    int slot;
    int n;
    int lpid;

    pthread_mutex_lock(&memdev->mutex);
    n = 0;
    for (slot = 0; slot < NPROCSL; slot++)
        if (memdev->slotpid[slot])
            gpid[n++] = memdev->slotpid[slot];
    pthread_mutex_unlock(&memdev->mutex);

    for (slot = 0; slot < n; slot++) {
        lpid = hostpid(gpid[slot]);
        if (lpid > 0 && lpid != getpid())
            kill(lpid, SIGTERM);
    }
}

/*
 * the guest pid of the process we are running as
 */
int
selfgpid()
{
    return allocpid(getpid());
}


/*
 * /dev/proc support.
 *
 * The guest processes are real host processes forked from this one, so
 * the guest's 64K memory array and its z80 instance have the same host
 * addresses in every process.  A /dev/proc handle can therefore read
 * and write the target's guest memory with process_vm_readv/writev,
 * using the host pid the pid registry already records.  This is the
 * same kind of simulator model as the fake /dev/mem: it exercises the
 * userland cdev protocol, not the kernel's proc.c.
 */
#ifdef __linux__
static int
procvmrw(gpid, addr, buf, len, write)
    int gpid;
    void *addr;
    char *buf;
    int len, write;
{
    struct iovec local, remote;
    int lpid;
    ssize_t n;

    if (len <= 0)
        return 0;
    if ((lpid = hostpid(gpid)) < 0) {
        errno = ESRCH;
        return -1;
    }
    local.iov_base = buf;
    local.iov_len = len;
    remote.iov_base = addr;
    remote.iov_len = len;
    n = write ? process_vm_writev(lpid, &local, 1, &remote, 1, 0)
              : process_vm_readv(lpid, &local, 1, &remote, 1, 0);
    if (n != len) {
        if (n >= 0)
            errno = EIO;
        return -1;
    }
    return len;
}
#else
static int
procvmrw(gpid, addr, buf, len, write)
    int gpid;
    void *addr;
    char *buf;
    int len, write;
{
    errno = ENOSYS;
    return -1;
}
#endif

static int
procmemrw(gpid, off, buf, len, write)
    int gpid;
    long off;
    char *buf;
    int len, write;
{
    if (off < 0 || off + len > MEMSZ) {
        errno = EIO;
        return -1;
    }
    return procvmrw(gpid, (void *)((char *)&memory + off), buf, len, write);
}

static int
procgetregs(gpid, r)
    int gpid;
    struct regs *r;
{
    z80_t t;

    if (procvmrw(gpid, &z80, (char *)&t, sizeof t, 0) < 0)
        return -1;
    r->af = z80_af(&t);
    r->bc = z80_bc(&t);
    r->de = z80_de(&t);
    r->hl = z80_hl(&t);
    r->ix = z80_ix(&t);
    r->iy = z80_iy(&t);
    r->sp = z80_sp(&t);
    r->pc = z80_pc(&t);
    r->af2 = z80_af_(&t);
    r->bc2 = z80_bc_(&t);
    r->de2 = z80_de_(&t);
    r->hl2 = z80_hl_(&t);
    r->ir = z80_ir(&t);
    return 0;
}

static int
procsetregs(gpid, r)
    int gpid;
    struct regs *r;
{
    z80_t t;

    if (procvmrw(gpid, &z80, (char *)&t, sizeof t, 0) < 0)
        return -1;
    z80_set_af(&t, r->af);
    z80_set_bc(&t, r->bc);
    z80_set_de(&t, r->de);
    z80_set_hl(&t, r->hl);
    z80_set_ix(&t, r->ix);
    z80_set_iy(&t, r->iy);
    z80_set_sp(&t, r->sp);
    z80_set_pc(&t, r->pc);
    z80_set_af_(&t, r->af2);
    z80_set_bc_(&t, r->bc2);
    z80_set_de_(&t, r->de2);
    z80_set_hl_(&t, r->hl2);
    z80_set_i(&t, (r->ir >> 8) & 0xff);
    z80_set_r(&t, r->ir & 0xff);
    return procvmrw(gpid, &z80, (char *)&t, sizeof t, 1);
}

/*
 * Attach stops the target's host process; detach resumes it.  A step
 * sets the shared flag and lets the target stop itself after one
 * instruction.
 */
static int
procattach(gpid)
    int gpid;
{
    int lpid;

    if (gpid <= 0 || gpid == selfgpid()) {
        errno = ESRCH;
        return -1;
    }
    if (procslot(gpid) < 0 || (lpid = hostpid(gpid)) < 0) {
        errno = ESRCH;
        return -1;
    }
    if (kill(lpid, SIGSTOP) < 0)
        return -1;
    usleep(10000);              /* let the stop land before the first read */
    {
        int slot = procslot(gpid);

        if (slot >= 0)
            trace_attached[slot] = 1;
    }
    return 0;
}

static void
procdetach(gpid)
    int gpid;
{
    int lpid;
    int slot;

    if (gpid <= 0)
        return;
    if ((slot = procslot(gpid)) >= 0) {
        trace_attached[slot] = 0;
        trace_event[slot] = 0;
        trace_exit[slot] = 0;
    }
    if ((lpid = hostpid(gpid)) > 0)
        kill(lpid, SIGCONT);
}

/*
 * Resume a target, and for a step wait until the target's emulation
 * loop has executed the next instruction and stopped itself.
 */
static int
proctrace(gpid, step)
    int gpid, step;
{
    int slot, lpid;
    int wait;

    if (gpid <= 0 || (slot = procslot(gpid)) < 0 ||
        (lpid = hostpid(gpid)) < 0) {
        errno = ESRCH;
        return -1;
    }
    wait = step || trace_exec[0] || trace_syscall[slot];
    trace_step[0] = step ? 1 : 0;
    trace_stopped[0] = 0;
    if (kill(lpid, SIGCONT) < 0)
        return -1;
    if (!wait)
        return 0;
    for (;;) {
        if (trace_stopped[0]) {
            int st;
            pid_t w;

            w = waitpid(lpid, &st, WUNTRACED | WNOHANG);
            if (w == lpid) {
                trace_stopped[0] = 0;
                if (!WIFSTOPPED(st)) {
                    errno = ESRCH;
                    return -1;
                }
                return 0;
            }
            if (w < 0 && errno == ECHILD) {
                /* not our child: the stop flag is all we have */
                trace_stopped[0] = 0;
                usleep(10000);
                return 0;
            }
        }
        /*
         * A target that exits without another stop is a zombie, not a
         * live process: kill(pid, 0) still succeeds, so reap it here
         * and answer ESRCH the way the kernel's TRACEEXIT does.  A
         * target that is not our child is covered by the fixup branch
         * above.
         */
        {
            int st;
            pid_t w = waitpid(lpid, &st, WNOHANG);

            if (w == lpid) {
                trace_stopped[0] = 0;
                errno = ESRCH;
                return -1;
            }
        }
        if (kill(lpid, 0) < 0) {
            errno = ESRCH;
            return -1;
        }
        usleep(1000);
    }
}

/*
 * Run one tracee without waiting.  A tracer following forks has
 * several children and asks procwaitany which one moved.
 */
static int
procrunsolo(gpid)
    int gpid;
{
    int lpid;

    if (gpid <= 0 || (lpid = hostpid(gpid)) < 0) {
        errno = ESRCH;
        return -1;
    }
    trace_stopped[0] = 0;
    if (kill(lpid, SIGCONT) < 0)
        return -1;
    return 0;
}

/*
 * Wait for any attached tracee to stop, and answer its guest pid and
 * the stop reason.  A stop is the event syscallstop posted; a process
 * that is attached and running is not one.  When no attached tracee
 * remains, ESRCH tells the tracer it is done.
 */
static int
procwaitany(addr)
    int addr;
{
    int slot;
    int any;

    for (;;) {
        any = 0;
        /*
         * A process that left is reported before anything still live:
         * its slot may already be free, so the pid is parked in the
         * exit array rather than read back from the table.
         */
        for (slot = 0; slot < NPROCSL; slot++) {
            if (!trace_exit[slot])
                continue;
            put_word(addr, trace_exitpid[slot]);
            put_word(addr + 2, PSYS_EXIT);
            trace_exit[slot] = 0;
            return 0;
        }
        for (slot = 0; slot < NPROCSL; slot++) {
            if (!trace_attached[slot] || !memdev->slotpid[slot])
                continue;
            any = 1;
            if (trace_event[slot]) {
                trace_event[slot] = 0;
                put_word(addr, memdev->slotpid[slot]);
                put_word(addr + 2, trace_sysstop[slot]);
                return 0;
            }
        }
        if (!any) {
            errno = ESRCH;
            return -1;
        }
        usleep(1000);
    }
}

/*
 * the last component of a path, for the command name ps prints
 */
char *
base_name(char *p)
{
    char *s = strrchr(p, '/');
    return s ? s + 1 : p;
}

/*
 * a version 6 directory entry
 */
struct v6dir
{
    UINT inum;
    char name[14];
};

#define	DIRINC	16

/*
 * open a directory and return the file descriptor
 */
unsigned short
dirsnarf(char *name)
{
    DIR *dp;
    struct dirent *de;
    struct dirfd *df;
    int i;
    struct v6dir *v;
    int is_root_dir = 0;

    for (i = 0; rootdir[i] == name[i]; i++)
        ;
    if ((strcmp(&name[i], "/.") == 0) ||
        (strcmp(&name[i], "/..") == 0) ||
        (strcmp(&name[i], "/") == 0)) {
        is_root_dir = 1;
    }

    dp = opendir(name);
    if (!dp)
        return -1;

    df = malloc(sizeof(struct dirfd));
    df->fd = dirfd(dp);
    df->dp = dp;
    df->bufsize = 0;
    df->buffer = 0;
    df->offset = 0;
    df->end = 0;
    v = (struct v6dir *) df->buffer;
    df->next = opendirs;
    opendirs = df;

    while (1) {
        de = readdir(dp);
        if (!de)
            break;
        if (df->end + sizeof(*v) > df->bufsize) {
            df->bufsize += DIRINC;
            df->buffer = realloc(df->buffer, df->bufsize);
            bzero(&df->buffer[df->end], DIRINC);
        }
        v = (struct v6dir *) &df->buffer[df->end];
        v->inum = allocinum(de->d_ino);
        if (v->inum == 2) v->inum = 1;
        if ((de->d_ino == rootinode) || 
            (is_root_dir && (strcmp(de->d_name, "..") == 0))) {
            v->inum = 2;
        }
        strncpy(v->name, de->d_name, 14);
        v++;
        df->end += sizeof(*v);
    }
    if (verbose & V_DATA)
        hexdump(df->buffer, df->bufsize);
    return (df->fd);
}

struct dirfd *
dirget(int fd)
{
    struct dirfd *n;

    for (n = opendirs; n; n = n->next) {
        if (n->fd == fd) {
            return (n);
        }
    }
    return (0);
}

void
dirclose(int fd)
{
    struct dirfd *n, *p;

    p = 0;

    for (n = opendirs; n; n = n->next) {
        if (n->fd == fd)
            break;
        p = n;
    }
    if (!n) {
        return;
    }
    if (p) {
        p->next = n->next;
    } else {
        opendirs = n->next;
    }
    closedir(n->dp);
    free(n->buffer);
    free(n);
}

/*
 * data structures to control terminal interface
 */
struct tcmods
{
    tcflag_t iflag;
    tcflag_t oflag;
    tcflag_t cflag;
    tcflag_t lflag;
};

struct termios ti;

/*
 * this table contains tcsetattr data for each of the tty driver mode
 * bits.  when setting a bit using stty, we have the ability to clear
 * and set bits in each of the 4 mode words in the termios structure,
 * and when clearing one, the same.  this is fully general, and avoids
 * jiggery-pokery in the actual stty call
 */

struct ttybits
{
    char *name;
    unsigned short bitmask;
    struct tcmods setclr;
    struct tcmods setset;
    struct tcmods clrclr;
    struct tcmods clrset;
} ttybits[] = {

#ifdef notdef
    {"cts", 0100000,            // use cts for hardware handshake
            {0, 0, 0, 0},
            {0, 0, 0, 0},
            {0, 0, 0, 0},
        {0, 0, 0, 0}},
    {"8bit", 0040000,           // use 8 bits on input
            {ISTRIP, 0, 0, 0},
            {0, 0, 0, 0},
            {0, 0, 0, 0},
        {ISTRIP, 0, 0, 0}},
    // { "cbreak", 0020000 },
    // { "more", 0010000 },
#endif

    {"raw", 0000040,            // raw input mode - no controls
            {INLCR | IGNCR | ICRNL | IXOFF | IXON, OPOST,
                0, ECHO | ECHONL | ICANON | ISIG},      // raw
            {0, 0, 0, 0},
            {0, 0, 0, 0},       // cooked
            {INLCR | ICRNL, OPOST | ONLCR, 0,
            ECHO | ECHONL | ICANON | ISIG | IEXTEN}},

#ifdef notdef
    {"crlf", 0000020,
            {0, 0, 0, 0},
            {0, 0, 0, 0},
            {0, 0, 0, 0},
        {0, 0, 0, 0}},
#endif

    {"echo", 0000010,
            {0, 0, 0, 0},
            {0, 0, 0, ECHO | ECHOE},
            {0, 0, 0, ECHO | ECHOE},
        {0, 0, 0, 0}},

#ifdef notdef
    {"lcase", 0000004,
            {IUCLC, OLCUC, 0, 0},
            {0, 0, 0, 0},
            {0, 0, 0, 0},
        {ISTRIP, OLCUC, 0, 0}},
    {"tabs", 0000002,
            {IUCLC, OLCUC, 0, 0},
            {0, 0, 0, 0},
            {0, 0, 0, 0},
        {ISTRIP, OLCUC, 0, 0}},
#endif

    {0, 0,
            {0, 0, 0, 0},
            {0, 0, 0, 0},
            {0, 0, 0, 0},
        {0, 0, 0, 0}}
};

void
bitdump(unsigned short v)
{
    struct ttybits *tb;

    for (tb = ttybits; tb->name; tb++) {
        if (tb->bitmask & v) {
            message("%s ", tb->name);
        }
    }
}

char *baud[] = {
    "1200", "50", "75", "110",
    "134.5", "150", "200", "300",
    "600", "1200", "1800", "2400",
    "4800", "9600", "19200", "1200"
};

void
cchar(char *s, char c)
{
    if (c == 0x7f) {
        message("%s: DEL ", s);
    } else if (c < ' ') {
        message("%s: ^%c ", s, c + '@');
    } else {
        message("%s: %c ", s, c);
    }
}

/*
 * dump out the micronix tty vector
 */
void
tty_dump(char *s, unsigned short a)
{
    char c;

    message("%s in: %s out: %s ",
        s, baud[dis_byte(a)], baud[dis_byte(a + 1)]);
    cchar("erase", dis_byte(a + 2));
    cchar("kill", dis_byte(a + 3));
    bitdump(dis_word(a + 4));
    message("\n");
}

/*
 * the termios struct names
 */
struct tidbits
{
    char *name;
    tcflag_t bit;
};

struct tidbits iflags[] = {
    "IGNBRK", IGNBRK,
    "BRKINT", BRKINT,
    "IGNPAR", IGNPAR,
    "PARMRK", PARMRK,
    "ISTRIP", ISTRIP,
    "INLCR", INLCR,
    "IGNCR", IGNCR,
    "ICRNL", ICRNL,
#ifndef __APPLE__
    "IUCLC", IUCLC,
#endif
    "IXON", IXON,
    "IXANY", IXANY,
    "IXOFF", IXOFF,
    "IMAXBEL", IMAXBEL,
    "IUTF8", IUTF8,
    0, 0
};

struct tidbits oflags[] = {
    "OPOST", OPOST,
#ifndef __APPLE__
    "OLCUC", OLCUC,
#endif
    "ONLCR", ONLCR,
    "OCRNL", OCRNL,
    "ONOCR", ONOCR,
    "ONLRET", ONLRET,
#ifndef __APPLE__
    "XTABS", XTABS,
#endif
    0, 0
};

struct tidbits cflags[] = {
    0, 0
};

struct tidbits lflags[] = {
    "ISIG", ISIG,
    "ICANON", ICANON,
#ifndef __APPLE__
    "XCASE", XCASE,
#endif
    "ECHO", ECHO,
    "ECHOE", ECHOE,
    "ECHOK", ECHOK,
    "ECHONL", ECHONL,
    "ECHOCTL", ECHOCTL,
    "ECHOPRT", ECHOPRT,
    "ECHOKE", ECHOKE,
    0, 0
};

void
tbdump(char *s, struct tidbits *tb, tcflag_t v)
{
    message("%s: 0%06o ", s, v);
    while (tb->name) {
        if (tb->bit & v) {
            message("%s ", tb->name);
        }
        tb++;
    }
    message("\n");
}

/*
 * dump out the termios struct
 */
void
ti_dump()
{
    tbdump("ibits", iflags, ti.c_iflag);
    tbdump("obits", oflags, ti.c_oflag);
    tbdump("cbits", cflags, ti.c_cflag);
    tbdump("lbits", lflags, ti.c_lflag);
}

void
settimode(unsigned short mode)
{
    int i;
    struct ttybits *tb;

#ifdef notdef
    ti_dump();
    message("settimode: %06o\n", mode);
#endif

    for (tb = ttybits; tb->name; tb++) {
        if (tb->bitmask & mode) {
            ti.c_iflag &= ~tb->setclr.iflag;
            ti.c_oflag &= ~tb->setclr.oflag;
            ti.c_cflag &= ~tb->setclr.cflag;
            ti.c_lflag &= ~tb->setclr.lflag;
            ti.c_iflag |= tb->setset.iflag;
            ti.c_oflag |= tb->setset.oflag;
            ti.c_cflag |= tb->setset.cflag;
            ti.c_lflag |= tb->setset.lflag;
        } else {
            ti.c_iflag &= ~tb->clrclr.iflag;
            ti.c_oflag &= ~tb->clrclr.oflag;
            ti.c_cflag &= ~tb->clrclr.cflag;
            ti.c_lflag &= ~tb->clrclr.lflag;
            ti.c_iflag |= tb->clrset.iflag;
            ti.c_oflag |= tb->clrset.oflag;
            ti.c_cflag |= tb->clrset.cflag;
            ti.c_lflag |= tb->clrset.lflag;
        }
    }

#ifdef notdef
    ti_dump();
#endif
}

char *filename;
long
swizzle(long in)
{
    return ((in >> 16) & 0xffff) | ((in & 0xffff) << 16);
}

char hexdig[] = "01234567890ABCDEF";

char *
degrime(char *s)
{
    static char dbuf[100];
    char *d = dbuf;
    char c;

    while (*s) {
        c = *s++;
        if ((c > ' ') && (c <= 0x7e)) {
            *d++ = c;
            continue;
        }
        *d++ = '\\';
        *d++ = 'x';
        *d++ = hexdig[(c >> 4) & 0xf];
        *d++ = hexdig[c & 0xf];
    }
    *d++ = '\0';
    return dbuf;
}

/*
 * micronix system calls are done using the RST8 instruction, which
 * is a one-byte call instruction to location 8, which has a halt instruction
 * placed there by the exec call.
 *
 * what we do is look on the stack for the instruction following the RST8,
 * and get the code there, which is the system call number
 *
 * if the code is 0, the next 2 bytes are the address of another syscall
 * descriptor, which starts with a rst8 byte
 *
 * in any event, we need to adjust the return address on the stack to
 * to skip over the system call args. and return to after the syscall.
 */

/*
 * Snarf a mounted directory's entries into the same 16-byte V6 entry
 * format dirsnarf produces, so the guest readdir sees the same layout.
 */
static void
msnarfdir(struct mopen *mo)
{
    int i;
    int n = filesize(mo->ip) / 16;
    struct v6dir *v;

    mo->dirbuf = malloc((n + 1) * 16);
    mo->dirend = 0;
    for (i = 0; i < n; i++) {
        struct dir *de = getdirent(mo->ip, i);

        v = (struct v6dir *)&mo->dirbuf[mo->dirend];
        v->inum = de->ino;
        strncpy(v->name, de->name, 14);
        mo->dirend += 16;
    }
    mo->size = mo->dirend;
}

/*
 * Read from a mounted file, directory or block device.  The position is
 * the shared seek pointer (getoff); the caller advances it with addoff.
 * Returns the byte count, or -1 with errno set.
 */
static int
mread(int fd, char *buf, int len)
{
    struct mopen *mo = files[fd].mo;
    long pos = getoff(fd);
    int got = 0;

    if (mo->dirbuf) {
        if (pos < 0)
            pos = 0;
        if (pos < mo->dirend) {
            got = mo->dirend - pos;
            if (got > len)
                got = len;
            memcpy(buf, mo->dirbuf + pos, got);
        }
        return got;
    }
    /*
     * A raw block device has a fixed size and no EOF: reading past its
     * end is ENXIO, not a zero-byte read, and dar's devsize() counts on
     * that to find the size by binary search.  A file inside a mounted
     * filesystem (isdev 0) reads past the end as EOF, as before.
     */
    if (mo->isdev && pos >= mo->size) {
        errno = ENXIO;
        return -1;
    }
    while (got < len && pos + got < mo->size) {
        long off = pos + got;
        int blk = off / 512;
        int inblk = off % 512;
        int n = 512 - inblk;

        if (n > len - got)
            n = len - got;
        if (n > mo->size - off)
            n = mo->size - off;

        readblk(mo->fs, mo->isdev ? blk : bmap(mo->ip, off, 0), mo->blk);
        memcpy(buf + got, mo->blk + inblk, n);
        got += n;
    }
    return got;
}

/*
 * Write to a mounted file or block device.  Blocks are read-modify-written
 * through mo->blk so a partial block does not clobber its neighbours.
 */
static int
mwrite(int fd, char *buf, int len)
{
    struct mopen *mo = files[fd].mo;
    long pos = getoff(fd);
    int done = 0;

    if (mo->dirbuf) {
        errno = EISDIR;
        return -1;
    }
    if (!mo->writable) {
        errno = EBADF;
        return -1;
    }
    while (done < len) {
        long off = pos + done;
        int inblk = off % 512;
        int n = 512 - inblk;
        int real;

        if (n > len - done)
            n = len - done;

        real = mo->isdev ? (off / 512) : bmap(mo->ip, off, 1);

        if (inblk == 0 && n == 512)
            memcpy(mo->blk, buf + done, 512);
        else {
            readblk(mo->fs, real, mo->blk);
            memcpy(mo->blk + inblk, buf + done, n);
        }
        writeblk(mo->fs, real, mo->blk);
        done += n;

        if (!mo->isdev && off + n > mo->size) {
            mo->size = off + n;
            mo->ip->d_size0 = mo->size >> 16;
            mo->ip->d_size1 = mo->size & 0xffff;
        }
    }
    return done;
}

/*
 * Release a mounted/device open: free the inode (writing it back), the
 * directory buffer, and the struct itself.  The device's fslib filesystem
 * is closed by the caller when it was a device open (closefs).
 */
static void
mopen_free(struct mopen *mo)
{
    if (mo->ip) {
        if (mo->writable)
            iput(mo->ip);
        ifree(mo->ip);
    }
    if (mo->dirbuf)
        free(mo->dirbuf);
    if (mo->fs)
        closefs(mo->fs);
    if (mo->lockfd >= 0)
        close(mo->lockfd);
    free(mo);
}

/*
 * Build the guest's 36-byte struct statb from an on-disk inode.  The
 * times and size are already in Micronix byte order, so they copy
 * straight through (unlike the host stat path, which swizzles).
 */
static void
dsktostatb(struct dsknod *dp, struct statb *ip, int inum)
{
    memset(ip, 0, sizeof(*ip));
    ip->inum = inum;
    ip->d.d_mode = dp->d_mode;
    ip->d.d_nlink = dp->d_nlink;
    ip->d.d_uid = dp->d_uid;
    ip->d.d_gid = dp->d_gid;
    ip->d.d_atime = dp->d_atime;
    ip->d.d_mtime = dp->d_mtime;
    ip->d.d_addr[0] = dp->d_addr[0];
    ip->d.d_size0 = dp->d_size0;
    ip->d.d_size1 = dp->d_size1;
}

/*
 * The memory device, /dev/mem.  It has no backing file: the read and
 * write paths serve the shared image instead, so the host descriptor
 * only stands in for it, and /dev/zero is a harmless placeholder
 * whose number never reaches the guest.  open and creat both come
 * here - dd opens its input with open and its output with creat, and
 * a creat left to the device node's host file would write past the
 * image into the tree.  Returns the descriptor, or -1 with errno set.
 */
static int
openmem(int minor)
{
    int fd;

    fd = open("/dev/zero", O_RDONLY);
    if (fd < 0)
        return (-1);
    if (adoptfd(fd) < 0) {
        close(fd);
        errno = EMFILE;
        return (-1);
    }
    files[fd].dt = 'c';
    files[fd].major = 2;
    files[fd].minor = minor;
    files[fd].memdev = 1;
    return (fd);
}

/*
 * Is the HALT that just executed a system call, or a breakpoint a
 * tracer planted in the image?
 *
 * The system entry is not just any HALT: it is the one instruction at
 * the RST 1 vector, address 8, which exec puts there for every image
 * (exec.c writes HALT at rst1).  "SYS n" is a one-byte RST 1 at X: it
 * pushes X+1 and jumps to 8, so the word on the stack names the call
 * descriptor.  The kernel decides by pc and never by that word: the
 * firmware leaves pc one past the HALT, at 9, and trap() answers
 * u.pc == 9 for the vector and calls every other HALT a breakpoint.
 * The z80 core here leaves pc at the HALT itself, so the test is
 * pc == 8.
 *
 * upm is different but must not be mistaken for this.  CP/M owns page
 * zero, so upm's stubs CALL its own HALT and the pushed address is the
 * byte after the CALL.  Untraced, that still works: the kernel runs
 * r_system() for any HALT and r_system pops whatever address the trap
 * pushed.  But a traced upm halt has pc != 9, so the kernel calls it a
 * breakpoint, exactly as it calls any other non-vector HALT one.  This
 * model does the same.  The stack is therefore never consulted to
 * decide what a stop is: a breakpoint HALT pushes nothing, so the word
 * at the top of the stack may point at a HALT opcode or at anything
 * else and is still irrelevant.  Only the pc is tested, and the address
 * on the stack is read later, by the tracer, only for a stop the kernel
 * already labelled PSYS_ENTRY.
 */
static int
issyscallhalt()
{
    return z80_get_reg16(pc_reg) == 8;	/* the RST 1 vector */
}

/*
 * in any event, we need to adjust the return address on the stack to
 * to skip over the system call args. and return to after the syscall.
 */
void
SystemCall()
{
    unsigned char code;
    unsigned short sc;
    char indirect = 0;

    unsigned short fd;          /* from hl - the host's, once mapped */
    int gfd;                    /* what the guest called it */
    unsigned short arg1;        /* first arg */
    unsigned short arg2;        /* second arg */
    unsigned short arg3;        /* third arg */
    unsigned short arg4;        /* fourth arg */

    char *fn;
    char *fn2;
    /*
     * The guest's word, so a failed host call is 0xffff in it and
     * never -1: the comparison promotes this to 65535 and asks
     * whether that is -1, which it is not.  creat, mknod, access and
     * dup each tested it that way, so each of them set no carry when
     * the call had failed and the program was told it had worked.
     *
     * access is how it showed.  The shell asks it whether a name is
     * there before running it, and getting yes for everything, it ran
     * the first candidate in its path - "./ls" - for every command.
     */
    unsigned short ret;

    int i;
    int lpid;                   /* the linux process a guest pid means */
    sighandler_t handler;
    int p[2];

    struct statb *ip;
    struct dirfd *df;
    char **argvec;
    char **envvec;
    int savemode;
    int omask;                  /* the host umask around mkdir */
    int hw;                     /* a dropped write: the offset does not move */
    struct syscall *sp;
    char name1[256];
    char name2[256];

    /*
     * A syscall trace stops at the entry: the return address is still
     * on the stack and the registers are still the caller's, so the
     * tracing program can read the descriptor and decode the call
     * itself.  A HALT that is not a system call is a breakpoint the
     * tracer planted, and the kernel's answer is a stop, not a call;
     * do that instead of reading the stack as a descriptor.  After the
     * tracer continues past a breakpoint, leave the halt state cleanly
     * so the restored instruction runs from the pc it set.
     */
    if (!issyscallhalt()) {
        if (syscalltrace()) {
            syscallstop(PSYS_NONE);
            /*
             * Leave the halt state the way the unhalt hook does, but
             * leave pc exactly where it is: the tracer has put the
             * original instruction back and pointed pc at it, so that
             * is the instruction to run.  Do not pre-decrement for
             * the hook's pc bump.  The bump runs inside the next
             * opcode fetch, after that fetch has already taken its
             * address, so it does not move the fetch; decrementing
             * here would run the byte before the breakpoint instead of
             * the restored instruction.  While the tracer is stopped,
             * the HALT sits at pc (the z80 core subtracts one for it),
             * and the tracer's PIOCSETREGS uses the same address.
             */
            unhalt = 1;
            return;
        }
    } else if (syscalltrace())
        syscallstop(PSYS_ENTRY);

    savemode = verbose;

    if (verbose & V_SYS0) {
        pid();
        dumpcpu();
    }

    /*
     * pop the return address from the stack 
     */
    sc = pop();
    push(sc);

    /*
     * upm can't use the rst1, since cp/m uses that memory.
     * so, it does a call (0xcd) to the halt instruction.
     * all our other code uses rst1.
     * so, either: sc[0] == 0xcf or sc[-2] == 0xcd
     * the hack is that in the second case, sc[0] is part of
     * the high part of the address of the halt.
     */
    sc -= 1;

    /*
     * make sure that we came here from a rst1 
     */
    if (((get_byte(sc) & 0xff) != 0xcf)
        && ((get_byte(sc - 2) & 0xff) != 0xcd)) {
        pid();
        dumpcpu();
        message("halt no syscall %x!\n", sc);
        exit(1);
    }

    /*
     * get the function code 
     */
    code = get_byte(sc + 1);

    /*
     * this is an indirect call - the argument points at a syscall 
     */
    if (code == 0) {
        indirect++;
        sc = get_word(sc + 2);
        if ((code = get_byte(sc)) != 0xcf) {
            message("indir no syscall %d %x!\n", code, sc);
            exit(4);
        }
        code = get_byte(sc + 1);
    }

    if (code >= NSYS) {
        fprintf(stderr, "bad system call number %d\n", code);
        exit(4);
    }

    savemode = verbose;
    /*
     * if this is a system call we are interested in, deal with it 
     */
    if (sys_stop[code] || sys_trace[code]) {
        verbose |= V_SYS;
    }
    if (sys_stop[code] && !(--sys_stop[code])) {
        breakpoint = 1;
    }

    sp = &syscalls[code];

    if (verbose & V_SYS0) {
        message("%10s %3d ", sp->name, z80_get_reg16(hl_reg));
        // dumpmem(&get_byte, sc, sp->argbytes + 1);
    }

    if (sp->flag & (SF_ARG1 | SF_NAME))
        arg1 = get_word(sc + 2);
    if (sp->flag & (SF_ARG2 | SF_NAME2))
        arg2 = get_word(sc + 4);
    if (sp->flag & SF_ARG3)
        arg3 = get_word(sc + 6);
    if (sp->flag & SF_ARG4)
        arg4 = get_word(sc + 8);
    if (sp->flag & SF_FD)
        fd = z80_get_reg16(hl_reg);
    /*
     * r_system() only touches the carry on the way out: on success it
     * leaves u.hl as the worker found it, and on failure it copies
     * u.error there.  Start from the caller's hl so the calls whose
     * worker returns nothing - close, unlink, chmod, chown, sync and
     * the rest - report that value instead of the previous call's
     * result.  A case with a real result overwrites it, and every
     * error path below sets it to the error number.
     */
    ret = z80_get_reg16(hl_reg);

    /*
     * Step the return address over the inline descriptor.  It has to
     * happen before anything can hand the guest back its PC, which is
     * why it is up here and not down at nolog with the rest of the
     * call setup: the bad-descriptor exit below returns early, and a
     * guest sent back to the byte after the rst 08 executes the
     * descriptor as code.  The library's stubs are indirect - their
     * descriptor is a zero byte and the address of a two-byte
     * "rst 08 / number" - so what the guest runs there is a call into
     * whatever lives at that address, and the syscall it eventually
     * makes is not the one it asked for.
     */
    push(pop() + syscalls[indirect ? 0 : code].argbytes);

    /*
     * SF_FD only says HL carried the first argument, and for exit,
     * alarm, sleep and kill that is not a descriptor.  These are the
     * calls where it is one, so these are the ones translated; the
     * cases below go on working in host descriptors as they always
     * have, and only the number the guest sees is its own.
     */
    gfd = -1;
    switch (code) {
    case 3:                     /* read */
    case 4:                     /* write */
    case 6:                     /* close */
    case 19:                    /* seek */
    case 28:                    /* fstat */
    case 31:                    /* stty */
    case 32:                    /* gtty */
    case 41:                    /* dup */
    case 45:                    /* dup2: first descriptor, not the target */
    case 54:                    /* ioctl */
    case 46:                    /* ftruncate */
        gfd = fd;
        if (hostfd(gfd) < 0) {
            ret = EBADF;
            carry_set();
            goto sysdone;
        }
        fd = hostfd(gfd);
        break;
    }
    if (sp->flag & SF_NAME) {
        copyin(name1, arg1, sizeof(name1));
        fn = name1;
    }
    if (sp->flag & SF_NAME2) {
        copyin(name2, arg2, sizeof(name2));
        fn2 = name2;
    }

    /*
     * what's with these zero length writes? 
     */
    if ((code == 4) && (arg2 == 0)) {
        goto nolog;
        verbose = -1;
        breakpoint = 1;
    }

    if ((verbose & V_SYS) && (!(sp->flag & SF_SMALL) || (verbose & V_ASYS))) {
        pid();
        message("%s(", sp->name);
        i = sp->flag & (SF_FD | SF_ARG1 | SF_NAME | SF_ARG2 | SF_NAME2 |
            SF_ARG2 | SF_ARG3 | SF_ARG4);
#define F(b, f, a) \
	if (i & (b)) { i ^= (b) ; message(f,a,i?",":""); }
        F(SF_FD, "%d%s", fd);
        F(SF_ARG1, "%04x%s", arg1);
        F(SF_NAME, "\"%s\"%s", degrime(fn));
        F(SF_ARG2, "%04x%s", arg2);
        F(SF_NAME2, "\"%s\"%s", fn2);
        F(SF_ARG3, "%04x%s", arg3);
        F(SF_ARG4, "%04x%s", arg4);
        message(") ");
        /*
         * The handler address alone is the same in every program and
         * tells you nothing, so decode what it points at.
         */
        if (code == 48) {
            sigannotate(arg1, arg2);
        }
    }
  nolog:
    /*
     * the return address was stepped over the descriptor above, so
     * every path from here to sysdone hands the guest a PC past it.
     */

    /*
     * let's make the assumption that all calls fail
     */
    carry_set();

    // carry_clear();

    switch (code) {
    case 0:                    /* double indirect is a no-op */
        pid();
        message("double indirect syscall!\n");
        break;

    case 1:                    /* exit (hl) */
        exit_reports(fd, 0);
        /* the descriptors go with the process */
        relefds();
        procfree(selfgpid());
        exit(fd);
        break;

    case 2:                    /* fork */
        /*
         * The child inherits the parent's descriptors, so it gets its
         * own count on each of the open files they name - and it gets
         * them before it exists.  Taken after the fork instead, the
         * parent could close the last descriptor and free the slot
         * out from under a child that had not run yet.
         */
        holdfds();
        fork_follow = trace_slot >= 0 && trace_fork[trace_slot];
        ret = fork();
        if (ret == 0xffff) {
            /*
             * No child took them after all.  This used to fall into
             * the parent's arm, where allocpid(-1) made it 0xffff
             * again and the carry was cleared regardless - so a fork
             * that failed was reported as one that had worked and
             * handed back process 65535.
             */
            relefds();
            ret = errno;
            carry_set();
            break;
        }
        if (ret) {
            ret = allocpid(ret);
            procfork(ret, selfgpid());
            push(pop() + 3);
        } else {
            mypid = getpid();
            trace_slot = -1;	/* the parent's cached slot is not ours */
            set_alarm();
            /*
             * PR_SET_PTRACER is cleared in a fork child, and the guest
             * exec is emulated in this same process rather than a real
             * execve, so nothing else would set it again.  Without it
             * a /dev/proc handle on a sibling - strace -p, debug -p -
             * cannot read the target's registers or memory.
             */
#ifdef __linux__
            prctl(PR_SET_PTRACER, PR_SET_PTRACER_ANY);
#endif
            /*
             * A tracer following forks wants the child before it
             * runs, so it can bind a handle and put back any
             * breakpoint byte the fork copied.  Stop here; the
             * tracer's attach and continue release it.
             */
            if (fork_follow)
                kill(getpid(), SIGSTOP);
        }
        carry_clear();
        break;

    case 3:                    /* read (hl), buffer, len */
        if (files[fd].procdev) {
            if (files[fd].procpid == 0) {
                errno = EBADF;
                ret = 0xffff;
            } else {
                ret = procmemrw(files[fd].procpid, getoff(fd),
                    iobuf, arg2, 0);
                if (ret < 0)
                    ret = 0xffff;
                else
                    copyout(iobuf, arg1, ret);
            }
        } else if (files[fd].memdev) {
            /*
             * The memory device has no host descriptor; it serves the
             * fake image.  The position is the shared seek pointer,
             * advanced below the way a host read would be.
             */
            long pos = getoff(fd);

            if (pos < 0 || pos >= MEMSZ) {
                ret = 0;
            } else {
                ret = arg2;
                if (pos + ret > MEMSZ)
                    ret = MEMSZ - pos;
                if (memhw(pos, ret)) {
                    /* hardware: the read moves zeroes, no error */
                    memset(iobuf, 0, ret);
                    copyout(iobuf, arg1, ret);
                } else {
                    pthread_mutex_lock(&memdev->mutex);
                    copyout(&memdev->mem[pos], arg1, ret);
                    pthread_mutex_unlock(&memdev->mutex);
                }
            }
        } else if ((df = dirget(fd))) {
            ret = df->bufsize - df->offset;
            if (arg2 < ret) {
                ret = arg2;
            }
            copyout(&df->buffer[df->offset], arg1, ret);
            df->offset += ret;
        } else if (files[fd].mo) {
            ret = mread(fd, iobuf, arg2);
            /*
             * mread returns -1 (ENXIO) past the end of a raw block
             * device; that is an error, not a count, so copy out only
             * what was actually read - a copyout of 0xffff would write
             * the whole buffer over the stack.
             */
            if (ret != 0xffff)
                copyout(iobuf, arg1, ret);
        } else if (files[fd].netdev) {
            /* the network card: assemble one pushed frame */
            unsigned char hdr[4];
            int len, i, total;

            for (;;) {
                nic_poll();
                if (nic_status() & NETSTAT_RXRDY)
                    break;
                usleep(1000);
            }
            for (i = 0; i < 4; i++)
                hdr[i] = nic_data_in();
            len = hdr[2] | (hdr[3] << 8);
            total = 4 + len;
            iobuf[0] = hdr[0];
            iobuf[1] = hdr[1];
            iobuf[2] = hdr[2];
            iobuf[3] = hdr[3];
            ret = (total > arg2) ? arg2 : total;
            for (i = 4; i < total; i++) {
                unsigned char b = nic_data_in();

                if (i < ret)
                    iobuf[i] = b;
            }
            copyout(iobuf, arg1, ret);
        } else if (pids->jtty[selfgpid()] && isatty(fd)) {
            /*
             * The shell closed this job's terminal input with
             * JOBTTYOUT.  sys/tty.c's ttyread() returns at once in
             * that state, so the guest sees end of file here too.
             */
            ret = 0;
        } else {
            if ((ret = seekfile(fd)) == 0) {
                /*
                 * EINTR comes back now that the handlers do not
                 * restart.  Retry when everything pending is
                 * ignored - v6 never wakes a sleeper for an
                 * ignored signal - and hand the guest EINTR when
                 * a handler will run or the default will kill it.
                 * And copy out only what was read: this used to
                 * copyout with ret of 0xffff on a failed read.
                 */
                for (;;) {
                    if (pids->jtty[selfgpid()] && isatty(fd)) {
                        ret = 0;    /* closed while we slept */
                        break;
                    }
                    ret = read(fd, iobuf, arg2);
                    if (ret != 0xffff || errno != EINTR)
                        break;
                    if (sig_pending_action())
                        break;
                }
                if (ret != 0xffff)
                    copyout(iobuf, arg1, ret);
            }
        }
        if (ret == 0xffff) {
            ret = errno;
            carry_set();
        } else {
            addoff(fd, ret);
            if (files[fd].dt == 'r' || files[fd].dt == 'b' ||
                dirget(fd) || files[fd].mo) {
                acct_reads++;
                acct_rbytes += ret;
            }
            carry_clear();
        }
        break;

    case 4:                    /* write (hl), buffer, len */
        hw = 0;
        if (files[fd].procdev) {
            if (files[fd].procpid == 0) {
                errno = EBADF;
                ret = 0xffff;
            } else {
                copyin(iobuf, arg1, arg2);
                ret = procmemrw(files[fd].procpid, getoff(fd),
                    iobuf, arg2, 1);
                if (ret < 0)
                    ret = 0xffff;
            }
        } else if (files[fd].memdev && memhw(getoff(fd), arg2)) {
            /* the kernel drops a write into hardware, and reports it all */
            ret = arg2;
            hw = 1;
        } else if (files[fd].memdev) {
            /*
             * The memory image.  The bytes go into the shared map,
             * where a later read of the same address finds them; the
             * map ends at 64K, and a write there is at end of file
             * the way a read is.
             */
            long pos = getoff(fd);

            if (pos < 0 || pos >= MEMSZ) {
                ret = 0;
            } else {
                ret = arg2;
                if (pos + ret > MEMSZ)
                    ret = MEMSZ - pos;
                copyin(iobuf, arg1, ret);
                pthread_mutex_lock(&memdev->mutex);
                memcpy(&memdev->mem[pos], iobuf, ret);
                pthread_mutex_unlock(&memdev->mutex);
            }
        } else if (files[fd].mo) {
            if (isappend(fd) && !files[fd].mo->isdev)
                setoff(fd, files[fd].mo->size);
            copyin(iobuf, arg1, arg2);
            ret = mwrite(fd, iobuf, arg2);
        } else if (files[fd].netdev) {
            /* the network card: push the guest's frame bytes */
            int i;

            copyin(iobuf, arg1, arg2);
            for (i = 0; i < arg2; i++)
                nic_data_out(iobuf[i]);
            ret = arg2;
        } else if ((ret = seekfile(fd)) == 0) {
            copyin(iobuf, arg1, arg2);
            ret = write(fd, iobuf, arg2);
        }
        if (ret == 0xffff) {
            ret = errno;
            carry_set();
        } else {
            /*
             * An append write went to the host's end of the file
             * (the host descriptor carries O_APPEND too), so the
             * position to keep is the one the host reports, not the
             * one we added the count to.
             *
             * A write the memory device dropped into hardware moved
             * nothing, and the kernel leaves the descriptor where it
             * was; the count it reports is the one asked for.
             */
            if (!hw) {
                if (isappend(fd) && files[fd].dt == 'r' &&
                    !files[fd].noseek)
                    setoff(fd, lseek(fd, 0, SEEK_CUR));
                else
                    addoff(fd, ret);
            }
            if (files[fd].dt == 'r' || files[fd].dt == 'b' || files[fd].mo) {
                acct_writes++;
                acct_wbytes += ret;
            }
            carry_clear();
        }
        break;

    case 5:                    /* open */
        /* the unix modes and the micronix modes are compatible */
        /*
         * magic filenames 
         */
        filename = fname(fn);
        if (strcmp(fn, "/dev/console") == 0) {
            filename = "/dev/tty";
        }
        if (strcmp(fn, "/dev/mem") == 0 || strcmp(fn, "/dev/kmem") == 0) {
            /* ps reads the process table out of them; see openmem() */
            if ((ret = openmem(strcmp(fn, "/dev/kmem") == 0 ? 1 : 0)) == 0xffff) {
                if (verbose & V_ERROR)
                    message("%s: %s\n", strerror(errno), filename);
                goto lose;
            }
            goto mapfds;
        }
        if (strcmp(fn, "/dev/null") == 0) {
            /*
             * The null device (cdev 0,0).  Its kernel row is
             * nulldev/nullwrite - reads end immediately and writes
             * are thrown away - which is what the host's /dev/null
             * already does.  The shell sends background jobs here.
             */
            ret = open("/dev/null", O_RDWR);
            if (ret == 0xffff) {
                if (verbose & V_ERROR)
                    message("%s: %s\n", strerror(errno), filename);
                goto lose;
            }
            if (adoptfd(ret) < 0) {
                close(ret);
                ret = ENFILE;
                carry_set();
                break;
            }
            files[ret].dt = 'c';
            files[ret].major = 0;
            files[ret].minor = 0;
            goto mapfds;
        }
        /*
         * The network card (/dev/net, cdev 5,0): nic.c's socket face.
         * No host file behind it - the read/write path drives nic.c.
         */
        {
            char dt;
            int Maj, Min;

            if (lstat(filename, &sbuf) == 0 && S_ISLNK(sbuf.st_mode) &&
                devnum(filename, &dt, &Maj, &Min) == 0 &&
                dt == 'c' && Maj == 5) {
                ret = open("/dev/zero", O_RDONLY);  /* a placeholder fd */
                if (ret == 0xffff) {
                    if (verbose & V_ERROR)
                        message("%s: %s\n", strerror(errno), filename);
                    goto lose;
                }
                if (adoptfd(ret) < 0) {
                    close(ret);
                    ret = ENFILE;
                    carry_set();
                    break;
                }
                files[ret].dt = 'c';
                files[ret].major = 5;
                files[ret].minor = 0;
                files[ret].netdev = 1;
                files[ret].noseek = 1;
                nic_init();
                goto mapfds;
            }
        }
        /*
         * /dev/proc: char major 7.  It has no host backing file; the
         * handle is served from the shared process table and the
         * target host process, like /dev/mem is served from memdev.
         */
        {
            char dt;
            int Maj, Min;

            if (lstat(filename, &sbuf) == 0 && S_ISLNK(sbuf.st_mode) &&
                devnum(filename, &dt, &Maj, &Min) == 0 &&
                dt == 'c' && Maj == 7) {
                ret = open("/dev/zero", O_RDONLY);
                if (ret == 0xffff) {
                    if (verbose & V_ERROR)
                        message("%s: %s\n", strerror(errno), filename);
                    goto lose;
                }
                if (adoptfd(ret) < 0) {
                    close(ret);
                    ret = ENFILE;
                    carry_set();
                    break;
                }
                files[ret].dt = 'c';
                files[ret].major = 7;
                files[ret].minor = Min;
                files[ret].procdev = 1;
                files[ret].procpid = 0;
                files[ret].noseek = 1;
                goto mapfds;
            }
        }
        /*
         * A block device special file.  /dev/dja is a symlink to the
         * literal "bdev(2,0)", which is not a host file, so open the
         * image fslib would and read/write it as a device.
         */
        {
            char dt;
            int Maj, Min;

            if (devdir && lstat(filename, &sbuf) == 0 &&
                S_ISLNK(sbuf.st_mode) &&
                devnum(filename, &dt, &Maj, &Min) == 0 && dt == 'b') {
                char img[PATH_MAX];
                struct stat st;
                struct mopen *mo;
                struct super *fs;
                int lockfd;
                int writable = (arg2 & 3) != 0;

                if (devopen(Maj, Min, writable, &fs, &lockfd) < 0) {
                    if (verbose & V_ERROR)
                        message("%s: %s\n", strerror(errno), filename);
                    ret = errno;
                    carry_set();
                    break;
                }
                ret = open("/dev/zero", O_RDONLY);
                if (ret == 0xffff) {
                    closefs(fs);
                    if (lockfd >= 0)
                        close(lockfd);
                    goto lose;
                }
                if (adoptfd(ret) < 0) {
                    close(ret);
                    closefs(fs);
                    if (lockfd >= 0)
                        close(lockfd);
                    ret = ENFILE;
                    carry_set();
                    break;
                }
                mo = calloc(1, sizeof(*mo));
                mo->isdev = 1;
                mo->writable = writable;
                mo->fs = fs;
                mo->lockfd = lockfd;
                sprintf(img, "%s/bdev(%d,%d)", devdir, Maj, Min);
                mo->size = (stat(img, &st) == 0) ? st.st_size : 0;
                files[ret].dt = 'b';
                files[ret].major = Maj;
                files[ret].minor = Min;
                files[ret].mo = mo;
                goto mapfds;
            }
        }
        /*
         * A path under a mounted filesystem: read it out of the image
         * rather than the host tree.  The filesystem is reopened here, in
         * the process that will read it, since the mount only recorded the
         * device.
         */
        {
            struct resolved r;

            resolve(fn, &r);
            if (r.midx >= 0) {
                struct mopen *mo;
                struct dsknod *dp;
                struct super *fs;
                int lockfd;
                int writable = ((arg2 & 3) != 0) && !mlist[r.midx].ronly;

                if (devopen(mlist[r.midx].major, mlist[r.midx].minor,
                    writable, &fs, &lockfd) < 0) {
                    ret = errno;
                    carry_set();
                    break;
                }
                dp = namei(fs, r.rest);
                if (!dp) {
                    closefs(fs);
                    if (lockfd >= 0)
                        close(lockfd);
                    ret = ENOENT;
                    carry_set();
                    break;
                }
                mo = calloc(1, sizeof(*mo));
                mo->isdev = 0;
                mo->writable = writable;
                mo->fs = fs;
                mo->lockfd = lockfd;
                mo->ip = dp;
                mo->size = filesize(dp);
                if ((dp->d_mode & IFMT) == IFDIR)
                    msnarfdir(mo);
                ret = open("/dev/zero", O_RDONLY);
                if (ret == 0xffff) {
                    mopen_free(mo);
                    goto lose;
                }
                if (adoptfd(ret) < 0) {
                    close(ret);
                    mopen_free(mo);
                    ret = ENFILE;
                    carry_set();
                    break;
                }
                files[ret].dt = 'm';
                files[ret].mo = mo;
                goto mapfds;
            }
        }
        if (!stat(filename, &sbuf)) {
            if (S_ISDIR(sbuf.st_mode)) {
                ret = dirsnarf(filename);
                if (ret == 0xffff) {
                    ret = errno;
                    message("dirsnarf lose\n");
                    goto lose;
                }
            } else {
                ret = open(filename, (arg2 & 3) | (arg2 & 0x400));
                if (ret == 0xffff) {
                    if (verbose & V_ERROR)
                        message("%s: %s\n", strerror(errno), filename);
                    goto lose;
                }
                /* a fifo or a tty has no position to track either */
                if (adoptfd(ret) < 0) {
                    close(ret);
                    ret = ENFILE;
                    carry_set();
                    break;
                }
                files[ret].dt = 'r';
                files[ret].memdev = 0;
                devnum(filename, &files[ret].dt,
                    &files[ret].major, &files[ret].minor);
                if (files[ret].dt == 'b') {
                    files[ret].filesize = sbuf.st_size;
                }
            }
            /*
             * Both arms opened something of the host's; the guest is
             * told the number the kernel would have given it.  A
             * directory came from dirsnarf, which hands back the DIR's
             * own descriptor, so it is named the same way as the rest.
             */
          mapfds:
            /* 0x400 is O_APPEND in both the guest's and the host's
             * <fcntl.h>; the rest of what reaches here is the access
             * mode, already masked by the kernel's open. */
            setappend(ret, arg2 & 0x400);
            if ((i = mapfd(ret)) < 0) {
                dropfd(ret);
                if (files[ret].mo) {
                    mopen_free(files[ret].mo);
                    files[ret].mo = 0;
                    close(ret);
                } else if (dirget(ret))
                    dirclose(ret);
                else
                    close(ret);
                ret = EMFILE;
                carry_set();
                break;
            }
            ret = i;
            carry_clear();
        } else {
            if (verbose & V_ERROR)
                message("%s: %s\n", strerror(errno), filename);
          lose:
            ret = errno;
            carry_set();
        }
        break;

    case 6:                    /* close */
        if (files[fd].procdev) {
            procdetach(files[fd].procpid);
            files[fd].procdev = 0;
            files[fd].procpid = 0;
            close(fd);
        } else if (files[fd].mo) {
            mopen_free(files[fd].mo);
            close(fd);
            files[fd].mo = 0;
        } else if (dirget(fd)) {
            dirclose(fd);
        } else {
            close(fd);
        }
        if (fd <= MAXFILE) {
            files[fd].special = 0;
            files[fd].memdev = 0;
            files[fd].netdev = 0;
            files[fd].procdev = 0;
            files[fd].procpid = 0;
            files[fd].noseek = 0;
            dropfd(fd);
            unmapfd(gfd);
            /*
             * The kernel's r_close() calls close(u.hl) and never
             * assigns u.hl, so a successful close leaves the file
             * descriptor in hl.  Only the carry says it worked; the
             * library stub ignores the value.  Returning the previous
             * call's ret here made a tracer report a close result that
             * no program ever sees.
             */
            ret = gfd;
            carry_clear();
        } else {
            ret = EBADF;
            carry_set();
        }
        break;

    case 7:                    /* wait */
        if (verbose & V_SYS) {
            pid();
            message("wait\n");
        }
        for (;;) {
            ret = wait(&i);
            if (ret != 0xffff || errno != EINTR)
                break;
            if (sig_pending_action())
                break;
        }
        if (ret == 0xffff) {
            if (verbose & V_SYS) {
                pid();
                message("no children\n");
            }
            ret = errno;
            carry_set();
            break;
        }
        if (verbose & V_SYS) {
            pid();
            message("wait ret %x %x\n", ret, i);
        }
        if (WIFEXITED(i)) {
            z80_set_reg8(d_reg, WEXITSTATUS(i));
            z80_set_reg8(e_reg, 0);
        } else if (WIFSIGNALED(i)) {
            z80_set_reg8(d_reg, 1);
            z80_set_reg8(e_reg, WTERMSIG(i));
        } else {
            message("waitfuck %x\n", i);
        }
        /*
         * Map it before releasing it: the guest still has to be told
         * which pid died, but the child is reaped, so the slot is
         * free the moment we have read it.
         */
        i = ret;
        ret = allocpid(i);
        procfree(ret);
        freepid(i);
        carry_clear();
        break;

    case 8:                    /* creat <name> <mode> */
        if (strcmp(fn, "/dev/mem") == 0 || strcmp(fn, "/dev/kmem") == 0) {
            /*
             * dd opens its output with creat, so the memory device
             * has to be recognized here too; see openmem().
             */
            i = openmem(strcmp(fn, "/dev/kmem") == 0 ? 1 : 0);
            if (i < 0) {
                if (verbose & V_ERROR)
                    message("%s: %s\n", strerror(errno), fname(fn));
                ret = errno;
                carry_set();
                break;
            }
            ret = i;
            if ((i = mapfd(ret)) < 0) {
                dropfd(ret);
                ret = EMFILE;
                carry_set();
                break;
            }
            ret = i;
            carry_clear();
            break;
        }
        if (inmount(fn)) {
            ret = EPERM;
            carry_set();
            break;
        }
        ret = creat(filename = fname(fn), arg2);
        if (ret == 0xffff) {
            if (verbose & V_ERROR)
                message("%s: %s\n", strerror(errno), filename);
            ret = errno;
            carry_set();
        } else {
            if (adoptfd(ret) < 0) {
                close(ret);
                ret = ENFILE;
                carry_set();
                break;
            }
            /*
             * open records the device a name is; creat was skipping
             * this, so a file created through /dev/null - the way the
             * shell makes its redirects - looked like a regular file
             * to fstat and to the disk accounting.
             */
            files[ret].dt = 'r';
            files[ret].memdev = 0;
            devnum(filename, &files[ret].dt,
                &files[ret].major, &files[ret].minor);
            if ((i = mapfd(ret)) < 0) {
                dropfd(ret);
                ret = EMFILE;
                carry_set();
                break;
            }
            ret = i;
            carry_clear();
        }
        break;

    case 9:                    /* link <old> <new> */
        if (inmount(fn) || inmount(fn2)) {
            ret = EPERM;
            carry_set();
            break;
        }
        /*
         * special case code when doing a mkdir:
         * our applications put links to . and .. in the
         * directory, and we need to ignore these system calls
         */
        i = strlen(fn2);
        if ((i >= 3 && strcmp(&fn2[i - 3], "/..") == 0) ||
            (i >= 2 && strcmp(&fn2[i - 2], "/.") == 0)) {
            carry_clear();
            ret = 0;
            break;
        }
        filename = strdup(fname(fn));
        ret = link(filename, fname(fn2));
        if (ret != 0) {
            if (verbose & V_ERROR)
                message("%s: %s\n", strerror(errno), filename);
            ret = -1;
        } else {
            carry_clear();
        }
        free(filename);
        break;

    case 10:                   /* unlink <file> */
        if (inmount(fn)) {
            ret = EPERM;
            carry_set();
            break;
        }
        /*
         * special case code when doing a rmdir
         */
        i = strlen(fn);
        if ((i >= 3 && strcmp(&fn[i - 3], "/..") == 0) ||
            (i >= 2 && strcmp(&fn[i - 2], "/.") == 0)) {
            carry_clear();
            ret = 0;
            break;
        }
        ret = unlink(filename = fname(fn));
        if (ret != 0) {
            if (errno == EISDIR) {
                ret = rmdir(filename);
                if (ret == 0) {
                    carry_clear();
                    break;
                }
            }
            if (verbose & V_ERROR)
                message("%s: %s\n", strerror(errno), filename);
            ret = errno;
            carry_set();
        } else {
            carry_clear();
        }
        break;

    case 11:                   /* exec */
        /*
         * let's count our args 
         */
        i = 0;
        while (get_word(arg2 + (i * 2)))
            i++;
        argvec = malloc((i + 1) * sizeof(char *));
        i = 0;
        for (i = 0; (arg1 = get_word(arg2 + (i * 2))); i++) {
            copyin(name2, arg1, sizeof(name2));
            argvec[i] = strdup(name2);
        }
        argvec[i] = 0;
        ret = do_exec(fname(fn), fn, argvec, 0, 0);
        if (ret) {
            ret = errno;
            carry_set();
        } else {
            procsetcmd(selfgpid(), base_name(argvec[0]));
            carry_clear();
        }
        for (i = 0; argvec[i]; i++) {
            free(argvec[i]);
        }
        free(argvec);
        break;

    case 56:                   /* execve <file> <argv> <envp> */
        i = 0;
        while (get_word(arg2 + (i * 2)))
            i++;
        argvec = malloc((i + 1) * sizeof(char *));
        i = 0;
        for (i = 0; (arg1 = get_word(arg2 + (i * 2))); i++) {
            copyin(name2, arg1, sizeof(name2));
            argvec[i] = strdup(name2);
        }
        argvec[i] = 0;
        i = 0;
        if (arg3)
            while (get_word(arg3 + (i * 2)))
                i++;
        envvec = malloc((i + 1) * sizeof(char *));
        i = 0;
        if (arg3)
            for (i = 0; (arg1 = get_word(arg3 + (i * 2))); i++) {
                copyin(name2, arg1, sizeof(name2));
                envvec[i] = strdup(name2);
            }
        envvec[i] = 0;
        ret = do_exec(fname(fn), fn, argvec, envvec, 0);
        if (ret) {
            ret = errno;
            carry_set();
        } else {
            procsetcmd(selfgpid(), base_name(argvec[0]));
            carry_clear();
        }
        for (i = 0; argvec[i]; i++)
            free(argvec[i]);
        free(argvec);
        for (i = 0; envvec[i]; i++)
            free(envvec[i]);
        free(envvec);
        break;

    case 57:                   /* jobctl <pid in hl> op */
        /*
         * The guest shell stops and resumes a job here, and takes its
         * terminal input away.  JOBSTOP rides the host's stop signal:
         * an emulated process that is not running needs no scheduler
         * of its own.  JOBTTYOUT cannot be a signal - a background
         * reader must see end of file, not be stopped - so it is kept
         * in the shared table for the target's own simulator to read
         * in case 3.
         */
        if ((lpid = hostpid(fd)) < 0 || lpid == getpid()) {
            errno = ret = ESRCH;
            carry_set();
            break;
        }
        if (arg1 & JOBSTOP)
            kill(lpid, SIGSTOP);
        if (arg1 & JOBCONT)
            kill(lpid, SIGCONT);
        if (arg1 & JOBTTYOUT) {
            pids->jtty[fd] = 1;
            /* wake a read already asleep in the terminal */
            kill(lpid, SIGUSR2);
        }
        if (arg1 & JOBTTYIN)
            pids->jtty[fd] = 0;
        ret = 0;
        carry_clear();
        break;

    case 58:                   /* select <mask in hl> */
        {
            struct pollfd pfd[NOPEN];
            int gmap[NOPEN];
            unsigned short mask;
            int n, j, g, ready;

            /*
             * The guest's mask is one bit per descriptor, NOPEN bits,
             * and the answer is the readable subset.  The host's own
             * poll() is the wait; each guest bit names a host
             * descriptor through fdmap[], and only those that are
             * open are offered to the host.  A mask of only dead
             * descriptors would make poll(nfds = 0) a hang, so it
             * answers nothing instead.
             */
            mask = z80_get_reg16(hl_reg);
            n = 0;
            for (g = 0; g < NOPEN; g++) {
                if (!(mask & (1 << g)))
                    continue;
                j = hostfd(g);
                if (j < 0)
                    continue;
                pfd[n].fd = j;
                pfd[n].events = POLLIN;
                pfd[n].revents = 0;
                gmap[n] = g;
                n++;
            }
            if (n == 0) {
                ret = 0;
                carry_clear();
                break;
            }
            j = poll(pfd, n, -1);
            if (j < 0) {
                ret = -1;
                carry_set();
                break;
            }
            ready = 0;
            for (j = 0; j < n; j++)
                if (pfd[j].revents)
                    ready |= 1 << gmap[j];
            ret = ready;
            carry_clear();
            break;
        }

    case 12:                   /* chdir <ptr to name> */
        {
            char abs[PATH_MAX];
            struct resolved r;

            /*
             * again, because of chroot being privileged, we need to do
             * some pretty sleazy stuff.  A path into a mounted filesystem
             * does not exist on the host, so canonicalise it lexically and
             * check it against the mount table first.
             */
            if (*fn == '/')
                strncpy(abs, fn, sizeof(abs) - 1);
            else
                snprintf(abs, sizeof(abs), "%s/%s", curdir, fn);
            abs[sizeof(abs) - 1] = 0;
            canonpath(abs, abs);
            resolve(abs, &r);

            if (r.midx >= 0) {
                struct super *fs;
                int lockfd;
                struct dsknod *dp = mnamei(r.midx, r.rest, &fs, &lockfd);

                if (!dp) {
                    if (fs)
                        closefs(fs);
                    if (lockfd >= 0)
                        close(lockfd);
                    ret = ENOENT;
                    carry_set();
                    break;
                }
                if ((dp->d_mode & IFMT) != IFDIR) {
                    ifree(dp);
                    closefs(fs);
                    if (lockfd >= 0)
                        close(lockfd);
                    ret = ENOTDIR;
                    carry_set();
                    break;
                }
                ifree(dp);
                closefs(fs);
                if (lockfd >= 0)
                    close(lockfd);
                strcpy(curdir, abs);
                ret = 0;
                carry_clear();
                break;
            }

            sprintf(workbuf, "%s/%s", rootdir, abs);
            if (!realpath(workbuf, namebuf))
                strcpy(namebuf, workbuf);
            ret = stat(filename = namebuf, &sbuf);
            if (ret || !(S_ISDIR(sbuf.st_mode))) {
                ret = 20;
                carry_set();
            } else {
                /*
                 * we are good to go - strip out root again
                 */
                if (strncmp(namebuf, rootdir, strlen(rootdir)) == 0) {
                    strcpy(curdir, &namebuf[strlen(rootdir)]);
                } else {
                    strcpy(curdir, "");
                }
                carry_clear();
            }
        }
        break;
    case 13:                   /* time */
        i = time(0);
        z80_set_reg16(de_reg, i);
        ret = (i >> 16) & 0xffff;
        carry_clear();
        break;
    case 14:                   /* mknod <name> mode dev (dev == 0) for dir */
        if (inmount(fn)) {
            ret = EPERM;
            carry_set();
            break;
        }
        filename = fname(fn);
        switch (arg2 & IFMT) {
        case IFDIR:
            ret = mkdir(filename, arg2 & 0777);
            break;
        case IFBLK:
        case IFCHR:
            sprintf(workbuf, "%cdev(%d,%d)", 
                ((arg2 & IFMT) == IFBLK) ? 'b' : 'c',
                (arg3 >> 8) & 0xff, arg3 & 0xff);
            ret = symlink(workbuf, filename);
            message("make dev %s %s %o %x = %d\n", filename, workbuf, arg2, arg3, ret);
            break;
        default:
            ret = -1;
            errno = EIO;
        }
        if (ret == 0xffff) {
            if (verbose & V_ERROR)
                message("%s: %s\n", strerror(errno), filename);
            ret = errno;
            carry_set();
        } else {
            carry_clear();
        }
        break;

    case 15:                   /* chmod <name> <mode> */
        if (inmount(fn)) {
            ret = EPERM;
            carry_set();
            break;
        }
        filename = fname(fn);
        if (chmod(filename, arg2 & 07777) != 0) {
            ret = errno;
            carry_set();
        } else
            carry_clear();
        break;

    case 16:                   /* chown <name> <mode> */
        if (am_root) {
            carry_clear();
        } else {
            ret = EPERM;
            carry_set();
        }
        break;

    case 17:                   /* sbrk <addr> */
        /*
         * The kernel's brake() refuses a break that would come within
         * twelve bytes of the stack, and returns ENOMEM rather than
         * granting it.  Without the check the guest's heap is allowed
         * to run over its stack: make's malloc kept growing until the
         * break met the frame it was allocating from, the stack
         * overflowed, and make exited 12 with nothing to say about it.
         */
        {
            unsigned short sp = z80_get_reg16(sp_reg);

            if (arg1 > sp - 12 && brake < sp) {
                ret = ENOMEM;
                carry_set();
                break;
            }
        }
        ret = brake;
        brake = arg1;
        carry_clear();
        break;

    case 18:                   /* stat fn buf */
    case 28:                   /* fstat fd buf */
        ip = (struct statb *) iobuf;

        if (code == 28 && files[fd].mo) {
            struct mopen *mo = files[fd].mo;

            if (mo->isdev) {
                memset(ip, 0, sizeof(*ip));
                ip->d.d_mode = IFBLK | 0600;
                ip->d.d_addr[0] = ((files[fd].major & 0xff) << 8) |
                    (files[fd].minor & 0xff);
                ip->d.d_size0 = mo->size >> 16;
                ip->d.d_size1 = mo->size & 0xffff;
            } else {
                dsktostatb(mo->ip, ip, ((struct i_node *)mo->ip)->inum);
            }
            copyout(iobuf, arg1, 36);
            ret = 0;
            carry_clear();
            break;
        }
        if (code == 18) {
            struct resolved r;

            resolve(fn, &r);
            if (r.midx >= 0) {
                struct super *fs;
                int lockfd;
                struct dsknod *dp = mnamei(r.midx, r.rest, &fs, &lockfd);

                if (!dp) {
                    if (fs)
                        closefs(fs);
                    if (lockfd >= 0)
                        close(lockfd);
                    ret = ENOENT;
                    carry_set();
                    break;
                }
                dsktostatb(dp, ip, ((struct i_node *)dp)->inum);
                ifree(dp);
                closefs(fs);
                if (lockfd >= 0)
                    close(lockfd);
                copyout(iobuf, arg2, 36);
                ret = 0;
                carry_clear();
                break;
            }
        }

        if (code == 28) {
            ret = fstat(fd, &sbuf);
            if ((df = dirget(fd))) {
                sbuf.st_size = df->end;
            }
            arg2 = arg1;
            if ((files[fd].dt == 'c') || (files[fd].dt == 'b')) {
                files[fd].filesize = sbuf.st_size;
                sbuf.st_mode &= ~S_IFMT;
                sbuf.st_mode |=
                    (files[fd].dt == 'c') ? S_IFCHR : S_IFBLK;
                ip->d.d_addr[0] = ((files[fd].major & 0xff) << 8) | 
                    (files[fd].minor & 0xff);
            }
        } else {
            // hexdump(fn, strlen(fn));
            filename = fname(fn);
            // ret = stat(filename, &sbuf);
            for (i = 0; rootdir[i] == filename[i]; i++)
                ;
            if (strcmp(&filename[i], "/..") == 0) {
                filename[i+2] = '\0';
            }
            ret = lstat(filename, &sbuf);
            if (ret) {
                if (verbose & V_ERROR)
                    message("%s: %s\n", strerror(errno), filename);
            }
        }
        if (ret) {
            ret = errno;
            carry_set();
            break;
        }

        if (sbuf.st_ino == rootinode) {
            ip->inum = 2;
        } else {
            ip->inum = allocinum(sbuf.st_ino);
            if (ip->inum == 2) ip->inum = 1;
        }
        ip->dev = sbuf.st_dev;
        ip->d.d_nlink = sbuf.st_nlink;
        ip->d.d_uid = sbuf.st_uid;
        ip->d.d_gid = sbuf.st_gid;
        ip->d.d_atime = swizzle(sbuf.st_atime);
        ip->d.d_mtime = swizzle(sbuf.st_mtime);
        ip->d.d_mode = (sbuf.st_mode & 07777) | /* IALLOC | */
            ((sbuf.st_size > (8 * 512)) ? ILARG : 0);
        switch (sbuf.st_mode & S_IFMT) {
        case S_IFDIR:
            /*
             * windows subsystem for linux returns a busted directory size
             * we need to actually count the freaking directory entries and
             * multiply by 16.  what a lose
             */
            ip->d.d_mode |= IFDIR;
            if (code != 28) {
                DIR *dp;
                sbuf.st_size = 0;
                dp = opendir(filename);
                while (readdir(dp)) {
                    sbuf.st_size += 16;
                }
                closedir(dp);
            }
            break;
        case S_IFREG:
            break;
        case S_IFLNK:
            {
            char dt; int Maj, Min;
            if ((ret = devnum(filename, &dt, &Maj, &Min)) != 0) {
                carry_set();
                break;
            }
            ip->d.d_addr[0] = ((Maj & 0xff) << 8) | (Min & 0xff);
            ip->d.d_mode |= ((dt == 'c') ? IFCHR : IFBLK);
            }
            break;
        case S_IFCHR:
            ip->d.d_mode |= IFCHR;
            break;
        case S_IFBLK:
            ip->d.d_mode |= IFBLK;
            break;
        default:
            break;
        }
        ip->d.d_size0 = sbuf.st_size >> 16;
        ip->d.d_size1 = sbuf.st_size & 0xffff;
        // ip->mode = sbuf.st_mode;
        copyout(iobuf, arg2, 36);
        if (verbose & V_DATA) {
            dumpmem(&dis_byte, arg2, 36);
        }
        carry_clear();
        break;

    case 19:                   /* seek fd where mode */
        if ((fd < 0) || (fd > MAXFILE)) {
            ret = EBADF;
            carry_set();
            break;
        }
        /*
         * A pipe has no position, and the kernel refuses it before it
         * looks at the arguments at all:
         *
         *      if (fp->mode & PIPE) {
         *          u.error = ESPIPE;
         *          return;
         *      }
         *
         * Only a pipe.  A tty is not refused - the kernel sets rwptr
         * on it and lets it mean nothing - so this asks the host what
         * the descriptor actually is rather than going by noseek,
         * which covers ttys too.  It catches an inherited pipe as
         * well as one of our own making, which is right: a guest
         * whose stdin is the far end of a pipe has a pipe.
         */
        if (!fstat(fd, &sbuf) && S_ISFIFO(sbuf.st_mode)) {
            ret = ESPIPE;
            carry_set();
            break;
        }
        if (arg2 % 3) {
            i = (short) arg1;
        } else {
            i = (unsigned short) arg1;
        }
        if (arg2 > 2) {
            i *= 512;
            arg2 -= 3;
        }
        if ((df = dirget(fd))) {
            switch (arg2) {
            case 0:
                break;
            case 1:
                i += df->offset;
                break;
            case 2:
                i += df->end;
                break;
            }
            /*
             * Before the start of the file is an error, not a
             * position: the kernel leaves rwptr alone and returns
             * EINVAL, so the seek has to fail without moving
             * anything.  We used to store the negative and carry on.
             */
            if (i < 0) {
                ret = EINVAL;
                carry_set();
                break;
            }
            df->offset = i;
        } else if (files[fd].mo) {
            switch (arg2) {
            case 0:
                break;
            case 1:
                i += getoff(fd);
                break;
            case 2:
                i += files[fd].mo->size;
                break;
            }
            if (i < 0) {
                ret = EINVAL;
                carry_set();
                break;
            }
            setoff(fd, i);
        } else {
            switch (arg2) {
            case 0:
                break;
            case 1:
                i += getoff(fd);
                break;
            case 2:
                fstat(fd, &sbuf);
                i += sbuf.st_size;
                break;
            }
            if (i < 0) {
                ret = EINVAL;
                carry_set();
                break;
            }
            setoff(fd, i);
        }
//message("seek fd %d to %d\n", fd, i);
        /*
         * The new position comes back as HL':HL - high word in the
         * shadow bank's HL, low word in HL.  r_seek in sys/reg.c does
         * it, and it is the shape the compiler already returns a long
         * in, so libu's seekraw stub is a bare ret.  DE is untouched:
         * it is the frame pointer of every Whitesmiths binary, and
         * seek's original returned nothing at all, so their lseek is
         * not written to save it.  Both halves are set here rather
         * than left over from whatever ran before, since a program can
         * now ask where it is instead of guessing through lseek.
         *
         * The shared pointer is still the one that gets moved, and
         * still the only place the true position exists: two fds from
         * a dup name one fp->rwptr, and that is what SEEK_CUR above
         * adds to.
         */
        ret = i & 0xffff;
        z80_set_reg16(hl1_reg, (i >> 16) & 0xffff);
        carry_clear();
        break;

    case 20:                   /* getpid */
        ret = allocpid(getpid());
        carry_clear();
        break;

    case 21:                   /* mount */
        {
            char dt;
            int Maj, Min;
            struct super *fs;
            int lockfd;
            char abs[PATH_MAX];
            int i;
            int ronly = arg3;

            if (!devdir) {
                ret = ENODEV;
                carry_set();
                break;
            }
            filename = fname(fn);
            if (lstat(filename, &sbuf) != 0 ||
                !S_ISLNK(sbuf.st_mode) ||
                devnum(filename, &dt, &Maj, &Min) != 0 || dt != 'b') {
                ret = ENOTBLK;
                carry_set();
                break;
            }
            if (mfind(Maj, Min) >= 0) {
                ret = EBUSY;
                carry_set();
                break;
            }
            /* the mount point must be a host directory */
            filename = fname(fn2);
            if (stat(filename, &sbuf) != 0 || !S_ISDIR(sbuf.st_mode)) {
                ret = ENOTDIR;
                carry_set();
                break;
            }
            /* the canonical guest path of the mount point */
            if (*fn2 == '/')
                strncpy(abs, fn2, sizeof(abs) - 1);
            else
                snprintf(abs, sizeof(abs), "%s/%s", curdir, fn2);
            abs[sizeof(abs) - 1] = 0;
            canonpath(abs, abs);

            for (i = 0; i < NMOUNT; i++)
                if (!mlist[i].used)
                    break;
            if (i == NMOUNT) {
                ret = EBUSY;
                carry_set();
                break;
            }

            /*
             * Open the device just far enough to prove it holds a
             * filesystem, then let it go: the table records the device,
             * and every later access reopens the image in the process
             * that will read it.  The open is the same one the kernel
             * makes - bopen(dev, !ronly) - so a read-write mount of a
             * write-protected device fails here, where the kernel fails
             * it, and the mount command's read-only retry has something
             * to catch.
             */
            if (devopen(Maj, Min, !ronly, &fs, &lockfd) < 0) {
                if (verbose & V_ERROR)
                    message("%s: %s\n", strerror(errno), fn);
                ret = errno;
                carry_set();
                break;
            }
            closefs(fs);
            if (lockfd >= 0)
                close(lockfd);
            mlist[i].used = 1;
            mlist[i].major = Maj;
            mlist[i].minor = Min;
            strncpy(mlist[i].mpath, abs, PATH_MAX - 1);
            mlist[i].mpath[PATH_MAX - 1] = 0;
            mlist[i].ronly = ronly;
            ret = 0;
            carry_clear();
        }
        break;

    case 22:                   /* umount */
        {
            char dt;
            int Maj, Min;
            int i;

            filename = fname(fn);
            if (lstat(filename, &sbuf) != 0 ||
                !S_ISLNK(sbuf.st_mode) ||
                devnum(filename, &dt, &Maj, &Min) != 0 || dt != 'b') {
                ret = ENOTBLK;
                carry_set();
                break;
            }
            if ((i = mfind(Maj, Min)) < 0) {
                ret = EINVAL;
                carry_set();
                break;
            }
            memset(&mlist[i], 0, sizeof(mlist[i]));
            ret = 0;
            carry_clear();
        }
        break;

    case 23:                   /* setuid */
        ret = EPERM;
        carry_set();
        break;

    case 24:                   /* getuid */
        ret = getuid();
        if (am_root)
            ret = 0;
        carry_clear();
        break;

    case 25:                   /* stime */
        ret = EPERM;
        carry_set();
        break;

    case 26:                    /* ptrace removed; /dev/proc is the interface */
        ret = EINVAL;
        carry_set();
        break;

    case 27:                    /* alarm */
        ret = alarm(fd);
        carry_clear();
        break;

    case 29: {                  /* pause */
        /*
         * Sleep until a signal is scheduled.  The emulate loop, which
         * is what enters a handler, cannot run while we are blocked
         * here, so the signal stays pending in signalled and is
         * delivered as soon as this call returns.
         */
        sigset_t mask, oldmask;

        sigfillset(&mask);
        sigprocmask(SIG_BLOCK, &mask, &oldmask);
        while (!signalled)
            sigsuspend(&oldmask);
        sigprocmask(SIG_SETMASK, &oldmask, 0);
        ret = 0;
        carry_clear();
        break;
    }

    case 31:                   /* stty */
        if (verbose & V_SYS) {
            tty_dump("stty", arg1);
        }
        tcgetattr(fd, &ti);
        settimode(get_word(arg1 + 4));
        ti.c_cc[VERASE] = get_byte(arg1 + 2);
        ti.c_cc[VKILL] = get_byte(arg1 + 3);
        if (verbose & V_SYS) {
            ti_dump();
        }
        tcsetattr(fd, TCSANOW, &ti);
        carry_set();
        carry_clear();
        break;

    case 32:                   /* gtty */
        if (tcgetattr(fd, &ti)) {
            // perror("gtty"); 
            ret = ENOTTY;
            carry_set();
            break;
        }
        i = 0;
        if (!(ti.c_iflag & ISTRIP))
            i |= 040000;
        if (ti.c_iflag & ICRNL)
            i |= 020;
        if (ti.c_lflag & ECHO)
            i |= 010;
        if (!(ti.c_lflag & ICANON))
            i |= 040;
        if (ti.c_oflag & TABDLY)
            i |= 002;

        put_byte(arg1, ti.c_ispeed);
        put_byte(arg1 + 1, ti.c_ospeed);
        put_byte(arg1 + 2, ti.c_cc[VERASE]);
        put_byte(arg1 + 3, ti.c_cc[VKILL]);
        put_word(arg1 + 4, i);
        if (verbose & V_SYS) {
            tty_dump("gtty", arg1);
            // ti_dump();
        }
        ret = 0;
        carry_clear();
        break;

    case 33:                   /* access <name> <mode> */
        if (inmount(fn)) {
            struct resolved r;
            struct super *fs;
            int lockfd;
            struct dsknod *dp;

            resolve(fn, &r);
            dp = mnamei(r.midx, r.rest, &fs, &lockfd);
            if (dp) {
                ifree(dp);
                closefs(fs);
                if (lockfd >= 0)
                    close(lockfd);
                ret = 0;
                carry_clear();
            } else {
                if (fs)
                    closefs(fs);
                if (lockfd >= 0)
                    close(lockfd);
                ret = ENOENT;
                carry_set();
            }
            break;
        }
        /*
         * A block device is accessible whether or not the host can see it:
         * the symlink it names has no host target, but we can open the image.
         */
        {
            char dt;
            int Maj, Min;

            filename = fname(fn);
            if (devdir && lstat(filename, &sbuf) == 0 &&
                S_ISLNK(sbuf.st_mode) &&
                devnum(filename, &dt, &Maj, &Min) == 0 && dt == 'b') {
                ret = 0;
                carry_clear();
                break;
            }
        }
        i = 0;
        if (arg2 & 4)
            i |= R_OK;
        if (arg2 & 2)
            i |= W_OK;
        if (arg2 & 1)
            i |= X_OK;
        ret = access(fname(fn), i);
        if (ret == 0xffff) {
            ret = errno;
            carry_set();
        } else {
            carry_clear();
        }
        break;

    case 34:                   /* nice */
        carry_clear();
        break;

    case 35:                   /* sleep */
        sleep(fd);
        carry_clear();
        break;

    case 36:                   /* sync */
        carry_clear();
        break;

    case 37:                   /* kill <pid in hl> signal */
        /*
         * This was a stub that did nothing but set carry, so nothing
         * in the guest could ever signal anything - which is why the
         * trampolines in libu/_signal.s had never once run.
         *
         * Both numbers are the guest's: the signal is its own, and
         * the pid is the one we handed out rather than any linux
         * process.  sys/sig.c is the authority for what happens to
         * them, and it is not simply the host's kill.
         */
        i = hostsig(arg1);
        if (i < 0) {
            errno = ret = EINVAL;
            carry_set();
            break;
        }
        if (fd == 0) {
            /*
             * The kernel sends this one to killall(u.p->tty), every
             * process sharing the controlling tty - the caller
             * included, which is the only way a process here can
             * signal itself.  The host's process group is the
             * closest thing we have to that tty, and it means the
             * caller too, so 0 goes through as 0.
             */
            lpid = 0;
        } else if ((lpid = hostpid(fd)) < 0) {
            errno = ret = ESRCH;
            carry_set();
            break;
        } else if (lpid == getpid()) {
            /*
             * "p != u.p" in kill(): a process named by its own pid
             * is refused, and told the process does not exist.  The
             * man page says a process can never kill itself and the
             * kernel means it, so we have to answer the same way
             * rather than let the host deliver it.
             */
            errno = ret = ESRCH;
            carry_set();
            break;
        }
        if (i == 0) {
            /*
             * The existence probe.  sys/sig.c asks that the process
             * still be ALIVE, and exit() has cleared ALIVE by the
             * time a child is a zombie - so a finished job is gone
             * as far as the shell is concerned.  The host still
             * calls the unreaped zombie alive, so look at its state;
             * waitid(WNOWAIT) would say the same but answers EINVAL
             * in this 32-bit program, and /proc reaps nothing, so
             * the guest's wait() can still collect the status.
             */
            if (hostexited(lpid)) {
                errno = ret = ESRCH;
                carry_set();
                break;
            }
        }
        if (kill(lpid, i) < 0) {
            ret = errno;
            carry_set();
            break;
        }
        ret = 0;
        carry_clear();
        break;

    case 41:
        ret = dup(fd);
        if (ret == 0xffff) {
            ret = errno;
            carry_set();
        } else {
            /*
             * The whole of what dup means: another descriptor naming
             * the same open file, and so the same position.  Copying
             * the record copies which slot it names; the count says
             * two descriptors now name it.
             */
            files[ret] = files[fd];
            fhold(files[ret].ofile);
            if ((i = mapfd(ret)) < 0) {
                dropfd(ret);
                close(ret);
                ret = EMFILE;
                carry_set();
                break;
            }
            ret = i;
            carry_clear();
        }
        break;

    case 42:
        if ((i = pipe(p))) {
            ret = errno;
            carry_set();
        } else {
            /*
             * Two descriptors or neither: a guest with one slot left
             * cannot have half a pipe.
             */
            if ((adoptfd(p[0]) < 0) || (adoptfd(p[1]) < 0)) {
                dropfd(p[0]);
                dropfd(p[1]);
                close(p[0]);
                close(p[1]);
                ret = ENFILE;
                carry_set();
                break;
            }
            if ((ret = mapfd(p[0])) < 0) {
                dropfd(p[0]);
                dropfd(p[1]);
                close(p[0]);
                close(p[1]);
                ret = EMFILE;
                carry_set();
                break;
            }
            if ((i = mapfd(p[1])) < 0) {
                unmapfd(ret);
                dropfd(p[0]);
                dropfd(p[1]);
                close(p[0]);
                close(p[1]);
                ret = EMFILE;
                carry_set();
                break;
            }
            z80_set_reg16(de_reg, i);
            carry_clear();
        }
        break;

    case 43:                   /* times */
        /*
         * tms_utime is this process's own cycles; tms_cutime is the
         * shared running total, which a caller differences across a
         * fork/wait to see its child's cycles.  There is no separate
         * system time in the simulator.
         */
        put_long(arg1, (unsigned long)(sim_cycles - cyc_base));
        put_long(arg1 + 4, 0);
        put_long(arg1 + 8, (unsigned long)*shared_cycles);
        put_long(arg1 + 12, 0);
        ret = 0;
        carry_clear();
        break;

    case 45: {                 /* dup2(fd, fd2) */
        int target = arg1;      /* a guest descriptor, not translated */

        /*
         * fd has already been translated and checked.  fd2 is a
         * number, not an open file: the kernel accepts any slot below
         * NOPEN and closes whatever was there.  Doing the host dup
         * first is what makes a failure leave the target untouched.
         */
        if (target < 0 || target >= NOPEN) {
            ret = EBADF;
            carry_set();
            break;
        }
        if (gfd == target) {    /* the kernel makes this a no-op */
            ret = target;
            carry_clear();
            break;
        }
        if ((i = dup(fd)) < 0) {
            ret = errno;
            carry_set();
            break;
        }
        files[i] = files[fd];
        fhold(files[i].ofile);
        if (fdmap[target] >= 0) {
            dropfd(fdmap[target]);
            close(fdmap[target]);
        }
        fdmap[target] = i;
        ret = target;
        carry_clear();
        break;
    }

    case 46: {                 /* ftruncate fd length */
        unsigned long length = ((unsigned long)arg2 << 16) | arg1;

        /*
         * length is the two descriptor words - low in arg1, high in
         * arg2 - which is how r_ftruncate puts them back together.
         * The kernel truncates only down: a length at or past the
         * current size is a no-op, and the host's ftruncate would grow
         * a short file out to length, so a growing length is never
         * handed to it.
         */
        if (fstat(fd, &sbuf) < 0) {
            ret = errno;
            carry_set();
            break;
        }
        if (!S_ISREG(sbuf.st_mode)) {
            ret = EINVAL;
            carry_set();
            break;
        }
        if (length >= (unsigned long)sbuf.st_size) {
            ret = 0;
            carry_clear();
            break;
        }
        if (ftruncate(fd, length) < 0) {
            ret = errno;
            carry_set();
        } else {
            ret = 0;
            carry_clear();
        }
        break;
    }

    case 48:                   /* set signal handler */
        if (arg1 > 15) {
            message("signal %d out of range\n", arg1);
            carry_set();
            ret = -1;
            arg1 = 0;
            break;
        }
        ret = signal_handler[arg1];
        /*
         * One slot per signal, as u.p->slist is.  This used to be
         * set only for the signals with a host signal behind them,
         * which left MEMF (11) with no handler to deliver to even
         * though the program had installed one.
         */
        if (arg1)
            signal_handler[arg1] = arg2;

        i = 0;
        switch (arg1) {
        case 2:                // interrupt
            signal_handler[2] = arg2;
            handler = int_handler;
            i = SIGINT;
            break;
        case 3:                // quit
            i = SIGQUIT;
            signal_handler[3] = arg2;
            handler = quit_handler;
            break;
        case 6:                // bg
            signal_handler[6] = arg2;
            i = SIGTSTP;
            handler = bg_handler;
            break;
        case 7:                // termio
            set_itv_usec(0);
            set_alarm();
            signal_handler[7] = arg2;
            i = SIGALRM;
            handler = alarm_handler;
            if (arg2 > 1) {
                set_itv_usec(200 * 1000);
                set_alarm();
            }
            break;
        case 14:               // alarm
            signal_handler[14] = arg2;
            i = SIGALRM;
            handler = galarm_handler;
            break;
        default:

#ifdef notdef
            if ((arg2 != 0) && (arg2 != 1)) {
                message("unimplemented signal %s %x\n",
                    signame[arg1], arg2);
            }
#endif

            break;
        }
        /*
         * Interrupt and quit never leave our hands: the host handler
         * stays int_handler/quit_handler whatever the disposition,
         * and the emulate loop reads signal_handler[] to deliver,
         * drop, or die.  The others still map 0 and 1 onto the host
         * default and ignore, as before.
         */
        if (((arg2 == 0) || (arg2 == 1))
            && i != SIGINT && i != SIGQUIT) {
            handler = arg2 ? SIG_IGN : SIG_DFL;

#ifdef notdef
            if (verbose & V_SYS) {
                pid();
                message("signal %s %s\n", signame[arg1],
                    arg2 ? "ignore" : "default");
            }
        } else if (verbose & V_SYS) {
            pid();
            message("signal %s %x\n",
                signame[arg1], signal_handler[arg1]);
#endif
        }
        if (i) {
            if (handler == SIG_IGN || handler == SIG_DFL)
                signal(i, handler);
            else
                catchsig(i, handler);
        }
        carry_clear();
        break;

    case 49:                   /* mkdir <name> <mode> */
        if (inmount(fn)) {
            ret = EPERM;
            carry_set();
            break;
        }
        filename = fname(fn);
        omask = umask(0);
        ret = mkdir(filename, arg2 & 0777);
        umask(omask);
        if (ret != 0) {
            if (verbose & V_ERROR)
                message("%s: %s\n", strerror(errno), filename);
            ret = errno;
            carry_set();
        } else {
            ret = 0;
            carry_clear();
        }
        break;

    case 50:                   /* rmdir <name> */
        if (inmount(fn)) {
            ret = EPERM;
            carry_set();
            break;
        }
        filename = fname(fn);
        if (rmdir(filename) != 0) {
            if (verbose & V_ERROR)
                message("%s: %s\n", strerror(errno), filename);
            ret = (errno == ENOTEMPTY) ? MNIX_ENOTEMPTY : errno;
            carry_set();
        } else {
            ret = 0;
            carry_clear();
        }
        break;

    case 54:                    /* ioctl(fd, CDBCMD, &req): run a command block */
        /*
         * The DJ/DMA board's own instructions, run against the raw image.
         * The block is a program (SETDMA, a SREAD or SWRITE, a HALT - or
         * STATUS / MEMREAD for the geometry), and this walks it the way the
         * board would, moving the data phase in and out of the guest's
         * buffer.  opcodes: 0x20 SREAD, 0x21 SWRITE, 0x22 STATUS, 0x23
         * SETDMA, 0x25 HALT, 0xa0 MEMREAD.
         *
         * The guest's struct cdb has a 26-byte command block, and the
         * fields after it are at fixed offsets: len at 26, count at 28,
         * flags at 30, buf at 32, hole at 34.  The block was sixteen
         * bytes when the HD-DMA's was the widest; the DJ-DMA's format
         * program is seventeen, so the structure grew and these offsets
         * moved with it.
         */
    {
        unsigned short cb;      /* the guest's struct cdb */
        int clen, ccount, chole;
        unsigned short cbuf;    /* the guest's data buffer */
        int pc, cyl, head, sec, slc, n;
        int cyls, heads, spt, secsize;
        unsigned char row[16];
        char cmdbuf[26];
        char secbuf[512];

        if (files[fd].procdev) {
            struct regs r;
            int gp, lpid;

            switch (arg1) {
            case PIOCATTACH:
                if (files[fd].procpid) {
                    ret = EBUSY;
                    carry_set();
                    break;
                }
                gp = get_word(arg2);
                if (procattach(gp) < 0) {
                    ret = errno;
                    carry_set();
                    break;
                }
                files[fd].procpid = gp;
                ret = 0;
                carry_clear();
                break;
            case PIOCDETACH:
                if (!files[fd].procpid) {
                    ret = EINVAL;
                    carry_set();
                    break;
                }
                procdetach(files[fd].procpid);
                files[fd].procpid = 0;
                ret = 0;
                carry_clear();
                break;
            case PIOCGETREGS:
                if (!files[fd].procpid ||
                    procgetregs(files[fd].procpid, &r) < 0) {
                    ret = errno ? errno : EIO;
                    carry_set();
                    break;
                }
                copyout((byte *)&r, arg2, sizeof r);
                ret = 0;
                carry_clear();
                break;
            case PIOCSETREGS:
                if (!files[fd].procpid) {
                    ret = EBADF;
                    carry_set();
                    break;
                }
                copyin((byte *)&r, arg2, sizeof r);
                if (procsetregs(files[fd].procpid, &r) < 0) {
                    ret = errno;
                    carry_set();
                    break;
                }
                ret = 0;
                carry_clear();
                break;
            case PIOCKILL:
                if (!files[fd].procpid ||
                    (lpid = hostpid(files[fd].procpid)) < 0) {
                    ret = ESRCH;
                    carry_set();
                    break;
                }
                kill(lpid, SIGKILL);
                files[fd].procpid = 0;
                ret = 0;
                carry_clear();
                break;
            case PIOCEXEC:
                if (!files[fd].procpid) {
                    ret = EBADF;
                    carry_set();
                    break;
                }
                trace_exec[0] = 1;
                ret = 0;
                carry_clear();
                break;
            case PIOCSYSCALL:
            case PIOCSYSSTOP:
            case PIOCFORK:
                {
                    int sslot = procslot(files[fd].procpid);

                    if (!files[fd].procpid || sslot < 0) {
                        ret = EBADF;
                        carry_set();
                        break;
                    }
                    if (arg1 == PIOCSYSCALL) {
                        trace_syscall[sslot] = get_word(arg2) ? 1 : 0;
                        if (!trace_syscall[sslot])
                            trace_sysstop[sslot] = 0;
                        ret = 0;
                        carry_clear();
                    } else if (arg1 == PIOCFORK) {
                        trace_fork[sslot] = get_word(arg2) ? 1 : 0;
                        ret = 0;
                        carry_clear();
                    } else {
                        put_word(arg2, trace_sysstop[sslot]);
                        ret = 0;
                        carry_clear();
                    }
                }
                break;
            case PIOCRUN:
                if (!files[fd].procpid) {
                    ret = EBADF;
                    carry_set();
                    break;
                }
                if (procrunsolo(files[fd].procpid) < 0) {
                    ret = errno;
                    carry_set();
                    break;
                }
                ret = 0;
                carry_clear();
                break;
            case PIOCWAIT:
                if (procwaitany(arg2) < 0) {
                    ret = errno;
                    carry_set();
                    break;
                }
                ret = 0;
                carry_clear();
                break;
            case PIOCSTEP:
            case PIOCCONT:
                if (!files[fd].procpid) {
                    ret = EBADF;
                    carry_set();
                    break;
                }
                if (proctrace(files[fd].procpid, arg1 == PIOCSTEP) < 0) {
                    ret = errno;
                    carry_set();
                    break;
                }
                ret = 0;
                carry_clear();
                break;
            default:
                ret = ENOTTY;
                carry_set();
                break;
            }
            break;
        }

        /*
         * The terminal's two requests, which is what gtty and stty
         * send now that the library moved them onto ioctl.  The
         * kernel answers them in cioctl(); without them here the
         * guest sees ENOTTY and an interactive shell stops being
         * interactive.
         */
        if (arg1 == 0x7401) {           /* TIOCGETA */
            if (tcgetattr(fd, &ti)) {
                ret = ENOTTY;
                carry_set();
                break;
            }
            i = 0;
            if (!(ti.c_iflag & ISTRIP))
                i |= 040000;
            if (ti.c_iflag & ICRNL)
                i |= 020;
            if (ti.c_lflag & ECHO)
                i |= 010;
            if (!(ti.c_lflag & ICANON))
                i |= 040;
            if (ti.c_oflag & TABDLY)
                i |= 002;
            put_byte(arg2, ti.c_ispeed);
            put_byte(arg2 + 1, ti.c_ospeed);
            put_byte(arg2 + 2, ti.c_cc[VERASE]);
            put_byte(arg2 + 3, ti.c_cc[VKILL]);
            put_word(arg2 + 4, i);
            ret = 0;
            carry_clear();
            break;
        }
        if (arg1 == 0x7402) {           /* TIOCSETA */
            if (tcgetattr(fd, &ti)) {
                ret = ENOTTY;
                carry_set();
                break;
            }
            settimode(get_word(arg2 + 4));
            ti.c_cc[VERASE] = get_byte(arg2 + 2);
            ti.c_cc[VKILL] = get_byte(arg2 + 3);
            tcsetattr(fd, TCSANOW, &ti);
            ret = 0;
            carry_clear();
            break;
        }

        if (arg1 != 0) {        /* CDBCMD is the only request */
            ret = ENOTTY;
            carry_set();
            break;
        }

        cb = arg2;
        copyin(cmdbuf, cb, 26);
        clen = get_word(cb + 26);
        ccount = get_word(cb + 28);
        /* cflags at cb+30, not read here: the opcode says which way */
        cbuf = get_word(cb + 32);
        chole = get_word(cb + 34);

        if (!files[fd].mo ||
            rawgeom(files[fd].mo->fs, &cyls, &heads, &spt, &secsize) < 0) {
            ret = ENODEV;
            carry_set();
            break;
        }

        for (pc = 0; pc < clen; ) {
            switch (cmdbuf[pc] & 0xff) {
            case 0x23:          /* SETDMA - the sim moves the data itself */
                pc += 4;
                break;
            case 0x20:          /* SREAD */
            case 0x21: {        /* SWRITE */
                int linear;

                cyl = cmdbuf[pc + 1] & 0xff;
                sec = cmdbuf[pc + 2] & 0xff;
                head = (sec & 0x80) ? 1 : 0;    /* VERSO */
                sec &= 0x7f;
                linear = cyl * (spt * heads) + head * spt + (sec - 1);
                if ((cmdbuf[pc] & 0xff) == 0x20) {
                    readblk(files[fd].mo->fs,
                        secinv(files[fd].mo->fs, linear), secbuf);
                    copyout(secbuf, cbuf, secsize);
                } else {
                    copyin(secbuf, cbuf, secsize);
                    writeblk(files[fd].mo->fs,
                        secinv(files[fd].mo->fs, linear), secbuf);
                }
                cmdbuf[pc + 4] = 0x40;  /* OKSTAT */
                pc += 5;
                break;
            }
            case 0x22:          /* STATUS -> slc at +3, answer at +5 */
                for (slc = 0; (128 << slc) < secsize; slc++)
                    ;
                cmdbuf[pc + 3] = slc;
                cmdbuf[pc + 5] = 0x40;
                pc += 6;
                break;
            case 0xa0:          /* MEMREAD: the drive's DJTAB row */
                n = cmdbuf[pc + 4] & 0xff;
                memset(row, 0, sizeof row);
                row[0] = cyls + 1;       /* the board counts past the last */
                row[9] = spt * heads;    /* sectors to a cylinder */
                if (n > sizeof row)
                    n = sizeof row;
                copyout(row, cbuf, n);
                pc += 8;
                break;
            case 0x25:          /* HALT */
                cmdbuf[pc + 1] = 0x40;
                pc += 2;
                break;
            default:
                cmdbuf[pc] = 0x40;   /* leave an answer so the walk ends */
                pc = clen;
                break;
            }
        }

        copyout(cmdbuf, cb, 26);
        ret = 0;
        carry_clear();
        break;
    }
    case 55:                   /* reboot */
        /*
         * Only root reaches here on real hardware; usersim is
         * single-user and keeps no buffer cache, so there is nothing
         * to sync.  The reboot syscall halts the machine, not just the
         * process that made the call, so end every live guest process
         * and then this one.
         */
        message("micronix: reboot: system halted\n");
        haltall();
        exit(0);
        /*NOTREACHED*/
        break;
    default:
        pid();
        message("unrecognized syscall %d %x\n", code, code);
        ret = EINVAL;
        carry_set();
        break;
    }

  sysdone:
    /* if the system call failed, and we want a breakpoint */
    if ((z80_get_reg8(f_reg) & 1) && (verbose & V_SFAIL)) {
        breakpoint = 1;
    }

    z80_set_reg16(hl_reg, ret);

    /* write for 0 bytes */
    if ((code == 4) && (arg2 == 0)) {
        goto nolog2;
    }
    if ((verbose & V_SYS) && (!(sp->flag & SF_SMALL) || (verbose & V_ASYS))) {
        if ((code == 2) && (ret == 0)) {
            message("\n%d: fork() ", mypid);
        }
        if (z80_get_reg8(f_reg) & 1) {
            message(" = %04x %d %s\n", ret, errno, strerror(errno));
        } else {
            message(" = %04x\n", ret);
        }
    }
  nolog2:
    if ((verbose & V_DATA) && (sp->flag & SF_BUF)) {
        dumpmem(&dis_byte, arg1, ret);
        fflush(stdout);
    }
    z80_set_reg16(pc_reg, pop());
    z80_set_reg8(status_reg, 0);
    verbose = savemode;
    if ((verbose & V_SYS) && (z80_get_reg16(hl_reg) == 0xffff)) {
        message("code = %d\n", code);
        dumpcpu();
    }
    /*
     * The syscall has returned: pc is back on the caller's side and hl
     * holds the result (and the carry the error).  There is no stop
     * here.  A tracing program that wants the result sets a HALT
     * breakpoint at the return address; the next HALT enters this
     * function with pc != 8, and the top of the function stops there.
     */
}
