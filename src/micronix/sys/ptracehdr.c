#ifdef PTRACE
/*
 * The ptrace service module's header.
 *
 * major and cmajor are both 0xff, a value no device namespace accepts:
 * ovlplace() recognises it as a service page, records its segment and
 * entry, and registers no driver.
 */
#include <types.h>
#include <sys/sys.h>
#include <sys/ovl.h>

extern INT16 ptrace_run();

struct ovlhdr ptracehdr = { 0xff, &ptrace_run, 0, 0, 0, 0, 0, 0,
	{ 'p', 't', 'r', 'a', 'c', 'e' }, 0, 0xff };

/* vim: tabstop=4 shiftwidth=4 expandtab: */

#endif
