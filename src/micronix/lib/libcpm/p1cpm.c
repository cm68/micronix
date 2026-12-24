/*
 * p1cpm.c - the pass-only CP/M runtime.
 *
 * Only the calls a compiler pass makes: regular-file open/create/read/
 * write/seek/close, sbrk, exit, and the signal/alarm stubs.  No stdio,
 * no device names, no general CP/M API.  The descriptors are the int
 * the pass headers declare and the offsets are the longs they pass.
 *
 * A file is a 36-byte BDOS fcb plus a byte position, an exact size and
 * the user area it belongs to.  Records move through the default DMA
 * buffer at 0080h, which the startup has finished with by the time main
 * runs.  A partial write reads the record first and overlays it; CP/M
 * 3's s1 byte count at close is what makes the last record short.
 *
 * CP/M has no directories, so a file spec may name a drive and a user
 * instead: "B:FILE" is drive B, and "B7:FILE" is user 7 of drive B.
 * The drive stays in the fcb and CP/M 3 reselects it on every call; the
 * user is global BDOS state that is re-applied at every call, so the
 * table stores the user per open file and selfile() switches only when
 * the file in hand is not the one last used.
 */
#define NF	10
#define REC	128
#define DMA	((char *)0x80)

struct fcb {
	unsigned char dr;
	unsigned char name[8];
	unsigned char ft[3];
	unsigned char ex;
	unsigned char s1;
	unsigned char s2;
	unsigned char rc;
	unsigned char d[16];
	unsigned char cr;
	unsigned char r0, r1, r2;
};

struct pf {
	struct fcb fcb;
	long pos;
	long size;
#ifndef CPM_NOUSER
	unsigned char user;	/* 0-15, the user of the directory entry */
#endif
	unsigned char use;	/* 0 free, 1 read, 2 write, 3 rdwr */
};

static struct pf files[NF];

extern int bdos(int, int);
extern void *memcpy(void *, void *, unsigned);
extern void *memset(void *, int, unsigned);

int errno;

/*
 * Set by the stdio object when it is first used.  The passes do not
 * link stdio, so this stays zero and the test costs two bytes; the
 * tools need their buffered files flushed before the fds are closed.
 */
void (*_flshhook)(void);

static unsigned char
up(unsigned char c)
{
	if (c >= 'a' && c <= 'z')
		c -= 32;
	return c;
}

#ifndef CPM_NOUSER
/*
 * Split a CP/M file spec into drive, user and name.
 *
 * The ordinary forms are "B:FILE" (drive B, current user) and
 * "FILE" (current drive and user).  CP/M's user-area idiom adds the
 * digit after the drive: "B7:FILE" is user 7 of drive B.  A bare
 * "7:FILE" is user 7 of the current drive.  Anything with a '/'
 * (the host's include paths) keeps only its last component.
 *
 * The drive comes back 0xff when the spec did not name one; the user
 * comes back 0xff when it did not name one.  The caller fills those
 * in from the current drive/user.
 */
static char *
parse_name(char *name, unsigned char *drive, unsigned char *user)
{
	char *s, *p;

	p = name;
	for (s = name; *s; s++)
		if (*s == '/' || *s == '\\')
			p = s + 1;
	s = p;
	*drive = 0xff;
	*user = 0xff;
	if ((s[0] >= 'A' && s[0] <= 'P') ||
	    (s[0] >= 'a' && s[0] <= 'p')) {
		if (s[1] >= '0' && s[1] <= '9' && s[2] == ':') {
			*drive = up(s[0]) - 'A';
			*user = s[1] - '0';
			return s + 3;
		}
		if (s[1] == ':') {
			*drive = up(s[0]) - 'A';
			return s + 2;
		}
	} else if (s[0] >= '0' && s[0] <= '9' && s[1] == ':') {
		*user = s[0] - '0';
		return s + 2;
	}
	return s;
}
#else
/*
 * The code generators only ever open the driver's CCCn.x/.ast/.dat
 * files on the current drive.  They do not need the drive/user
 * parsing or the per-file user switch, and on a 62K TPA the bytes
 * matter: the full runtime made c1 too large for fold.c.
 */
static char *
parse_name(char *name, unsigned char *drive, unsigned char *user)
{
	char *s, *p;

	p = name;
	for (s = name; *s; s++)
		if (*s == '/' || *s == '\\')
			p = s + 1;
	*drive = 0xff;
	*user = 0xff;
	return p;
}
#endif

/*
 * The name part as an 8.3 fcb.  A drive of 0xff leaves the FCB drive
 * byte zero, which means the current drive; an explicit drive is
 * stored one-based the way CP/M's FCB wants it.
 */
