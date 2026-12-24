/*
 * p1drv.c - the file calls only the driver and the tools make.
 *
 * The compiler passes link p1cpm.o, not this: a pass never unlinks a
 * file or asks whether one is readable, and getpid means nothing on
 * CP/M.  Keeping them here leaves those bytes out of every pass.
 */
#define NF	6
#define REC	128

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

extern int bdos(int, int);
extern void *memset(void *, int, unsigned);
extern int _cpmbase(void);

static unsigned char
up(unsigned char c)
{
	if (c >= 'a' && c <= 'z')
		c -= 32;
	return c;
}

/*
 * Split a CP/M file spec into drive, user and name.  "B7:FILE" is
 * user 7 of drive B; "B:FILE" is drive B, current user; "7:FILE" is
 * user 7 of the current drive.  0xff means the spec did not say.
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

int
unlink(char *name)
{
	struct fcb fc;
	unsigned char dr, us, su, bu;
	char *fn;
	int r;

	su = bdos(32, 0xffff) & 0x0f;
	bu = _cpmbase();
	fn = parse_name(name, &dr, &us);
	if (us == 0xff)
		us = bu;
	if (us != su)
		bdos(32, us);
	mkfcb(&fc, fn, dr);
	r = bdos(19, (int)&fc);
	if (us != su)
		bdos(32, su);
	if (r == -1)
		return -1;
	return 0;
}

int
access(char *name, int mode)
{
	struct fcb fc;
	unsigned char dr, us, su, bu;
	char *fn;
	int r;

	su = bdos(32, 0xffff) & 0x0f;
	bu = _cpmbase();
	fn = parse_name(name, &dr, &us);
	if (us == 0xff)
		us = bu;
	if (us != su)
		bdos(32, us);
	mkfcb(&fc, fn, dr);
	r = bdos(15, (int)&fc);
	if (r != -1)
		bdos(16, (int)&fc);
	if (us != su)
		bdos(32, su);
	if (r == -1)
		return -1;
	return 0;
}

int
getpid(void)
{
	return 1;
}

/* vim: set tabstop=4 shiftwidth=4 noexpandtab: */
