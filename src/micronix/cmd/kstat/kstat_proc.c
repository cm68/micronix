/*
 * kstat - the process, terminal and clist tables.
 */

#include <stdio.h>
#include <string.h>
#include <types.h>
#include <sys/sys.h>
#include <sys/fs.h>
#include <sys/stat.h>
#include <sys/proc.h>
#include <sys/tty.h>
#include <unistd.h>
#include "kstat.h"

static struct bitname tstate_bits[] = {
	{ 0x01, "LOSTOP" }, { 0x02, "HOSLEEP" }, { 0x04, "HISLEEP" },
	{ 0x08, "STOPIN" }, { 0x10, "INSTOP" }, { 0x20, "STARTIN" },
	{ 0x40, "OPEN" },   { 0x80, "ERROR" },
};

static struct bitname tmstate_bits[] = {
	{ 0x01, "WOPEN" }, { 0x02, "CD" }, { 0x04, "DTR" }, { 0x20, "DIALER" },
};

static struct bitname tmode_bits[] = {
	{ 0x8000, "SHAKE" }, { 0x4000, "ALL8" }, { 0x2000, "CBREAK" },
	{ 0x1000, "MORE" },  { 0x0020, "RAW" },  { 0x0010, "MAPCR" },
	{ 0x0008, "ECHO" },  { 0x0004, "OLDTTY" }, { 0x0002, "XTABS" },
};

static struct bitname pmode_bits[] = {
	{ 0x01, "ALLOC" }, { 0x02, "ALIVE" }, { 0x04, "AWAKE" },
	{ 0x08, "LOADED" }, { 0x10, "SWAPPED" }, { 0x20, "LOCKED" },
	{ 0x40, "SYS" },    { 0x80, "TRACE" },
};

/*
 * process table
 */
void
dump_proc(addr)
	unsigned short addr;
{
	static struct proc p;		/* static: the entry does not fit a frame */
	int i, n;
	unsigned ba;
	unsigned char stride;

	if (seek(memfd, PROCSIZE_ADDR, 0) < 0 ||
	    read(memfd, &stride, 1) != 1 || stride == 0) {
		printf("\n== process table (_plist @ 0x%x): no stride ==\n", addr);
		return;
	}
	printf("\n== process table (_plist @ 0x%x, %d x %d) ==\n",
	    addr, NPROC, stride);
	for (i = 0; i < NPROC; i++) {
		ba = (unsigned)addr + i * (unsigned)stride;
		n = sizeof p;
		if (n > stride)
			n = stride;
		memset(&p, 0, sizeof p);
		if (seek(memfd, ba, 0) < 0 || read(memfd, &p, n) != n)
			break;
		if (!(p.mode & ALLOC))
			continue;
		printf(" %2d @%04x pid=%u %-8.8s mode=%02x(", i, ba, p.pid, p.args, p.mode);
		printbits(p.mode, pmode_bits, 8);
		printf(") uid=%u pri=%u nice=%u event=%04x tty=%04x parent=%04x\n",
		    p.uid, p.pri, p.nice, p.event, p.tty, (unsigned)p.parent);
		printf("      status=%u nsegs=%u time=%u alarm=%u swap=%u\n",
		    p.status, p.nsegs, p.time, p.alarm, p.swap);
		printf("      utime=%ld stime=%ld cutime=%ld cstime=%ld\n",
		    (long)p.utime, (long)p.stime, (long)p.cutime, (long)p.cstime);
	}
}

/*
 * terminal structures - the point of this program for a hung tty.
 */
void
dump_tty(addr)
	unsigned short addr;
{
	struct tty t;
	int i;
	unsigned ba;

	/*
	 * queue/mstate addresses are the sleep channels (the WAIT column in
	 * ps).  These are their byte offsets into struct tty - see tty.h.
	 * Written out rather than computed, because c1 has no rule for
	 * pointer subtraction.
	 */
#define TTY_RAWQUE 21
#define TTY_COKQUE 26
#define TTY_OUTQUE 31
#define TTY_MSTATE 37

	printf("\n== tty structures (_mttys @ 0x%x, %d x %d) ==\n",
	    addr, NMIO, sizeof(struct tty));
	seek(memfd, addr, 0);
	for (i = 0; i < NMIO; i++) {
		ba = (unsigned)addr + i * (unsigned)sizeof(struct tty);
		if (read(memfd, &t, sizeof t) != sizeof t)
			break;
		printf(" [%d] @%04x dev=%04x ispeed=%u ospeed=%u erase=0x%02x kill=0x%02x\n",
		    i, ba, t.dev, t.ispeed, t.ospeed, t.erase, t.kill);
		printf("     mode=%04x(", t.mode);
		printbits(t.mode, tmode_bits, 9);
		printf(") state=%02x(", t.state);
		printbits(t.state, tstate_bits, 8);
		printf(") col=%u line=%u nextc=%u nbreak=%u\n",
		    t.col, t.line, t.nextc, t.nbreak);
		printf("     raw@%04x cnt=%u first=%04x last=%04x\n",
		    ba + TTY_RAWQUE, t.rawque.count,
		    (unsigned)t.rawque.first, (unsigned)t.rawque.last);
		printf("     cok@%04x cnt=%u first=%04x last=%04x\n",
		    ba + TTY_COKQUE, t.cokque.count,
		    (unsigned)t.cokque.first, (unsigned)t.cokque.last);
		printf("     out@%04x cnt=%u first=%04x last=%04x\n",
		    ba + TTY_OUTQUE, t.outque.count,
		    (unsigned)t.outque.first, (unsigned)t.outque.last);
		printf("     opencount=%u mstate@%04x=%02x(",
		    t.count, ba + TTY_MSTATE, t.mstate);
		printbits(t.mstate, tmstate_bits, 4);
		printf(")\n");
		printf("     start=%04x stop=%04x put=%04x set=%04x\n",
		    (unsigned)t.start, (unsigned)t.stop,
		    (unsigned)t.put, (unsigned)t.set);
	}
}
/*
 * clist - count the free cblocks.
 */
void
dump_clist(clist, cfree)
	unsigned short clist;
	unsigned short cfree;
{
	struct cblock cb;
	unsigned short p;
	int n = 0;

	printf("\n== clist (_clist @ 0x%x, _cfree @ 0x%x) ==\n", clist, cfree);
	p = cfree;
	while (p != 0) {
		kread(p, (char *)&cb, sizeof cb);
		n++;
		p = (unsigned short)cb.next;
		if (n > CSIZE) {
			printf("  (free list loops at %u blocks)\n", n);
			break;
		}
	}
	printf("  free cblocks: %d\n", n);
}
