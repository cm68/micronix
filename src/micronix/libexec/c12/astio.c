/*
 * astio.c - AST file I/O
 */
#include "pass2.h"
#include "expr.h"
#include "lexeme.h"
#include "sys.h"
#include <stdarg.h>
#include <errno.h>
#ifdef DEBUG
#include <stdio.h>
#endif

extern int errno;

#ifdef DEBUG
#include "debug.h"
#endif

int infd;
int outfd;
char p2_ldlc[] = "\tld l,c\n\tld h,b\n";
char p2_ldde[] = "\tld de,%d\n\tadd hl,de\n";
char p2_pushreg[] = "\tpush %s\n\tpop hl\n";
char p2_ldlah0[] = "\tld l,a\n\tld h,0\n";
char p2_lde[] = "\tld e,a\n\tld d,0\n";
char p2_ora[] = "\tor a\n";
char p2_ldahl[] = "\tld a,(hl)\n";
char p2_ldhla[] = "\tld (hl),a\n";
char p2_exdehl[] = "\tex de,hl\n";
char p2_ldhl[] = "\tld hl,%d\n";
char p2_pushhl[] = "\tpush hl\n";
char p2_lda[] = "\tld a,%d\n";
char p2_pushbc[] = "\tpush bc\n";
char p2_ldel[] = "\tld e,l\n";
char p2_pophl[] = "\tpop hl\n";
char p2_ldal[] = "\tld a,l\n";
char p2_popde[] = "\tpop de\n";
char p2_incbc[] = "\tinc bc\n";
char p2_decbc[] = "\tdec bc\n";
char p2_popbc[] = "\tpop bc\n";
char p2_ldae[] = "\tld a,e\n";
char p2_xora[] = "\txor a\n";
static int pushback = -1;

/*
 * Current stack depth: how far SP has moved below the frame base,
 * tracked by counting the pushes and pops the code generator emits.
 * The prologue's frame allocation is not a push, so emitprolog sets
 * this once the frame is up; frame access adds it to the static slot
 * offset at emission time.
 */
int stackdepth;

/*
 * The .n sidecar, from cpp -j: identifiers crossed the front of the
 * compiler as 2-byte ids and their spellings live here - a 2-byte
 * count, a table of 2-byte offsets, then the names in id order,
 * NUL-terminated.  Ids are 1-based; 0 is reserved.  Two seeks fetch
 * any name, so nothing gets loaded.  c1 is where ids become symbols
 * again: expansion happens as names are READ, so everything
 * downstream - codegen, the peephole, our own diagnostics - sees
 * real spellings and never knows the ids existed.
 */
static int nidfd = -1;
static long nid2off = -1;	/* file offset of c0's statics section */

/*
 * Sidecar seeks use the bare syscall rather than lseek: this fd is
 * only ever read at seeked positions, nothing asks where it is, and
 * lseek - which reads the position back from the kernel and splits a
 * displacement too big for a word - has no business in c1.  What the
 * call returns is the new position now, not 0; nothing here wants
 * either.
 */
#ifdef CCC
extern long seekraw(int, unsigned, int);
#define NSEEK(fd, off) seekraw(fd, (int)(off), 0)
#define NTELL(fd) seekraw(fd, 0, 1)
#else
#define NSEEK(fd, off) lseek(fd, (long)(off), 0)
#define NTELL(fd) lseek(fd, (long)0, 1)
#endif


/* prototypes for functions defined below */
#ifdef CCC
/*
 * The only open c1 needs is read-only.  Going through libunix's open
 * wrapper pulls in its O_CREAT/O_TRUNC machinery for nothing; this is
 * the raw call, with the two-argument stack shape c1's calls already
 * use.  _openrd's second word is the flags word the wrapper would have
 * inspected; the kernel masks the access mode itself.
 */
asm {
	.text
_openrd::
	.abi	_openrd,0
	ld	(opnpath),hl
	pop	hl
	pop	hl
	ld	(opnmode),hl
	ld	hl,-4
	add	hl,sp
	ld	sp,hl
	rst	08h
	.db	000h
	.dw	opnscall
	ret	nc
	ld	hl,-1
	ret
	.data
opnscall:
	.db	0cfh
	.db	005h
opnpath:
	.dw	0
opnmode:
	.dw	0
}
#else
int
openrd(char *name, int flags)
{
	return open(name, flags);
}
#endif

