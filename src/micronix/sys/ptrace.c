/*
 * ptrace - the request handlers, in a service module
 *
 * sys/ptrace.c
 *
 * This is linked at OVLBASE (sys/ptracehdr.c names the entry) and
 * mapped by the resident trampoline in sys/ptrace_core.c.  The side
 * tables and the hooks trap() and fork() call are resident; the work
 * is here because the resident image has no room for it.
 *
 * A tracer attaches to a process by pid, holds it stopped, reads and
 * writes its memory and register save area, and lets it run for one
 * instruction at a time.  The target's user page is reached through
 * the scratch window; the register save area is the firmware's task
 * frame at the base of struct user.
 *
 * A step is RUN ENBL low in the child's mask; the monitor's stop hook
 * (STOPHOOK) makes the resulting STOP trap come to trap() instead of
 * the monitor.  A halt out of user mode always stops a traced child,
 * which is how a system call is caught.
 */
#include <types.h>
#include <sys/sys.h>
#include <sys/proc.h>
#include <sys/signal.h>
#include <sys/ptrace.h>
#include <errno.h>
#include "ptrace_priv.h"

extern struct proc *procptr(INT16);
extern void sleep(INT16, UINT8);
extern void run(struct proc *);
extern void send(struct proc *, UINT8);
extern UINT8 super(void);
extern UINT8 *swin(UINT8);
extern void srel(void);
extern void copy(char *, char *, int);
extern INT16 copyin(char *, char *, int);
extern INT16 copyout(char *, char *, int);
extern INT16 arg[];

#define MASK_STOP	0x01
#define MASK_STEP	0x08

static UINT8 tmask[NPROC];

static UINT16
uoffset()
{
    return (UINT16)&u - (USERSEG * 0x1000);
}

static UINT8
getmask(p)
    struct proc *p;
{
    UINT8 *b;
    UINT8 m;

    b = swin(p->mem[16].seg);
    m = ((struct user *)(b + uoffset()))->mask;
    srel();
    return m;
}

static void
setmask(p, m)
    struct proc *p;
    UINT8 m;
{
    UINT8 *b;

    b = swin(p->mem[16].seg);
    ((struct user *)(b + uoffset()))->mask = m;
    srel();
}

static struct proc *
traced(pid)
    INT16 pid;
{
    struct proc *p;
    int s;

    p = procptr(pid);
    if (p == 0 || p == u.p)
	return 0;
    s = p - plist;
    if (!(p->mode & TRACE) || tracer[s] != (u.p - plist) + 1)
	return 0;
    return p;
}

static void
getregs(p, r)
    struct proc *p;
    struct regs *r;
{
    struct user *v;
    UINT8 *b;
    UINT16 off;

    b = swin(p->mem[16].seg);
    off = (UINT16)&u - (USERSEG * 0x1000);
    v = (struct user *)(b + off);
    r->af = v->af;
    r->bc = v->bc;
    r->de = v->de;
    r->hl = v->hl;
    r->ix = v->ix;
    r->iy = v->iy;
    r->sp = (UINT16)v->sp;
    r->pc = (UINT16)v->pc;
    r->af2 = v->af2;
    r->bc2 = v->bc2;
    r->de2 = v->de2;
    r->hl2 = v->hl2;
    r->ir = v->ireg;
    srel();
}

static void
setregs(p, r)
    struct proc *p;
    struct regs *r;
{
    struct user *v;
    UINT8 *b;
    UINT16 off;

    b = swin(p->mem[16].seg);
    off = (UINT16)&u - (USERSEG * 0x1000);
    v = (struct user *)(b + off);
    v->af = r->af;
    v->bc = r->bc;
    v->de = r->de;
    v->hl = r->hl;
    v->ix = r->ix;
    v->iy = r->iy;
    v->sp = (UINT16 *)r->sp;
    v->pc = (UINT8 *)r->pc;
    v->af2 = r->af2;
    v->bc2 = r->bc2;
    v->de2 = r->de2;
    v->hl2 = r->hl2;
    v->ireg = r->ir;
    srel();
}

/*
 * Copy between a byte buffer and the child's 64K, a page at a time.
 */
