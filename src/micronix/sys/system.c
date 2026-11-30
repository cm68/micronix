/*
 * System call table
 *
 * sys/system.c 
 * Changed: <2022-01-04 10:53:40 curt>
 */
#include <types.h>
#include <sys/sys.h>
#include <sys/proc.h>
#include <sys/signal.h>
#include <errno.h>
extern void brake(INT16);
extern void chdir(UINT8 *);
extern void chmod(UINT8 *, INT16);
extern void chown(UINT8 *, UINT16);
extern void sync(void);
extern void dup(void);
extern void dup2(UINT16);
extern void getuid(void);
extern void nice(void);
extern void setuid(void);
extern void alarm(void);
extern void getpid(void);
extern void pause(void);
extern void stat(UINT8 *, UINT8 *);
extern void stime(void);
extern void fstat(UINT8 *);
extern void snooze(void);
extern void pr(UINT8 *, INT16);
extern void send(struct proc *, UINT8);

extern UINT8 resched;

/*
 * extern struct proc * hier; 
 */
extern void nulldev(void);

UINT8 trace = 0;                 /* debugging switch */

/*
 * System call branch table structure.
 */
struct syscall
{
    UINT8 nbytes;                /* no. of bytes in arguments */
    void (*call)(UINT16, UINT16, UINT16); /* address of system call */
};

#define BADCALL 47              /* index of a bad call entry in syssw */
#define SYSCALL 0317            /* 8080 rst 1 instruction */
#define INDIR	0               /* index of a indirect call in syssw */

/*
 * Everything the table below takes the address of.
 *
 * Written the way con.c writes the same thing for its device
 * switches: as functions returning nothing, grouped by the file that
 * defines them, because that is the fact a reader wants.  None of
 * this was declared at all before; Whitesmith's took an unknown name
 * for an external int and an "&" of one for its address, which is why
 * a table of forty-eight function pointers compiled with no
 * declarations in sight.  ccc asks, so here they are.
 *
 * indir, unimp and badcall are in this file, below the table.
 */
extern void indir(UINT8 *), unimp(), badcall();

extern void brake(INT16), chdir(), chmod(), chown(), sync(), dup(), dup2(), getuid(), setuid(), nice();            /* sys1.c */
extern void pause(void), stat(), alarm(), getpid(), stime(), fstat(), snooze();                                      /* sys2.c */
extern void permission(UINT8 *, INT16);                                    /* access.c */
extern void mount(UINT8 *, UINT8 *, UINT8), umount();                               /* mount.c */
extern void link(UINT8 *, UINT8 *), unlink();                                /* link.c */
extern void exec(UINT8 *, UINT8 **);                                          /* exec.c */
extern void mknod(UINT8 *, INT16, INT16);
extern void creat(UINT8 *, INT16);                               /* create.c */
extern void open(char *, int, ...);                                          /* open.c */
extern void read(INT16, INT16), write();                                 /* rdwri.c */
extern void exit(void), wait();                                  /* fork.c */
extern void kill(INT16), signal();                                /* sig.c */
extern void s_stty(UINT8 *), s_gtty();                              /* cio.c */

extern void r_close(void), r_fork(), r_ioctl();         /* reg.c */
extern void r_pipe(void), r_seek(), r_ftruncate(), r_time();

/*
 * These two are entries 49 and 50 and NOTHING DEFINES THEM.  reg.c
 * has both, commented out, at lines 173 and 175:
 *
 *      r_lock () { reclock (u.hl, arg [0]); }
 *      r_unlock () { unlock (u.hl); }
 *
 * and the reclock() and unlock() they would call are not in the tree
 * either: they lived in lock.c, which has been removed (see git
 * history).  So the kernel does not link as it stands, and has not for
 * as long as those two lines have been comments.  Declaring them here
 * is what lets this file compile; it does not make them exist, and the
 * link will say so.
 */
extern INT16 r_lock(), r_unlock();

       /*
        * System call branch table. Arguments from registers,
        * and returns to registers, are handled by r_ functions.
        */
/*
 * syssw and ncalls live in consts.c, parked in the u page; the
 * table is read-only so a per-process copy is harmless.
 */
extern struct syscall syssw[];
extern INT16 ncalls;
extern UINT8 valid(UINT16, UINT16);             /* sys/malloc.c: make the page grown */

