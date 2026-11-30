/*
 * ptrace state shared by the resident hooks and the module that does
 * the work.
 *
 * sys/ptrace_priv.h
 *
 * The side tables stay resident because trap(), fork() and exit() must
 * see them without a module mapped.  The request handlers live in a
 * service module at OVLBASE, placed once at boot like a driver.
 */

#ifndef _PTRACE_PRIV_
#define _PTRACE_PRIV_

struct proc;

#define TRACESTOP	02
#define TRACESTEP	04
#define TRACEEXIT	010
#define TRACELOCK	020
#define TRACEJOB	040

extern UINT8 tstate[NPROC];
extern UINT8 tracer[NPROC];

extern UINT16 ptrace_seg;
extern INT16 (*ptrace_fn) ();

void ptrace_stop(struct proc *p, UINT8 sig);
INT16 ptrace_traced(struct proc *p);

#endif

/* vim: tabstop=4 shiftwidth=4 expandtab: */