static INT16
xfer(p, addr, buf, n, write)
    struct proc *p;
    UINT16 addr;
    UINT8 *buf;
    UINT16 n;
    UINT8 write;
{
    UINT16 page, off, chunk;
    UINT8 *b;

    if ((UINT16)(addr + n) < addr)
	return EIO;
    while (n) {
	page = addr >> 12;
	if (page >= 16 || p->mem[page].per == NONE ||
	    p->mem[page].seg == 0)
	    return EIO;
	b = swin(p->mem[page].seg);
	off = addr & 0xfff;
	chunk = 0x1000 - off;
	if (chunk > n)
	    chunk = n;
	if (write)
	    copy((char *)buf, (char *)(b + off), chunk);
	else
	    copy((char *)(b + off), (char *)buf, chunk);
	srel();
	addr += chunk;
	buf += chunk;
	n -= chunk;
    }
    return 0;
}

/*
 * Run the child and wait for the next stop or its death.  The tracer
 * sleeps here while the tracee runs.
 */
static INT16
run_traced(p, step)
    struct proc *p;
    UINT8 step;
{
    int s;

    s = p - plist;
    tmask[s] = getmask(p);
    if (step) {
	setmask(p, tmask[s] & ~(MASK_STEP | MASK_STOP));
	tstate[s] |= TRACESTEP;
	*(UINT8 *)STOPHOOK = 1;
    } else {
	setmask(p, tmask[s]);
	tstate[s] &= ~TRACESTEP;
	*(UINT8 *)STOPHOOK = 0;
    }
    tstate[s] &= ~TRACESTOP;
    jctl[s] &= ~JOBTRACE;
    p->mode |= AWAKE;
    p->event = 0;
    run(p);

    while ((p->mode & ALIVE) &&
	   !(tstate[s] & (TRACESTOP | TRACEEXIT)))
	sleep((INT16)u.p, PRIWAIT);

    if ((tstate[s] & TRACESTEP) && (p->mode & ALIVE)) {
	setmask(p, tmask[s]);
	*(UINT8 *)STOPHOOK = 0;
	tstate[s] &= ~TRACESTEP;
    }

    if (!(p->mode & ALIVE) || (tstate[s] & TRACEEXIT)) {
	tstate[s] = 0;
	tracer[s] = 0;
	p->mode &= ~TRACE;
	u.error = ESRCH;
	return 0;
    }
    return 1;
}

/*
 * The module entry.  The resident trampoline maps the page and calls
 * this with nothing on the stack; the request is in arg[].
 */
