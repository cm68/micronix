/*
 * kstat - dump the kernel's tables out of /dev/mem
 *
 * cmd/kstat/kstat.c
 *
 * ps with teeth.  ps shows the process table; kstat shows everything the
 * kernel keeps that is not the user structure - the process table, the
 * terminal structures (the thing a hung login is usually about), the
 * buffer cache headers, the mount table, the open-file table, the
 * in-core inode table, the clist, and the device switch tables.
 *
 * The addresses come from the kernel's own symbol table, read out of
 * /micronix - the same object file the boot loader loads.  Each table is
 * then read out of /dev/mem at the address its symbol gives.  The two
 * sizes are not symbols at all: the kernel publishes NMOUNT and the
 * buffer count as bytes at fixed low addresses, 0x3ea and 0x3eb
 * (sys/uhdr.s), so this program reports the kernel's sizes without
 * having to be rebuilt when either changes.
 *
 * The struct definitions come from the same headers the kernel is built
 * against (sys/proc.h, sys/tty.h, ...), so the field offsets are the
 * kernel's by construction, not by reproduction.
 */

#include <stdio.h>
#include <string.h>
#include <types.h>
#include <sys/sys.h>
#include <sys/fs.h>
#include <sys/stat.h>
#include <obj.h>
#include <unistd.h>
#include "kstat.h"

#define KERNEL  "/micronix"
#define MEMORY  "/dev/mem"
#define KMEMORY "/dev/kmem"

/*
 * number of mult I/O ports.  The kernel keeps this in sys/multio.c, not
 * in a header, so it is repeated here.
 */
#define NMIO    4

int memfd;
int kmemfd;

/*
 * kstat is not linked with libunix - it is a /micronix reader that the
 * kernel build and the tools share - so it says for itself what it
 * wants of lseek.  The declaration matters as much as the call: without
 * it the compiler assumes an int return and keeps only the low word of
 * a file position.
 */

/*
/*
 * look up a symbol's absolute address in the kernel object file
 * /micronix.  Returns -1 (0xffff) if the file cannot be read or the
 * name is not there.  The symbol's value in a linked kernel is the
 * absolute address, so it is returned as is.
 */
static unsigned short
symaddr(name)
	char *name;
{
	unsigned char hdr[16];
	unsigned char entry[18];	/* 2 value + 1 type + 15 name */
	unsigned short symtab, text, data, val;
	unsigned char conf, type;
	char nb[16];
	int symlen, nsym, i, k;
	int fd;
	long off;

	fd = open(KERNEL, 0);
	if (fd < 0) {
		printf("kstat: open %s -> %d\n", KERNEL, fd);
		return (unsigned short)-1;
	}
	if (read(fd, hdr, 16) != 16) {
		printf("kstat: header read failed (fd %d)\n", fd);
		close(fd);
		return (unsigned short)-1;
	}

	conf = hdr[1];
	symlen = (conf & CONF_SYMASK) * 2 + 1;
	symtab = hdr[2] | (hdr[3] << 8);
	text = hdr[4] | (hdr[5] << 8);
	data = hdr[6] | (hdr[7] << 8);
	nsym = symtab / (symlen + 3);
	off = 16L + (long)text + (long)data;	/* symbol table starts here */

	for (i = 0; i < nsym; i++) {
		/*
		 * The symbol table sits past the 64K a word-sized seek
		 * reaches, and lseek splits the offset for that - the
		 * split this loop used to make itself.
		 */
		if (lseek(fd, off, 0) < 0) {
			printf("kstat: seek to %u failed at sym %d\n",
			    (unsigned)off, i);
			break;
		}
		if (read(fd, entry, symlen + 3) != symlen + 3) {
			printf("kstat: read at %u failed at sym %d\n",
			    (unsigned)off, i);
			break;
		}
		val = entry[0] | (entry[1] << 8);
		type = entry[2];
		if (!(type & SF_DEF))
			goto next;
		for (k = 0; k < symlen; k++)
			nb[k] = entry[3 + k];
		nb[symlen] = '\0';
		if (strcmp(nb, name) == 0) {
			close(fd);
			return val;
		}
next:
		off += symlen + 3;
	}
	close(fd);
	return (unsigned short)-1;
}

/*
 * read n bytes of kernel memory at addr into buf.  The bytes published
 * in the low page (NMTAB, NBUFS, PROCSIZE) are in the CPU board's local
 * RAM, which only /dev/kmem shows; everything from 0x1000 up is the
 * identity-mapped kernel image on the outer bus and comes from /dev/mem.
 */
