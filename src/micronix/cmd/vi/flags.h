/*
 * flags.h - build shape for MINCE on Micronix.
 *
 * SMALL selects the 64K shapes: nine buffers, short names, a small
 * page set.  The large variants want memory this machine does not have.
 * There is no CPM or IDRIS here; the system-dependent code is beside
 * this file in sysdep.c.
 */
#define SMALL