INT16
ptrace_run()
{
    struct proc *p;
    struct regs r;
    UINT8 b[2];
    UINT16 w;
    INT16 req, pid, addr;
    int s;

    req = arg[0];
    pid = arg[1];
    addr = arg[2];

    switch (req) {
    case PT_ATTACH:
	p = procptr(pid);
	if (p == 0 || p == u.p || !(p->mode & ALIVE)) {
	    u.error = ESRCH;
	    return 0;
	}
	if (p->uid != u.u_uid && !super()) {
	    u.error = EPERM;
	    return 0;
	}
	s = p - plist;
	if (p->mode & TRACE) {
	    u.error = EBUSY;
	    return 0;
	}
	if (p->task == 0 || !(p->mode & LOADED)) {
	    u.error = EBUSY;
	    return 0;
	}
	tracer[s] = (u.p - plist) + 1;
	tstate[s] = 0;
	p->mode |= TRACE;
	tmask[s] = getmask(p);
	if (jctl[s] & JOBSTOP)
	    tstate[s] |= TRACEJOB;
	jctl[s] &= ~JOBSTOP;
	if (!(p->mode & LOCKED)) {
	    p->mode |= LOCKED;
	    tstate[s] |= TRACELOCK;
	}
	ptrace_stop(p, SIGTRAP);
	u.hl = 0;
	return 0;

    case PT_DETACH:
    case PT_CONTINUE:
    case PT_STEP:
    case PT_KILL:
	p = traced(pid);
	if (p == 0) {
	    u.error = ESRCH;
	    return 0;
	}
	s = p - plist;
	if (req == PT_STEP) {
	    if (tstate[s] & TRACESTOP)
		run_traced(p, 1);
	    else
		u.error = EINVAL;
	    return 0;
	}
	if (req == PT_CONTINUE) {
	    if (tstate[s] & TRACESTOP)
		run_traced(p, 0);
	    else
		u.error = EINVAL;
	    return 0;
	}
	if (req == PT_KILL) {
	    tstate[s] &= ~(TRACESTEP | TRACESTOP);
	    jctl[s] &= ~JOBTRACE;
	    p->mode &= ~TRACE;
	    setmask(p, tmask[s]);
	    *(UINT8 *)STOPHOOK = 0;
	    send(p, SIGKILL);
	    u.hl = 0;
	    return 0;
	}
	tstate[s] &= ~(TRACESTEP | TRACESTOP);
	jctl[s] &= ~JOBTRACE;
	setmask(p, tmask[s]);
	*(UINT8 *)STOPHOOK = 0;
	if (tstate[s] & TRACELOCK) {
	    p->mode &= ~LOCKED;
	    tstate[s] &= ~TRACELOCK;
	}
	if (tstate[s] & TRACEJOB)
	    jctl[s] |= JOBSTOP;
	tstate[s] = 0;
	tracer[s] = 0;
	p->mode &= ~TRACE;
	p->mode |= AWAKE;
	p->event = 0;
	run(p);
	u.hl = 0;
	return 0;

    case PT_READ_I:
    case PT_READ_D:
	p = traced(pid);
	if (p == 0 || !(tstate[p - plist] & TRACESTOP)) {
	    u.error = ESRCH;
	    return 0;
	}
	if (xfer(p, (UINT16)addr, b, 2, 0)) {
	    u.error = EIO;
	    return 0;
	}
	u.hl = b[0] | (b[1] << 8);
	return 0;

    case PT_WRITE_I:
    case PT_WRITE_D:
	p = traced(pid);
	if (p == 0 || !(tstate[p - plist] & TRACESTOP)) {
	    u.error = ESRCH;
	    return 0;
	}
	w = (UINT16)arg[3];
	b[0] = w;
	b[1] = w >> 8;
	if (xfer(p, (UINT16)addr, b, 2, 1)) {
	    u.error = EIO;
	    return 0;
	}
	u.hl = 0;
	return 0;

    case PT_READ_U:
    case PT_WRITE_U:
	p = traced(pid);
	if (p == 0 || !(tstate[p - plist] & TRACESTOP)) {
	    u.error = ESRCH;
	    return 0;
	}
	if (addr < 0 || addr + 2 > (INT16)sizeof(struct user)) {
	    u.error = EIO;
	    return 0;
	}
	{
	    UINT8 *base = swin(p->mem[16].seg);
	    UINT8 *q = base + ((UINT16)&u - (USERSEG * 0x1000)) + addr;
	    if (req == PT_READ_U) {
		u.hl = q[0] | (q[1] << 8);
	    } else {
		w = (UINT16)arg[3];
		q[0] = w;
		q[1] = w >> 8;
		u.hl = 0;
	    }
	    srel();
	}
	return 0;

    case PT_GETREGS:
	p = traced(pid);
	if (p == 0 || !(tstate[p - plist] & TRACESTOP)) {
	    u.error = ESRCH;
	    return 0;
	}
	getregs(p, &r);
	if (copyout((char *)&r, (char *)addr, sizeof r)) {
	    u.error = EIO;
	    return 0;
	}
	u.hl = 0;
	return 0;

    case PT_SETREGS:
	p = traced(pid);
	if (p == 0 || !(tstate[p - plist] & TRACESTOP)) {
	    u.error = ESRCH;
	    return 0;
	}
	if (copyin((char *)addr, (char *)&r, sizeof r)) {
	    u.error = EIO;
	    return 0;
	}
	setregs(p, &r);
	u.hl = 0;
	return 0;

    case PT_TRACE_ME:
	if (u.p->parent == 0) {
	    u.error = EPERM;
	    return 0;
	}
	s = u.p - plist;
	tracer[s] = (u.p->parent - plist) + 1;
	tstate[s] = 0;
	p->mode |= TRACE;
	tmask[s] = getmask(u.p);
	u.hl = 0;
	return 0;
    }

    u.error = EINVAL;
    return 0;
}

/* vim: tabstop=4 shiftwidth=4 expandtab: */