void
nidopen(char *f1)
{
	/*
	 * Static, not a frame local: a 256-byte auto was the first
	 * frame local past the IY displacement range anywhere in this
	 * pass, and the layout put it on top of the caller's frame -
	 * strcpy wrote the path across main's return address, and c1
	 * under the simulator "returned" into two characters of the
	 * filename.  The big-frame layout bug is pass1's to fix; this
	 * buffer has no reason to be on the stack at all.
	 */
#ifdef CPM
	/*
	 * CP/M names are 8.3; the driver hands us the .nam path, never a
	 * directory tree.  Thirty-two is the smallest that holds a drive
	 * prefix plus 8.3, and the 96 bytes are charged to every c1 on
	 * the target.
	 */
	static char nf[32];
#else
	static char nf[128];
#endif
	unsigned char two[2], c;
	char *dot;
	int i;

	/*
	 * base.ast -> base.nam.  Cut at the LAST dot rather than
	 * assuming what follows it is one character long: this read
	 * "nf[n - 2] == '.'" when the tree file was called base.1, and
	 * silently did nothing the moment it was not.  The sidecar was
	 * then never opened, every identifier stayed the two-byte id it
	 * arrived as, and c1 emitted symbols with the raw id in them -
	 * assembler that the assembler rejected, naming a line thirty
	 * further down than the pass that wrote it.
	 */
	{
		char *s = f1, *d = nf, *dot2 = 0;

		while (*s) {
			*d = *s++;
			if (*d == '.')
				dot2 = d;
			d++;
		}
		*d = 0;
		dot = dot2;
	}
	if (dot) {
		dot[0] = '.';
		dot[1] = 'n';
		dot[2] = 'a';
		dot[3] = 'm';
		dot[4] = 0;
	}
	nidfd = openrd(nf, O_RDONLY);
	nid2off = -1;
	if (nidfd < 0)
		return;
	/*
	 * c0 appends a second section - count + the interned statics'
	 * @-forms - after pass0's names.  Find it once here: read the
	 * count, skip the offsets and score bitmap, then walk the N
	 * NUL-terminated names.  The position after that walk is the
	 * second section's count.
	 */
	if (read(nidfd, (char *)two, 2) == 2) {
		int n = two[0] | (two[1] << 8);
		NSEEK(nidfd, 2 + 2 * n + (n + 7) / 8);
		for (i = 0; i < n; i++)
			while (read(nidfd, (char *)&c, 1) == 1 && c)
				;
		nid2off = NTELL(nidfd);
	}
}

/*
 * The tail both name readers share: read up to size-1 bytes and stop
 * at the terminator, which the sidecar's names always carry.  A read
 * that overshoots into the next name is cut here.
 */
static void
nidtail(char *buf, int size)
{
	int n, i;

	n = read(nidfd, buf, size - 1);
	for (i = 0; i < n; i++)
		if (!buf[i])
			return;
	buf[i] = 0;
}

/*
 * Fetch a spelling.  The offset table gives the name's position; the
 * read overshoots into the following names and nidtail cuts it.
 */
void
nidname(unsigned short id, char *buf, int size)
{
	unsigned char two[2];

	NSEEK(nidfd, 2 + 2 * (id - 1));
	read(nidfd, (char *)two, 2);
	NSEEK(nidfd, two[0] | (two[1] << 8));
	nidtail(buf, size);
}

/*
 * Fetch the id-th interned name (1-based, in c0's spill order).  No
 * offset table - the names are NUL-terminated and scanned.  Statics are
 * few, so the byte-at-a-time walk is fine.
 */
void
nidname2(unsigned short id, char *buf, int size)
{
	unsigned char c;
	int k;

	if (nidfd < 0 || nid2off < 0)
		return;
	NSEEK(nidfd, nid2off + 2);	/* past the section-2 count */
	for (k = 0; k < (int)id - 1; k++)
		while (read(nidfd, (char *)&c, 1) == 1 && c)
			;
	nidtail(buf, size);
}

/*
 * Expand every @id in name to its spelling, into a static buffer, and
 * return the result - or name itself if there is nothing to expand.
 * Anything else passes through untouched: synthetics (L%d, str%d) and
 * plain-mode names never contain '@'.
 *
 * EVERY one.  This used to expand the first and stop, which was
 * enough while a name held at most one - "_@4" for a global, "@6" for
 * a local.  A static is "_@4.@6" now, the function it is in and then
 * its own name, and expanding the first wrote the spelling straight
 * over the rest: "_counter.n" came out as "_counter", the reference
 * pointed at the function instead of at the static, and the code read
 * and wrote the first two bytes of its own entry point.
 *
 * The rebuild goes through a buffer rather than in place, because a
 * spelling is longer than the "@6" it replaces and would otherwise
 * overwrite the text still to be read.  Static, not a frame local -
 * see the note on nidopen above.
 */
