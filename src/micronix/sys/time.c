/*
 * timeouts and clock
 * 
 * time.c 
 * Changed: <2022-01-04 10:57:54 curt>
 */
#include <types.h>
#include <sys/sys.h>
#include <sys/proc.h>
#include <sys/signal.h>
extern void timein(void);
extern void wakeup(INT16);
extern void run(struct proc *);
extern void send(struct proc *, UINT8);
extern void panic(UINT8 *);

INT32 seconds = 0;               /* system time */
INT16 revel = 0;                  /* seconds to revelie for sleep system call */
UINT8 ticks = 0;

extern UINT8 resched, swapping, memwant;
#ifdef PROC_ACCT
extern UINT8 idle;              /* sleep.c: the scheduler is spinning */
UINT8 utrap = 0;                /* an interrupt trapped from user mode */
#endif
extern struct proc *swapproc;

/*
 * Clock interrupt service routine
 * 8 HERTZ clock
 * We assume that HERTZ is a power of 2.
 */
void
clock()
{
    register struct proc *p;
    register INT16 *sec;

    timein();                   /* see below */
#ifdef PROC_ACCT
    /*
     * Charge the tick to the process that was running when the clock
     * interrupted it.  idle covers the scheduler's spin and swapproc is
     * the kernel's own idle process, so neither is charged.  A user
     * interrupt traps through trap(), which sets utrap over its
     * enable(); the tick that trapped from user code is user time, and
     * every tick taken inside the kernel is system time.
     */
    if (!idle && u.p != 0 && u.p != swapproc) {
        if (utrap)
            u.p->utime++;
        else
            u.p->stime++;
    }
#endif
    resched = 1;

    /*
     * Once per second stuff.
     * Bump the clock calendar
     * Do alarms & sleeps
     */

    if (!(++ticks & 7)) {       /* once a second */
        /*
         * seconds is a long and this reads it as two ints on purpose
         * - see NOT PORTABLE below - so the cast is the whole point
         * of the line rather than an accident of it.  Without it ccc
         * refuses long * to int *, which is the right refusal to make
         * everywhere except here.
         */
        sec = (INT16 *) &seconds; /* avoid longs in interrupt code */

        if (++sec[1] == 0) {    /* NOT PORTABLE */
            ++sec[0];
        }

        if (--revel == 0) {     /* see snooze in sys2.c */
            wakeup(&revel);
        }

        if (memwant && !swapping && !(ticks & 31)) {
            run(swapproc);      /* every 4 seconds */
        }

        ei();

        for (p = plist; p < plist + NPROC; p++) {
            if (p->mode & ALIVE) {
                p->time++;      /* residency time */

                if (p->alarm && (--p->alarm == 0)) {
                    send(p, SIGALRM);
                }
            }
        }

        di();
    }
}

/*
 * Timeout code. This is a simplified version for use with
 * only a few timeout slots.
 */
#define NTMOUTS 5               /* max simultaneous timeouts */

struct tmout
{
    INT16 (*func)(INT16);
    INT16 arg;
    UINT16 ticks;
};

struct tmout tlist[NTMOUTS] = 0;        /* timeout list */
static INT16 (*f)(INT16);               /* the timer being run */

/*
 * Called from the clock interrupt HERTZ times per second
 * to update the countdowns and invoke the functions
 * that are ready.  In case the invocations take longer
 * than a clock period, the tmbusy flag prevents stumbling.
 */
void
timein()
{
    static UINT8 tmbusy = 0;
    register struct tmout *t;

    if (tmbusy)
        return;

    tmbusy = 1;
    for (t = tlist; t < tlist + NTMOUTS; t++)
        if (t->func != 0 && --t->ticks == 0) {
            /*
             * Free the slot before the call and not after it.  Both of
             * the kernel's timers - mwcheck and djgoose - re-arm
             * themselves from inside their own call, so the slot has to
             * be free for them to take back; holding it until they
             * return makes a self-continuing timer want two slots, one
             * per turn, and refuses it outright if the table is full.
             */
            f = t->func;
            t->func = 0;
            (*f) (t->arg);
        }
    tmbusy = 0;
}

/*
 * Timeout(func, arg, ticks) arranges that after >= ticks,
 * the clock interrupt will in turn call (*func)(arg).
 */
void
timeout(func, arg, ticks)
    INT16 (*func)(INT16), arg, ticks;
{
    register struct tmout *t;

    di();
    for (t = tlist; t < tlist + NTMOUTS; t++)
        if (t->func == 0) {
            t->func = func;
            t->arg = arg;
            t->ticks = ticks + 1;
            ei();
            return;
        }
    /*
     * A full table is a bug, but panic() syncs every mounted disk before
     * it prints a word, and sync() sleeps - which needs the interrupts
     * this di() is holding off.  Dying with them off hangs the machine
     * in silence and says nothing about why, so let them back on and let
     * the panic be read.
     */
    ei();
    panic("Timeout slots are full");
}

/*
 * vim: tabstop=4 shiftwidth=4 expandtab:
 */