static void
mkfcb(struct fcb *fc, char *s, unsigned char drive)
{
	char *d;

	memset(fc, 0, 36);
	fc->dr = drive == 0xff ? 0 : drive + 1;
	d = (char *)fc->name;
	while (*s && *s != '.' && d < (char *)fc->name + 8)
		*d++ = up(*s++);
	while (d < (char *)fc->name + 8)
		*d++ = ' ';
	if (*s == '.')
		s++;
	d = (char *)fc->ft;
	while (*s && *s != '.' && d < (char *)fc->ft + 3)
		*d++ = up(*s++);
	while (d < (char *)fc->ft + 3)
		*d++ = ' ';
}

#ifndef CPM_NOUSER
/*
 * The user number is global BDOS state, re-applied to the fcb at the
 * start of every file call.  The drive is not: CP/M 3 keeps it in the
 * fcb and reselects it itself.  So the runtime caches the user it last
 * selected and changes it only when a different file is used; a run
 * of reads on one file pays no BDOS 32 at all.
 *
 * base_user is the user the program was started in; a file spec that
 * does not name a user means that one, not whichever user the last
 * D7: file switched to.  cur_user is what the BDOS currently has.
 */
static int base_user = -1;
static int cur_user = -1;

int
_cpmbase(void)
{
	if (base_user < 0) {
		base_user = bdos(32, 0xffff) & 0x0f;
		cur_user = base_user;
	}
	return base_user;
}

static void
selfile(struct pf *f)
{
	if (cur_user < 0)
		_cpmbase();
	if (cur_user != f->user) {
		bdos(32, f->user);
		cur_user = f->user;
	}
}
#endif

/* BDOS 35: record count in r0-r2, CP/M 3 byte count in s1. */
static void
setsize(struct pf *f)
{
#ifndef CPM_NOUSER
	selfile(f);
#endif
	bdos(35, (int)&f->fcb);
	f->size = (long)f->fcb.r0 | ((long)f->fcb.r1 << 8) |
	    ((long)f->fcb.r2 << 16);
	f->size *= REC;
	if (f->size && f->fcb.s1)
		f->size = f->size - REC + (f->fcb.s1 & 0x7f);
}

long
_fsize(int fd)
{
	if (fd < 0 || fd >= NF)
		return -1;
	return files[fd].size;
}

static int
rdrec(struct pf *f, long rec)
{
#ifndef CPM_NOUSER
	selfile(f);
#endif
	f->fcb.r0 = (unsigned char)rec;
	f->fcb.r1 = (unsigned char)(rec >> 8);
	f->fcb.r2 = (unsigned char)(rec >> 16);
	bdos(26, (int)DMA);
	return bdos(33, (int)&f->fcb);
}

static int
wrrec(struct pf *f, long rec, char *buf)
{
#ifndef CPM_NOUSER
	selfile(f);
#endif
	f->fcb.r0 = (unsigned char)rec;
	f->fcb.r1 = (unsigned char)(rec >> 8);
	f->fcb.r2 = (unsigned char)(rec >> 16);
	bdos(26, (int)buf);
	return bdos(34, (int)&f->fcb);
}

static int
getfile(char *name, int mode, int create)
{
	int i;
	struct pf *f;
	unsigned char dr, us;
	char *fn;

	/*
	 * Slot 2 is the console: the passes report a diagnostic with
	 * write(2, ...) and never open it as a file.  Keeping it out of
	 * the file table leaves the rest for open files.
	 */
	for (i = 0; i < NF; i++)
		if (i != 2 && !files[i].use)
			break;
	if (i == NF)
		return -1;
	f = &files[i];
	fn = parse_name(name, &dr, &us);
#ifdef CPM_NOUSER
	mkfcb(&f->fcb, fn, 0xff);
#else
	_cpmbase();
	if (us == 0xff)
		us = base_user;
	mkfcb(&f->fcb, fn, dr);
	f->user = us;
	if (cur_user != us) {
		bdos(32, us);
		cur_user = us;
	}
#endif
	if (create) {
		bdos(19, (int)&f->fcb);
		if (bdos(22, (int)&f->fcb) == -1)
			return -1;
		f->use = 2;
		f->pos = 0;
		f->size = 0;
	} else {
		if (bdos(15, (int)&f->fcb) == -1)
			return -1;
		f->use = mode == 0 ? 1 : mode == 1 ? 2 : 3;
		f->pos = 0;
		setsize(f);
	}
	return i;
}

int
open(char *name, int mode)
{
	return getfile(name, mode, 0);
}

int
creat(char *name, int mode)
{
	return getfile(name, mode, 1);
}

