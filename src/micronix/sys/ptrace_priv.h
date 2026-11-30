/*
 * ptrace state shared by the resident hooks and the module that does
 * the work.
 *
 * sys/ptrace_priv.h
 *
 * The per-process state is in struct proc; what remains here is the
 * service-module address and the entries the hooks call.  The request
 * handlers live in a service module at OVLBASE, placed once at boot
 * like a driver.
 */

#ifndef _PTRACE_PRIV_
#define _PTRACE_PRIV_

struct proc;

extern UINT16 ptrace_seg;
extern INT16 (*ptrace_fn) ();

void ptrace_stop(struct proc *p, UINT8 sig);
INT16 ptrace_traced(struct proc *p);

#endif

/* vim: tabstop=4 shiftwidth=4 expandtab: */