/*
 * Entry point for system calls.  A typical call is
 *
 *	rst	1		; one byte, at X
 *	.db	func		; at X+1, the call number
 *	.dw	arg0		; X+2
 *	.dw	arg1		; X+4
 *
 * RST 1 is a one-byte subroutine call to 0x0008, which holds HALT.
 * It pushes X+1, the address of the call number, so the word waiting
 * on the user stack names the descriptor.  The firmware's HALT trap
 * saves its own pc one past the HALT, at 9; trap() uses that saved pc,
 * not the stack, to tell this halt from a breakpoint.
 *
 * upm reaches the same decoder differently.  CP/M owns page zero
 * there, so a stub does "call unix" and `unix` is the HALT; the CALL
 * pushes the address of the call-number byte after it.  The pop below
 * is the same either way, which is why an untraced halt can be a call
 * whether or not it was RST 1.
 */

/* prototypes for functions defined below */
INT16 copyin(char *, char *, int);
INT16 getbyte(char *);
INT16 getword(char *);
INT16 procid(struct proc *);
void saveframe(char *, char *);
INT16 docall(UINT8 *, UINT8);
void
system()
{
    u.p->mode |= SYS;
    u.p->pri = PRISYS;
    /*
     * The trap pushes its return address on the user stack, and
     * that push may be the first touch of a page that is still GROW.
     * The hardware writes it without a fault, so nothing has marked
     * the page FULL - and fork() copies only FULL pages, while the
     * kernel reads this address through the window.  A stack that
     * crossed the boundary on the trap then reads back as garbage,
     * docall() sees a call number that is not one, and a good syscall
     * comes back as SIGSYS with EINVAL.  Grow the page before reading
     * it: the word is already in the segment, so this only promotes
     * it to FULL, which is what the copy and the window want.
     */
    valid(u.sp, 2);
    /*
     * Pop the pushed address.  For RST 1 it is X+1, the call-number
     * byte; for upm's CALL it is the byte after the CALL.  Either way
     * it points at the descriptor docall() reads.  trap() has already
     * decided this really was a system entry (or we are untraced, in
     * which case every halt is one); nothing here re-examines the
     * stack to make that decision.
     */
    u.pc = getword(u.sp++);     /* return from the trap */
    enable();
    u.segflg = USEG;
    u.error = 0;
    docall(u.pc, 1);          /* note: fork may change u */
    u.p->pri = PRIUSER;

    /*
     * if (hier && priority(hier) > priority(u.p)) resched = 1; 
     */
    u.p->mode &= ~SYS;
}

/*
 * Arguments for use by register-passing functions
 * in reg.c
 */
INT16 arg[4] = 0;

/*
 * Get the arguments and do the call. On a direct call,
 * update the pc and save the frame pointer so that a
 * signal can abort from this level.
 */
INT16
docall(addr, direct)
    register UINT8 *addr;
    UINT8 direct;
{
    register UINT8 call, nbytes;
    INT16 dummy;

    if (direct)
        call = getbyte(addr++);
    else if (getbyte(addr++) != SYSCALL)
        call = BADCALL;
    else if ((call = getbyte(addr++)) == INDIR)
        return;                 /* an double indirect is a no op */
    if (call >= ncalls)
        call = BADCALL;
    nbytes = syssw[call].nbytes;
    copyin(addr, arg, nbytes);
    if (direct) {
        u.pc += nbytes + 1;
        saveframe(&u.abort, &dummy);
    }
    if (trace && call)
        pr(" %d:%d ", procid(u.p), call);
    /*
     * The table's pointers are untyped, so every entry is called with
     * word arguments.  A syscall must therefore not declare an 8-bit
     * first parameter: c1 marks such a definition SF_ARG8 and passes it
     * in A, and nothing on this path puts it there.  dup2 did, and every
     * dup2 got a register's worth of garbage - the login shell's Ldup
     * onto fd 0 failed and it read stdin instead of .login.  Declare the
     * parameter UINT16 and narrow it inside the call.
     */
    (*syssw[call].call) (arg[0], arg[1], arg[2]);
}

/*
 * Indirect system call
 */
void
indir(addr)
    UINT8 *addr;
{
    docall(addr, 0);
}

/*
 * Unimplemented call
 */
void
unimp()
{
    u.error = EINVAL;
}

/*
 * Bad call
 */
void
badcall()
{
    u.error = EINVAL;
    send(u.p, SIGSYS);
}

/*
 * vim: tabstop=4 shiftwidth=4 expandtab:
 */