char *
namex(char *name)
{
#ifdef CPM
	static char xbuf[48];
#else
	static char xbuf[64];
#endif
	char *s, *d, *end;
	unsigned short id;

	if (nidfd < 0)
		return name;
	for (s = name; *s && *s != '@'; s++)
		;
	if (!*s)
		return name;		/* nothing to expand */

	s = name;
	d = xbuf;
	end = xbuf + sizeof(xbuf) - 1;
	while (*s && d < end) {
		if (*s == '@' && s[1] >= '0' && s[1] <= '9') {
			id = 0;
			for (s++; *s >= '0' && *s <= '9'; s++)
				id = id * 10 + (*s - '0');
			nidname(id, d, end - d);
			while (*d)
				d++;
		} else {
			*d++ = *s++;
		}
	}
	*d = 0;
	return xbuf;
}

/*
 * namex into buf, in place and bounded by size.  The function name is
 * expanded this way - it stays in its static buffer, spelling and all,
 * because the label and the epilogue both print it.
 */
void
nidxp(char *buf, int size)
{
	char *x = namex(buf);

	if (x != buf) {
		char *s = x, *d = buf;
		for (; *s && size > 1; size--)
			*d++ = *s++;
		*d = 0;
	}
}

/*
 * Prefix + unsigned decimal, for the few names c1 has to spell
 * into a buffer.  This replaces fmtstr here: the two forms below are
 * all this pass needs, and keeping _fmtstr out of the image saves it
 * a large part of the little room the Z280 footprint leaves.
 */
char *
fmtpre(char *buf, char *pre, unsigned int v)
{
	char *d = buf;
	char *p;
	char c;

	while (*pre)
		*d++ = *pre++;
	p = d;
	do {
		*d++ = '0' + v % 10;
		v /= 10;
	} while (v);
	*d = 0;
	d--;
	while (p < d) {
		c = *p;
		*p++ = *d;
		*d-- = c;
	}
	return buf;
}

/*
 * Spell a symbol name.  The id rides the char* name field of a
 * SYM/SYMREF and the kind its nored high bits (expr.h NK_*): a global
 * gets the underscore, a static is the one compound form c0 interned
 * (nidname fetches its @id-form, namex expands the function id inside
 * it), a string/label is spelled from the id alone.
 */
char *
symname(int kind, char *nameid)
{
	static char buf[32];
	static char tmp[24];
	unsigned short id = (unsigned short)(int)nameid;

	switch (kind) {
	case NK_GLOBAL:
		if (nidfd < 0)
			return "";
		buf[0] = '_';
		nidname(id, buf + 1, sizeof(buf) - 1);
		return buf;
	case NK_LOCAL:
		if (nidfd < 0)
			return "";
		nidname(id, buf, sizeof(buf));
		return buf;
	case NK_STATIC:
		if (nidfd < 0 || nid2off < 0)
			return "";
		nidname2(id, tmp, sizeof(tmp));	/* _@func.N */
		return namex(tmp);		/* _func.N */
	case NK_STRING:
		return fmtpre(buf, "str", id);
	case NK_LABEL:
		return fmtpre(buf, "L", id);
	}
	return "";
}

/*
 * Every write to the assembly output is checked.
 *
 * A full filesystem fails the write with ENOSPC and nothing above it
 * looks: c1 used to exit zero with a truncated .s, and the driver
 * went on to assemble and link whatever had arrived.  Fail here,
 * while the reason still names the write and not the code.
 */
static void
outfailed(void)
{
	errout(errno == ENOSPC ?
	    "c1: no space left on device\n" :
	    "c1: cannot write output file\n");
	exit(1);
}

static void
outbytes(char *p, int n)
{
	if (write(outfd, p, n) != n)
		outfailed();
}

void
out(char *s)
{
	register char *p;

	/*
	 * Keep the stack depth in step with what is written.  Only the
	 * tab-prefixed push/pop mnemonics and the qst call that consumes
	 * a staged pointer count; a straight scan needs no strstr.
	 */
	for (p = s; *p; p++) {
		if (*p != '\t')
			continue;
		if (p[1] == 'p' && p[2] == 'u' && p[3] == 's' &&
		    p[4] == 'h')
			stackdepth += 2;
		else if (p[1] == 'p' && p[2] == 'o' && p[3] == 'p')
			stackdepth -= 2;
		else if (p[1] == 'c' && p[2] == 'a' && p[3] == 'l' &&
			 p[4] == 'l' && p[5] == ' ' && p[6] == 'q' &&
			 p[7] == 's' && p[8] == 't' && p[9] == '\n')
			stackdepth -= 2;
	}
	outbytes(s, strlen(s));
}