int
kread(addr, buf, n)
	unsigned short addr;
	char *buf;
	unsigned n;
{
	int fd;

	fd = (addr < 0x1000) ? kmemfd : memfd;
	if (seek(fd, addr, 0) < 0)
		return 0;
	return read(fd, buf, n) == n;
}

/*
 * print the set bits in v against a table of bit names.
 */
void
printbits(v, t, n)
	unsigned v;
	struct bitname *t;
	int n;
{
	int i, any = 0;

	for (i = 0; i < n; i++) {
		if (v & t[i].mask) {
			printf("%s%s", any ? "|" : "", t[i].name);
			any = 1;
		}
	}
	if (!any)
		printf("-");
}

/*
 * device switch tables
 */
static void
dump_devsw(addr, count, words, name)
	unsigned short addr;
	unsigned count;
	int words;
	char *name;
{
	int i, j;
	unsigned short w;

	printf("\n== %s (@ 0x%x, %u) ==\n", name, addr, count);
	seek(memfd, addr, 0);
	for (i = 0; i < count; i++) {
		printf(" %2d:", i);
		for (j = 0; j < words; j++) {
			if (read(memfd, &w, sizeof w) != sizeof w)
				break;
			printf(" %04x", w);
		}
		printf("\n");
	}
}

/*
 * a handful of small config globals.
 */
static void
dump_config()
{
	unsigned short rootdev, swapdev, swapsize, swapaddr;
	unsigned short nbuf, nbdev, ncdev;

	kread(symaddr("_rootdev"), (char *)&rootdev, 2);
	kread(symaddr("_swapdev"), (char *)&swapdev, 2);
	kread(symaddr("_swapsize"), (char *)&swapsize, 2);
	kread(symaddr("_swapaddr"), (char *)&swapaddr, 2);
	nbuf = symaddr("_nbuf");
	nbdev = symaddr("_nbdev");
	ncdev = symaddr("_ncdev");

	printf("\n== config ==\n");
	printf(" rootdev=%04x swapdev=%04x swapsize=%u swapaddr=%u\n",
	    rootdev, swapdev, swapsize, swapaddr);
	printf(" _nbuf=%04x _nbdev=%04x _ncdev=%04x\n", nbuf, nbdev, ncdev);
}

int
main()
{
	unsigned short a;

	memfd = open(MEMORY, 0);
	if (memfd < 0) {
		printf("kstat: cannot open %s\n", MEMORY);
		return 1;
	}
	kmemfd = open(KMEMORY, 0);
	if (kmemfd < 0) {
		printf("kstat: cannot open %s\n", KMEMORY);
		return 1;
	}

	dump_config();

	a = symaddr("_plist");
	if (a != (unsigned short)-1)
		dump_proc(a);

	a = symaddr("_mttys");
	if (a != (unsigned short)-1)
		dump_tty(a);

	a = symaddr("_blist");
	if (a != (unsigned short)-1) {
		unsigned char nb = 0;
		unsigned n;
		kread(NBUFS_ADDR, (char *)&nb, 1);
		n = nb;
		if (n == 0)		/* one byte: 0 is the pool's 256 */
			n = 256;
		dump_buf(a, n);
	}

	a = symaddr("_mlist");
	if (a != (unsigned short)-1)
		dump_mount(a);

	a = symaddr("_flist");
	if (a != (unsigned short)-1)
		dump_file(a);

	a = symaddr("_ilist");
	if (a != (unsigned short)-1)
		dump_inode(a);

	a = symaddr("_clist");
	if (a != (unsigned short)-1) {
		unsigned short cf = 0;
		kread(symaddr("_cfree"), (char *)&cf, 2);
		dump_clist(a, cf);
	}

	a = symaddr("_biosw");
	if (a != (unsigned short)-1) {
		unsigned char nb = 0;
		kread(symaddr("_nbdev"), (char *)&nb, 1);
		dump_devsw(a, nb, 3, "block device switch (_biosw)");
	}

	a = symaddr("_ciosw");
	if (a != (unsigned short)-1) {
		unsigned char nc = 0;
		kread(symaddr("_ncdev"), (char *)&nc, 1);
		dump_devsw(a, nc, 5, "character device switch (_ciosw)");
	}

	return 0;
}
