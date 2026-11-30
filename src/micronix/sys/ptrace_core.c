#ifdef PTRACE
/*
 * ptrace - the resident half
 *
 * sys/ptrace_core.c
 *
 * The per-process trace state and the hooks trap(), fork() and exit()
 * call.  The state is in struct proc; there is no slot-indexed side
 * array.
 * The request handlers are a service module (sys/ptrace.c, placed from
 * its header like a driver) because the resident image has no room for
 * them; the module is mapped at OVLBASE only for the call, and sleeps
 * there safely because ovlcall records u.drv.
 */
#include <types.h>
#include <sys/sys.h>
#include <sys/proc.h>
#include <sys/signal.h>
#include <sys/ovl.h>
#include <sys/ptrace.h>
#include <errno.h>
#include "ptrace_priv.h"

extern void wakeup(INT16);
extern void run(struct proc *);
extern UINT8 resched;

UINT16 ptrace_seg;
INT16 (*ptrace_fn) ();

/*
 * Stop p and wake its tracer.  The cdev restores the child's mask and
 * drops the monitor hook when it wakes; this only changes the scheduling
 * state and records the stop.
 */
void
ptrace_stop(p, sig)
    struct proc *p;
    UINT8 sig;
{
    p->trace |= TRACESTOP;
    p->mode &= ~AWAKE;
    p->event = (UINT16)p;
    if (p->tracer)
	wakeup((INT16)&plist[p->tracer - 1]);
    resched = 1;
}

INT16
ptrace_traced(p)
    struct proc *p;
{
    return p->mode & TRACE;
}

void
ptrace_halt(p)
    struct proc *p;
{
    if (p->mode & TRACE)
	ptrace_stop(p, SIGTRAP);
}

void
ptrace_step(p)
    struct proc *p;
{
    if (p->mode & TRACE)
	ptrace_stop(p, SIGTRAP);
    else
	*(UINT8 *)STOPHOOK = 0;
}

void
ptrace_fork(p, c)
    struct proc *p;
    struct proc *c;
{
    c->trace = 0;
    c->tracer = 0;
    c->tracemask = 0;
    c->tracestop = 0;
    c->mode &= ~TRACE;
    if (p->trace & TRACELOCK)
	c->mode &= ~LOCKED;
    /*
     * A tracer following forks wants the child before it runs, so it
     * can bind a handle and put back the breakpoint byte it is about
     * to inherit.  Hold it here without TRACE yet: the child has no
     * task and the tracer attaches to it the normal way, once the
     * parent returns the pid.  The scheduler already skips TRACESTOP.
     */
    if (p->trace & TRACEFORK) {
	c->trace |= TRACESTOP;
	c->mode &= ~AWAKE;
	c->event = (UINT16) c;
    }
}

void
ptrace_exit(p)
    struct proc *p;
{
    if (!(p->mode & TRACE))
	return;
    p->trace |= TRACEEXIT;
    if (p->tracer)
	wakeup((INT16)&plist[p->tracer - 1]);
    if (p->trace & TRACELOCK) {
	p->mode &= ~LOCKED;
	p->trace &= ~TRACELOCK;
    }
}

/*
 * The cdev entry.  Everything that needs the kernel's own address space
 * is in the module; this only maps it and calls it.
 */
void
ptrace_call(req, pid, addr)
    INT16 req;
    INT16 pid;
    INT16 addr;
{
    if (ptrace_fn == 0 || ptrace_seg == 0) {
	u.error = EINVAL;
	return;
    }
    ovlcall((INT16 (*) ())ptrace_fn, ptrace_seg);
}

/* vim: tabstop=4 shiftwidth=4 expandtab: */

#endif
