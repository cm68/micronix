#ifdef PTRACE
/*
 * /dev/proc - the process-handle device
 *
 * sys/proc.c
 *
 * One open file is one process handle.  open() claims a slot in ph[] and
 * the forwarded minor names it; PIOCATTACH binds the handle to a pid.
 * The trace handlers are in the ptrace service module and are reached
 * through proccall() below; the memory copy is done here,
 * with the target page in the buffer window and the caller's buffer in
 * the scratch window.
 *
 * The handle table is in this page, not resident: the device is a module
 * and nothing outside it needs to see a handle.
 */
#include <types.h>
#include <sys/sys.h>
#include <sys/proc.h>
#include <sys/ptrace.h>
#include <sys/buf.h>
#include <sys/con.h>
#include <errno.h>
#include "ptrace_priv.h"

extern struct proc *procptr(INT16);
extern void ptrace_call(INT16, INT16, INT16);
extern UINT8 valid(UINT16, UINT16);
extern INT16 copyin(char *, char *, int);
extern INT16 copyout(char *, char *, int);
extern void iomove(UINT8, UINT8 *, INT16);
extern INT16 arg[];

static void
proccall(req, pid, addr)
    INT16 req, pid, addr;
{
    arg[0] = req;
    arg[1] = pid;
    arg[2] = addr;
    ptrace_call(req, pid, addr);
}

#define NPHANDLE	32

struct phandle {
    UINT8 used;
    UINT8 owner;		/* tracer slot + 1 */
    UINT8 slot;			/* target's proc-table index */
    INT16 pid;			/* target pid, 0 while unbound */
};

static struct phandle ph[NPHANDLE];
static struct buf pbuf;		/* one fake header, reused per page */

static struct phandle *
phlook(dev)
    INT16 dev;
{
    UINT8 h;

    h = minor(dev);
    if (h >= NPHANDLE || !ph[h].used)
	return 0;
    return &ph[h];
}

static struct proc *
phtarget(h)
    struct phandle *h;
{
    struct proc *p;

    if (h->pid == 0) {
	u.error = EBADF;
	return 0;
    }
    if (h->owner != (u.p - plist) + 1) {
	u.error = EPERM;
	return 0;
    }
    p = &plist[h->slot];
    if ((p->mode & (ALLOC | ALIVE | LOADED | TRACE)) !=
	(ALLOC | ALIVE | LOADED | TRACE) || p->pid != h->pid) {
	u.error = ESRCH;
	return 0;
    }
    return p;
}

static void
procopen(dev, mode)
    INT16 dev;
    UINT8 mode;
{
    UINT8 h;

    for (h = 0; h < NPHANDLE; h++)
	if (!ph[h].used)
	    break;
    if (h == NPHANDLE) {
	u.error = ENFILE;
	return;
    }
    ph[h].used = 1;
    ph[h].owner = (u.p - plist) + 1;
    ph[h].slot = 0;
    ph[h].pid = 0;
    u.fdev = (PROC_MAJOR << 8) | h;
}

static void
procclose(dev, mode)
    INT16 dev;
    UINT8 mode;
{
    struct phandle *h;

    h = phlook(dev);
    if (h == 0)
	return;
    if (h->pid && h->owner == (u.p - plist) + 1) {
	u.error = 0;
	proccall(PT_DETACH, h->pid, 0);
	u.error = 0;
    }
    h->used = 0;
    h->pid = 0;
}

/*
 * Move a read or write through the handle.  The target page is mapped
 * in the buffer window with a fake header, and iomove() copies between
 * it and the caller through the scratch window; the two windows are
 * separate, so neither mapping overwrites the other.
 */
static void
procrw(dev, rw)
    INT16 dev;
    UINT8 rw;
{
    struct phandle *h;
    struct proc *p;
    UINT8 *b;
    UINT16 page, off, chunk;
    UINT32 last;

    h = phlook(dev);
    if (h == 0) {
	u.error = EBADF;
	u.count = 0;
	return;
    }
    p = phtarget(h);
    if (p == 0) {
	u.count = 0;
	return;
    }
    if (!(p->trace & TRACESTOP)) {
	u.error = ESRCH;
	u.count = 0;
	return;
    }
    if (u.offset > 0xffffL ||
	u.count > (UINT32) (0x10000L - u.offset)) {
	u.error = EIO;
	u.count = 0;
	return;
    }
    if (u.count) {
	last = u.offset + u.count - 1;
	for (page = (UINT16) (u.offset >> 12);
	     page <= (UINT16) (last >> 12); page++)
	    if (page >= 16 || p->mem[page].per == NONE ||
		p->mem[page].seg == 0) {
		u.error = EIO;
		u.count = 0;
		return;
	    }
    }
    while (u.count) {
	page = (UINT16) (u.offset >> 12);
	off = (UINT16) (u.offset & 0xfff);
	chunk = 0x1000 - off;
	if (chunk > u.count)
	    chunk = u.count;
	pbuf.xmem = p->mem[page].seg;
	pbuf.data = (UINT8 *) BUFWIN;
	b = bhold(&pbuf);
	iomove(rw, b + off, chunk);
	brel();
    }
}

