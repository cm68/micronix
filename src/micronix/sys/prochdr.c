#ifdef PTRACE
/*
 * /dev/proc's module header
 *
 * sys/prochdr.c
 *
 * Char major PROC_MAJOR, no block major, no hardware: the driver is the
 * process-handle device in sys/proc.c.
 */
#include <types.h>
#include <sys/sys.h>
#include <sys/con.h>
#include <sys/ptrace.h>
#include <sys/ovl.h>

extern struct ciovec proccvec;

struct ovlhdr prochdr = { 0, 0, 0, 0, 0, &proccvec, 0, 0,
	{ 'p', 'r', 'o', 'c' }, 0, PROC_MAJOR };

/* vim: tabstop=4 shiftwidth=4 expandtab: */

#endif
