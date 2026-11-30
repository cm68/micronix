/*
 * process sleep and wakeup
 *
 * sys/sleep.c 
 * Changed: <2022-01-04 10:45:08 curt>
 */
#include <types.h>
#include <sys/sys.h>
#include <sys/proc.h>
extern UINT8 next(INT16);
extern void run(struct proc *);
extern void panic(UINT8 *);
extern void abort(INT16);
extern void newmap(struct proc *);

extern UINT8 memwant, swapping;
extern struct proc *swapproc;
extern UINT8 bholdn;            /* buffer holds up; uio.c */

/*
 * Rescheduling flag. If 1, switch processes at next
 * opportunity. Set by run (below), tested in trap (trap.c),
 * and reset in next (below).
 */
UINT8 resched = 0;

/*
 * Hier to the run-time throne.
 * Set in sched() below, tested in system().
 */

/*
 * Idle flag.  Prevents idle time from being charged to the current
 * process.  Set and reset in sched() below, tested in clock() (time.c).
 * Only the accounting build uses it.
 */
#ifdef PROC_ACCT
UINT8 idle = 0;
#endif

/*
 * Broadcast a wakeup to all processes waiting on event.
 */

/* prototypes for functions defined below */
void saveframe(char *, char *);
void setframe(char *, char *);
void
wakeup(event)
    INT16 event;
{
    struct proc *p;

    for (p = plist; p < plist + NPROC; p++)
        if (p->event == event)
            run(p);
}

/*
 * Set the process running. (The actual cpu execution
 * is managed by next()). Called by wakeup above and by
 * send() in sig.c.
 */
void
run(p)
    struct proc *p;
{
    p->mode |= AWAKE;
    p->event = 0;
    if (p->mode & LOADED)
        resched = 1;
    else if (!swapping)
        run(swapproc);
}

/*
 * Sleep until a wakeup for event.
 *
 * The two registers ccc lets a caller keep live across a call are BC
 * (integers) and IX (pointers), and a prologue saves only the ones the
 * function's own body uses.  A process switch is not a call: once the
 * cpu has moved on, the physical registers belong to whatever ran in
 * the meantime, so a caller's value survives only if a copy of it was
 * pushed before the switch.  Both register variables below exist to buy
 * that copy - the int for BC, the pointer for IX.  Without them sleep
 * compiles to a prologue that saves neither (fenterw), and a caller
 * holding an int in BC across the sleep - outwait's count, muopen's dev
 * - resumes holding the wrong process's BC.
 */
void
sleep(event, pri)
    register INT16 event;
    register UINT8 pri;
{
    register struct proc *p;

    /*
     * A held buffer window must not be slept on: the next process would
     * run with this one's buffer mapped over the window's page, and any
     * code or data of the kernel's that lives there would be gone.  See
     * bhold() in uio.c.
     */
    if (bholdn)
        panic("sleep with the buffer window held");
    p = u.p;
    p->event = event;
    p->pri = pri;
    p->mode &= ~AWAKE;
    if (memwant && !(p->mode & LOCKED))
        run(swapproc);
    next(0);
    abort();                    /* abort on signal and low priority */
    enable();
}

/*
 * Suspend the current process and revive some other in-core
 * process. This is presently called by sleep, exit, and trap.
 * The revived process will return from its call to next, or
 * from its call to procopy (a subroutine of fork), whichever
 * last called saveframe. In the procopy case, this return 0
 * enables fork to distinguish between parent and child.
 * Warning: this is intimately connected with C's stack framing.
 */
UINT8
next(dummy)
    INT16 dummy;      /* unused: forces a 1-argument frame, see setframe in sub8.s */
{
    register struct proc *n;        /* force stacking of reg variables */
    static INT16 temp[12];        /* for use while changing stacks */
    /*
     * ccc compiles a leaf function with no stack locals to a bare
     * "pop ix; ret" epilogue that resumes through SP.  The context
     * switch here must resume through the frame pointer instead -
     * the fork child's frame has its return address at (iy+2), not on
     * the top of its stack - so force a real frame.  The variable is
     * never read; it only buys the IY-based fexit epilogue.
     */
    volatile INT16 force_frame;

    if ((n = sched()) != u.p) {
        saveframe(&u.p->frmptr, &u.p->stkptr);
        di();
        setframe(&temp[12], &temp[12]);
        newmap(n);              /* re-write the segmentation registers */
        setframe(u.p->frmptr, u.p->stkptr);
    }
    resched = 0;
    enable();                   /* unconditionally enable interrupts */
    return 0;
}

/*
 * Find the next runnable in-core process.
 */
INT16
sched()
{
    register struct proc *next, *p;
    static struct proc *circle = plist;
    static UINT8 i;

    enable();                   /* allow wakeups while idling */
    next = 0;
    while (next == 0) {
        for (p = circle, i = 0; i < NPROC; p++, i++) {
            if (p >= &plist[NPROC])
                p = plist;
            if ((p->mode & (ALIVE | AWAKE | LOADED)) !=
                (ALIVE | AWAKE | LOADED))
                continue;
            /*
             * A stopped job or a traced process held at a stop is awake
             * in every other sense - it may be waiting for a wakeup that
             * has already come - but it is not a scheduler candidate
             * until jobctl() or the tracer releases it.
             */
            if (jctl[p - plist] & JOBSTOP)
                continue;
#ifdef PTRACE
            if (p->trace & TRACESTOP)
                continue;
#endif
            if (next == 0 || priority(p) > priority(next)) {
                next = p;
            }
        }
#ifdef PROC_ACCT
        if (next == 0)
            idle = 1;           /* nobody runnable: the loop is the idle */
#endif
    }
#ifdef PROC_ACCT
    idle = 0;
#endif
    circle = next + 1;
    return (next);
}

/*
 * vim: tabstop=4 shiftwidth=4 expandtab:
 */
