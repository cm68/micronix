/*
 * The exec service page's header.
 *
 * 0xff in the block namespace and 0xfe in the character namespace is
 * the service encoding ovlplace() records: a second service page, not
 * a device.  The one entry is the whole exec build, dispatched by a
 * request code.
 */
#include <types.h>
#include <sys/sys.h>
#include <sys/ovl.h>

extern INT16 execservice();

struct ovlhdr execscripthdr = { 0xff, &execservice, 0, 0, 0, 0, 0, 0,
    { 'e', 'x', 'e', 'c', 's', 'c' }, 0, 0xfe };

/* vim: set tabstop=4 shiftwidth=4 noexpandtab: */