/*
 * Formatted emission.  One call where a chain of out/outd/outc calls
 * stood: each call site in the code generator costs code.  Not a
 * printf - the templates only ever splice a number, a name or a
 * register letter into literal text, so %d, %s and %c are the whole
 * vocabulary.
 */
void
outf(char *fmt, ...)
{
	va_list ap;
	register char *p = fmt;
	char *q;

	va_start(ap, fmt);
	q = p;
	while (*p) {
		if (*p != '%') {
			p++;
			continue;
		}
		if (p > q)
			outbytes(q, p - q);
		p++;
		if (*p == 's')
			out(va_arg(ap, char *));
		else if (*p == 'c')
			outc(va_arg(ap, int));
		else
			outd(va_arg(ap, int));
		p++;
		q = p;
	}
	if (p > q)
		outbytes(q, p - q);
	va_end(ap);
}

void
outc(char c)
{
	outbytes(&c, 1);
}

/*
 * Negating before converting cannot represent the most negative int,
 * which stayed negative and turned every digit into whatever character
 * sits that far below '0'.  Build the digits from the negative side
 * instead, where every value is representable.
 */
void
outd(int n)
{
	char buf[12];
	register char *p = buf + 11;
	unsigned char neg;

	/*
	 * Both builds must SPELL a word the same way, or the self-built
	 * compiler's output text never matches the host's: 0xffff is
	 * -1 in a 16-bit int and 65535 in a 32-bit one.  The Z80 form
	 * is the canonical one - the host narrows to match.
	 */
	n = (short)n;
	neg = n < 0;
	if (!neg) n = -n;
	*p = 0;
	do { *--p = '0' - n % 10; n /= 10; } while (n);
	if (neg) *--p = '-';
	out(p);
}

/*
 * The same word, spelled without a sign.
 *
 * outd() narrows to a signed short so both builds spell a word alike,
 * and for an ADDRESS that canonical choice is the wrong one: pass1
 * hands 0xf000 down as -4096, and asz answers "invalid operand" to
 *
 *	ld (-4096),hl
 *
 * which is every memory mapped device on the machine.  Unsigned is
 * just as canonical - 16 bits either way, and the host narrows to
 * the same 16 - so this is the same guarantee with the sign dropped.
 * A displacement like (ix-5) still goes through outd, where the sign
 * is the point.
 */
void
outu(int n)
{
	char buf[8];
	register char *p = buf + 7;
	unsigned int v = (unsigned short)n;

	*p = 0;
	do { *--p = '0' + v % 10; v /= 10; } while (v);
	out(p);
}

/*
 * Copy pass1's assembly output (globals, string literals, file-scope
 * asm) through to our output, then select .text for the code we are
 * about to generate.  The .2 stream starts in .text and emits its own
 * segment directives as it goes, so it needs no preamble.
 */
/*
 * The id-expanding copy: @id becomes its spelling except inside
 * string data, where an @ followed by digits is just text.  A
 * backslash escapes the next character within quotes.  Output is
 * batched - a write per character is a syscall per character, and
 * under the simulator those are the whole bill.
 */
#ifdef CPM
static char cxbuf[48];
#else
static char cxbuf[64];
#endif
static int cxn;

void
cxput(char c)
{
	cxbuf[cxn++] = c;
	if (cxn == sizeof(cxbuf)) {
		outbytes(cxbuf, cxn);
		cxn = 0;
	}
}

