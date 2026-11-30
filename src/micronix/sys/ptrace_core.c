/*
 * ptrace - the resident half
 *
 * sys/ptrace_core.c
 *
 * The trace side tables and the hooks trap(), fork() and exit() call.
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

extern void sleep(INT16, UINT8);
extern void wakeup(INT16);
extern void run(struct proc *);
extern UINT8 *swin(UINT8);
extern void srel(void);
extern UINT8 resched;

UINT8 tstate[NPROC];
UINT8 tracer[NPROC];

UINT16 ptrace_seg;
INT16 (*ptrace_fn) ();

/*
 * Stop p and wake its tracer.  A step that was armed is finished here:
 * the child's own mask goes back and the monitor hook drops, so the next
 * run is ordinary.
 */
void
ptrace_stop(p, sig)
    struct proc *p;
    UINT8 sig;
{
    int s;

    s = p - plist;
    tstate[s] |= TRACESTOP;
    jctl[s] |= JOBTRACE;
    p->mode &= ~AWAKE;
    p->event = (UINT16)p;
    if (tracer[s])
	wakeup((INT16)&plist[tracer[s] - 1]);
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
    int s;

    s = c - plist;
    tstate[s] = 0;
    tracer[s] = 0;
    c->mode &= ~TRACE;
    if (tstate[p - plist] & TRACELOCK)
	c->mode &= ~LOCKED;
}

void
ptrace_exit(p)
    struct proc *p;
{
    int s;

    s = p - plist;
    if (!(p->mode & TRACE))
	return;
    tstate[s] |= TRACEEXIT;
    jctl[s] &= ~JOBTRACE;
    if (tracer[s])
	wakeup((INT16)&plist[tracer[s] - 1]);
    if (tstate[s] & TRACELOCK) {
	p->mode &= ~LOCKED;
	tstate[s] &= ~TRACELOCK;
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
