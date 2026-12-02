/*
 * kstat - the buffer, mount, open-file and inode tables.
 */

#include <stdio.h>
#include <string.h>
#include <types.h>
#include <sys/sys.h>
#include <sys/fs.h>
#include <sys/stat.h>
#include <sys/buf.h>
#include <sys/mount.h>
#include <sys/file.h>
#include <sys/inode.h>
#include <unistd.h>
#include "kstat.h"

static struct bitname bflag_bits[] = {
	{ 0x01, "BREAD" }, { 0x02, "BBUSY" }, { 0x04, "BSYNC" },
	{ 0x08, "BDELWRI" }, { 0x10, "BDONE" }, { 0x20, "BLOCK" },
	{ 0x40, "BWANT" }, { 0x80, "BERROR" },
};

static struct bitname iflag_bits[] = {
	{ 0x01, "IBUSY" }, { 0x02, "IMOD" }, { 0x04, "IWANT" },
	{ 0x08, "IRONLY" }, { 0x10, "IWRLOCK" }, { 0x20, "IPIPE" },
};
/*
 * buffer cache headers
 */
void
dump_buf(addr, nbuf)
	unsigned short addr;
	unsigned nbuf;
{
	struct buf b;
	int i;
	unsigned ba;

	printf("\n== buffer headers (_blist @ 0x%x, %u) ==\n", addr, nbuf);
	seek(memfd, addr, 0);
	for (i = 0; i < nbuf; i++) {
		ba = (unsigned)addr + i * (unsigned)sizeof(struct buf);
		if (read(memfd, &b, sizeof b) != sizeof b)
			break;
		printf(" %3d @%04x dev=%04x blk=%u flags=%02x(", i, ba, b.dev, b.blk, b.flags);
		printbits(b.flags, bflag_bits, 8);
		printf(") data=%04x xmem=%u err=%u time=%u\n",
		    (unsigned)b.data, b.xmem, b.error, b.time);
		printf("      forw=%04x back=%04x cyl=%u hash=%04x\n",
		    (unsigned)b.forw, (unsigned)b.back, b.cyl, (unsigned)b.b_hash);
	}
}

/*
 * mount table
 */
void
dump_mount(addr)
	unsigned short addr;
{
	struct mount m;
	unsigned char nm = 0;
	int i;
	unsigned ba;

	/* the kernel publishes its NMOUNT at 0x3ea, see sys/uhdr.s */
	kread(NMTAB_ADDR, (char *)&nm, 1);
	printf("\n== mount table (_mlist @ 0x%x, %u x %d) ==\n",
	    addr, nm, sizeof(struct mount));
	seek(memfd, addr, 0);
	for (i = 0; i < nm; i++) {
		ba = (unsigned)addr + i * (unsigned)sizeof(struct mount);
		if (read(memfd, &m, sizeof m) != sizeof m)
			break;
		if (m.dev == 0 && m.inode == 0)
			continue;
		printf(" [%d] @%04x dev=%04x inode=%04x ronly=%u fsize=%u isize=%u\n",
		    i, ba, m.dev, (unsigned)m.inode, m.ronly, m.fsize, m.isize);
	}
}

/*
 * open file table
 */
void
dump_file(addr)
	unsigned short addr;
{
	struct file f;
	union word32 rp;
	int i;
	unsigned ba;

	printf("\n== file table (_flist @ 0x%x, %d x %d) ==\n",
	    addr, NFILE, sizeof(struct file));
	seek(memfd, addr, 0);
	for (i = 0; i < NFILE; i++) {
		ba = (unsigned)addr + i * (unsigned)sizeof(struct file);
		if (read(memfd, &f, sizeof f) != sizeof f)
			break;
		if (f.count == 0)
			continue;
		rp.l = f.rwptr;
		printf(" %2d @%04x mode=%02x count=%u inode=%04x rwptr=%04x:%04x\n",
		    i, ba, f.mode, f.count, (unsigned)f.inode, rp.w[0], rp.w[1]);
	}
}

/*
 * in-core inode table
 */
void
dump_inode(addr)
	unsigned short addr;
{
	struct inode in;
	int i;
	unsigned ba;

	printf("\n== inode table (_ilist @ 0x%x, %d x %d) ==\n",
	    addr, NINODE, sizeof(struct inode));
	seek(memfd, addr, 0);
	for (i = 0; i < NINODE; i++) {
		ba = (unsigned)addr + i * (unsigned)sizeof(struct inode);
		if (read(memfd, &in, sizeof in) != sizeof in)
			break;
		if (in.i_count == 0 && !(in.i_flags & IBUSY))
			continue;
		printf(" %2d @%04x dev=%04x inum=%u mode=%x nlink=%u uid=%u gid=%u "
		    "size=%u flags=%02x(", i, ba, in.i_dev, in.i_inum,
		    in.i_mode, in.i_nlink, in.i_uid, in.i_gid,
		    in.i_size0, in.i_flags);
		printbits(in.i_flags, iflag_bits, 6);
		printf(") count=%u mount=%04x time=%u\n",
		    in.i_count, (unsigned)in.i_mount, in.i_time);
	}
}