void
copyxp(void)
{
	char buf[64];
	char nam[20];
	char *s;
	int n, i;
	char c;
	char inq = 0, esc = 0;
	char at = 0;		/* digits collected after '@', +1 */
	unsigned short id = 0;

	while ((n = read(in2fd, buf, sizeof(buf))) > 0) {
		for (i = 0; i < n; i++) {
			c = buf[i];
			if (at) {
				if (c >= '0' && c <= '9') {
					id = id * 10 + (c - '0');
					at = 2;
					continue;
				}
				if (at > 1) {	/* a bare '@' is just text */
					nidname(id, nam, sizeof(nam));
					for (s = nam; *s; s++)
						cxput(*s);
				} else {
					cxput('@');
				}
				at = 0;
			}
			if (inq) {
				if (esc)
					esc = 0;
				else if (c == '\\')
					esc = 1;
				else if (c == '"')
					inq = 0;
			} else if (c == '"') {
				inq = 1;
			} else if (c == '@') {
				at = 1;
				id = 0;
				continue;
			}
			cxput(c);
		}
	}
	if (at > 1) {
		nidname(id, nam, sizeof(nam));
		for (s = nam; *s; s++)
			cxput(*s);
	} else if (at) {
		cxput('@');
	}
	if (cxn)
		outbytes(cxbuf, cxn);
}

void
copyinit(void)
{
	char buf[64];
	int n;

	if (nidfd < 0) {
		while ((n = read(in2fd, buf, sizeof(buf))) > 0)
			outbytes(buf, n);
	} else {
		copyxp();
	}
	out("\t.text\n");
}

unsigned char
read1(void)
{
	unsigned char c;
	if (pushback >= 0) {
		c = pushback;
		pushback = -1;
	} else {
		c = read(infd, &c, 1) == 1 ? c : E_O_F;
	}
#ifdef DEBUG
	if (VERBOSE(V_IO))
		fprintf(stderr, "read1: %d (0x%02x) '%c'\n", c, c,
			(c >= 32 && c < 127) ? c : '.');
#endif
	return c;
}

void
unread1(unsigned char c)
{
	pushback = c;
}

unsigned short
read2(void)
{
	unsigned char buf[2];
	unsigned short v;
	read(infd, buf, 2);
	v = buf[0] | (buf[1] << 8);
#ifdef DEBUG
	if (VERBOSE(V_IO))
		fprintf(stderr, "read2: %u (0x%04x)\n", v, v);
#endif
	return v;
}

/*
 * The four bytes land in val4 and the function returns nothing.  A
 * long return travels in HL:DE, and the one caller stored it into a
 * local just to push it again; longs are expensive here and rare in
 * the source, so the value goes to memory once and stays there.
 *
 * The file is little-endian by definition - write4 on the other side
 * puts the low byte first - and this used to read the four bytes
 * straight into val4 because the machine laid a long down the same
 * way.  It does not any more: the HIGH word is at the lower address
 * now (QLONG.md, NUXI), so reading the file into the value would land
 * the halves the wrong way round.  The bytes are assembled instead,
 * which says what the file means without depending on either layout.
 */
unsigned long val4;

void
read4(void)
{
#ifdef CCC
	/*
	 * The four bytes are a long the way this machine lays one down,
	 * so they are read into the value and that is the whole of it.
	 */
	read(infd, (char *)&val4, 4);
#else
	/*
	 * The host lays a long down the other way and is not short of
	 * cycles, so it does the work: this is emit4 backwards.  Widened
	 * before each shift, not after - these are unsigned char, so the
	 * shift would be done at int width, and an int is 16 bits on the
	 * machine this same source has to compile for, where any byte
	 * with its top bit set would shift into the sign and then
	 * sign-extend on the way into the long.
	 */
	unsigned char buf[4];

	read(infd, (char *)buf, 4);
	val4 = ((unsigned long)buf[1] << 24) | ((unsigned long)buf[0] << 16) |
	       ((unsigned long)buf[3] << 8) | (unsigned long)buf[2];
#endif
#ifdef DEBUG
	if (VERBOSE(V_IO))
		fprintf(stderr, "read4: %lu (0x%08lx)\n", val4, val4);
#endif
}

/*
 * Read a counted string.  The size is not optional: the length comes
 * off the file as a byte, so it can say up to 255, and a name that
 * exactly filled its buffer put the terminator one past the end.  What
 * followed became part of the name - a 16-character label came out with
 * a stray byte in the middle of it and the assembler stopped on a
 * symbol nobody wrote.
 */
void
readS(char *buf, int size)
{
	unsigned char len = read1();
	int keep = len < size - 1 ? len : size - 1;
	int over = len - keep;
	char waste;

	read(infd, buf, keep);
	buf[keep] = 0;
	while (over-- > 0)		/* the rest still has to come off */
		read(infd, &waste, 1);
#ifdef DEBUG
	if (VERBOSE(V_IO))
		fprintf(stderr, "readS: \"%s\" (len=%d)\n", buf, len);
#endif
}

/* vim: set tabstop=4 shiftwidth=4 noexpandtab: */