int
close(int fd)
{
	struct pf *f;

	if (fd < 0 || fd >= NF || !files[fd].use)
		return -1;
	f = &files[fd];
#ifndef CPM_NOUSER
	selfile(f);
#endif
	if (f->use != 1)
		f->fcb.s1 = (unsigned char)(f->pos & (REC - 1));
	/*
	 * Close every descriptor, read-only included.  The BDOS keeps
	 * the file open and locked until it is told, so a read-only
	 * stream that skipped this leaked the BDOS's file slot; the
	 * linker, which opens one library member after another, ran the
	 * machine out of them.
	 */
	bdos(16, (int)&f->fcb);
	f->use = 0;
	return 0;
}

int
read(int fd, char *buf, int n)
{
	struct pf *f;
	long rec;
	int off, size, got;

	if (fd < 0 || fd >= NF || !files[fd].use)
		return -1;
	f = &files[fd];
	got = 0;
	while (n > 0 && f->pos < f->size) {
		rec = f->pos >> 7;
		off = (int)(f->pos & (REC - 1));
		if (rdrec(f, rec))
			break;
		size = REC - off;
		if (size > n)
			size = n;
		if (f->pos + size > f->size)
			size = (int)(f->size - f->pos);
		memcpy(buf, DMA + off, size);
		buf += size;
		f->pos += size;
		n -= size;
		got += size;
	}
	return got;
}

int
write(int fd, char *buf, int n)
{
	struct pf *f;
	long rec;
	int off, size, got;

	/*
	 * fd 2 is the console, not a file slot.  The compiler passes
	 * have no stdio; errout writes the message here, and CP/M wants
	 * CRLF at the end of the line.
	 */
	if (fd == 2) {
		int i;

		for (i = 0; i < n; i++) {
			if (buf[i] == '\n')
				bdos(2, '\r');
			bdos(2, (unsigned char)buf[i]);
		}
		return n;
	}
	if (fd < 0 || fd >= NF || !files[fd].use)
		return -1;
	f = &files[fd];
	got = 0;
	while (n > 0) {
		rec = f->pos >> 7;
		off = (int)(f->pos & (REC - 1));
		size = REC - off;
		if (size > n)
			size = n;
		if (off == 0 && size == REC) {
			if (wrrec(f, rec, buf))
				return got ? got : -1;
		} else {
			/*
			 * A partial record has to be read back so the
			 * bytes already on disk survive the overlay.
			 * The test is the record, not pos < size: after
			 * an earlier write inside this same record the
			 * logical size ends where that write did, so
			 * pos == size while the record is on disk and
			 * still wants its head.
			 */
			if (rec < (f->size + REC - 1) / REC) {
				if (rdrec(f, rec))
					memset(DMA, 0, REC);
			} else
				memset(DMA, 0, REC);
			memcpy(DMA + off, buf, size);
			if (wrrec(f, rec, DMA))
				return got ? got : -1;
		}
		buf += size;
		f->pos += size;
		n -= size;
		got += size;
		if (f->pos > f->size)
			f->size = f->pos;
	}
	return got;
}

long
lseek(unsigned char fd, long off, int whence)
{
	struct pf *f;
	long pos;

	if (fd >= NF || !files[fd].use)
		return -1;
	f = &files[fd];
	switch (whence) {
	default:
		pos = off;
		break;
	case 1:
		pos = f->pos + off;
		break;
	case 2:
		pos = f->size + off;
		break;
	}
	if (pos < 0)
		return -1;
	f->pos = pos;
	return pos;
}

long
seekraw(int fd, unsigned off, int whence)
{
	return lseek((unsigned char)fd, (long)off, whence);
}

/*
 * CP/M 3 program return codes: 0000-FEFF is successful, FF00-FFFE is
 * unsuccessful, and FFFF is the BDOS 108 "get" request and cannot be
 * set.  A non-zero C exit status has to be moved into the fatal range;
 * keep the low byte except for the reserved FD/FE/FF values.
 */
static int
cpm_status(int status)
{
	unsigned code;

	if (status == 0)
		return 0;
	code = 0xff00 | (status & 0xff);
	if (code == 0xfffd || code == 0xfffe || code == 0xffff)
		code = 0xff01;
	return (int)code;
}

void
exit(int status)
{
	int i;

	if (_flshhook)
		_flshhook();
	for (i = 0; i < NF; i++)
		if (files[i].use)
			close(i);
#ifndef CPM_NOUSER
	if (base_user >= 0 && cur_user != base_user) {
		bdos(32, base_user);
		cur_user = base_user;
	}
#endif
	bdos(108, cpm_status(status));
	bdos(0, 0);
}

void
_exit(int status)
{
#ifndef CPM_NOUSER
	if (base_user >= 0 && cur_user != base_user) {
		bdos(32, base_user);
		cur_user = base_user;
	}
#endif
	bdos(108, cpm_status(status));
	bdos(0, 0);
}

unsigned
alarm(unsigned s)
{
	return 0;
}

short
signal(int s, short h)
{
	return 0;
}