static void
procread(dev)
    INT16 dev;
{
    procrw(dev, READ);
}

static void
procwrite(dev)
    INT16 dev;
{
    procrw(dev, WRITE);
}

static void
procioctl(dev, cmd, ap)
    INT16 dev, cmd;
    UINT8 *ap;
{
    struct phandle *h;
    struct proc *p;
    INT16 pid;

    h = phlook(dev);
    if (h == 0) {
	u.error = EBADF;
	return;
    }

    switch (cmd) {
    case PIOCATTACH:
	if (h->pid) {
	    u.error = EBUSY;
	    return;
	}
	if (!valid((UINT16) ap, 2))
	    return;
	if (copyin((char *) ap, (char *) &pid, 2)) {
	    u.error = EIO;
	    return;
	}
	u.error = 0;
	proccall(PT_ATTACH, pid, 0);
	if (u.error)
	    return;
	p = procptr(pid);
	if (p == 0) {
	    u.error = ESRCH;
	    return;
	}
	h->pid = pid;
	h->slot = p - plist;
	return;

    case PIOCDETACH:
	if (h->pid == 0) {
	    u.error = EINVAL;
	    return;
	}
	u.error = 0;
	proccall(PT_DETACH, h->pid, 0);
	if (u.error)
	    return;
	h->pid = 0;
	h->slot = 0;
	return;

    case PIOCSTEP:
    case PIOCCONT:
	if (h->pid == 0) {
	    u.error = EBADF;
	    return;
	}
	u.error = 0;
	proccall(cmd == PIOCSTEP ? PT_STEP : PT_CONTINUE, h->pid, 0);
	return;

    case PIOCKILL:
	if (h->pid == 0) {
	    u.error = EBADF;
	    return;
	}
	u.error = 0;
	proccall(PT_KILL, h->pid, 0);
	return;

    case PIOCEXEC:
	p = phtarget(h);
	if (p == 0)
	    return;
	p->trace |= TRACEEXEC;
	u.error = 0;
	return;

    /*
     * Turn the system-call stops on or off.  Enabling costs one stop
     * at every call's entry, before the call runs; the driver never
     * looks inside the call, so all the decoding stays in the tracing
     * program.
     */
    case PIOCSYSCALL:
	{
	    INT16 on;

	    if (!valid((UINT16) ap, 2))
		return;
	    if (copyin((char *) ap, (char *) &on, 2)) {
		u.error = EIO;
		return;
	    }
	    p = phtarget(h);
	    if (p == 0)
		return;
	    if (on)
		p->trace |= TRACESYS;
	    else
		p->trace &= ~TRACESYS;
	    u.error = 0;
	}
	return;

    case PIOCSYSSTOP:
	{
	    INT16 why;

	    if (!valid((UINT16) ap, 2))
		return;
	    p = phtarget(h);
	    if (p == 0)
		return;
	    why = p->tracestop;
	    if (copyout((char *) &why, (char *) ap, 2)) {
		u.error = EIO;
		return;
	    }
	    u.error = 0;
	}
	return;

    /*
     * Follow forks: a child made by this process is held at birth so
     * the tracer can bind a handle to it before it runs.  The tracer
     * learns its pid from the fork return, which it already captures.
     */
    case PIOCFORK:
	{
	    INT16 on;

	    if (!valid((UINT16) ap, 2))
		return;
	    if (copyin((char *) ap, (char *) &on, 2)) {
		u.error = EIO;
		return;
	    }
	    p = phtarget(h);
	    if (p == 0)
		return;
	    if (on)
		p->trace |= TRACEFORK;
	    else
		p->trace &= ~TRACEFORK;
	    u.error = 0;
	}
	return;

    /*
     * Continue the handle's target without waiting, and wait for any
     * process this tracer owns.  Together they let one tracer hold a
     * whole tree of tracees; PIOCWAIT answers the pid and the stop
     * reason of whichever one moved.
     */
    case PIOCRUN:
	if (h->pid == 0) {
	    u.error = EBADF;
	    return;
	}
	u.error = 0;
	proccall(PT_RUN, h->pid, 0);
	return;

    case PIOCWAIT:
	if (!valid((UINT16) ap, 4))
	    return;
	u.error = 0;
	proccall(PT_WAIT, 0, (INT16) ap);
	return;

    case PIOCGETREGS:
    case PIOCSETREGS:
	if (h->pid == 0) {
	    u.error = EBADF;
	    return;
	}
	if (!valid((UINT16) ap, sizeof(struct regs)))
	    return;
	u.error = 0;
	proccall(cmd == PIOCGETREGS ? PT_GETREGS : PT_SETREGS,
	    h->pid, (INT16) ap);
	return;

    default:
	u.error = EINVAL;
	return;
    }
}

struct ciovec proccvec = {
    &procopen, &procclose, &procread, &procwrite, &procioctl
};

/* vim: tabstop=4 shiftwidth=4 expandtab: */

#endif
