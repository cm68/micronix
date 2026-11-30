/*
 * j-random utility functions
 * these are mostly prime candidates for assembly code
 */

#include <stdarg.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include "libutil.h"
#include <fcntl.h>
#include <errno.h>

extern int errno;

extern char *nameOf(unsigned short id);	/* lexread.c */

#ifndef PSIZE
#define PSIZE 80
#endif

#ifdef DEBUG
/* Forward declaration - only used for DEBUG builds */
int fdprintf(unsigned char fd, char *fmt, ...);
#endif

/*
 * The name a static is emitted under.
 *
 * It used to be S<n> and nothing else - a counter, carrying none of
 * what the programmer called the thing.  A symbol table full of S4
 * and S17 tells a debugger, or anyone reading an object, nothing at
 * all, and the statics are exactly what one wants to see: they are
 * the file's private state.
 *
 * The source name, qualified by the scope it was written in.  A
 * static at file scope is "_name"; one inside a function is
 * "_func.name", because the function is what makes it unique - two
 * functions in micronix's queue.c each declare "static struct cblock
 * *new, *old", and ten of its forty kernel sources repeat a static
 * name somewhere.  Two labels of one name in one assembly is a
 * duplicate the assembler refuses long before any linker could
 * uniquify it, and the lexical scope settles it without this pass
 * having to remember every static name in the file - which matters,
 * because it has to run on a Z80.
 *
 * The function is not always enough.  A static in a nested block is
 * still inside one function, and two sibling blocks may each declare
 * one of the same name - legal, and rt_statloc does it on purpose.
 * Those get the counter as well, which is what sid is; a plain
 * function-body static does not need it and does not carry it.
 *
 * The linker's job is the other half: these are local symbols, so
 * nothing resolves against them, and two objects may each have a
 * _f.n without either being wrong.
 */
char *
staticName(char *buf, unsigned short id, unsigned short fid,
    unsigned char sid)
{
	if (!fid)
		return fmtstr(buf, "_%s", nameOf(id));
	return fmtstr(fmtstr(buf, "_%s", nameOf(fid)), ".%d", sid - 1);
}

#ifdef __GNUC__
char patspace[PSIZE];

char *
bitdef(unsigned char v, char **defs)
{
	unsigned char i = 0x01;
	char *patptr;
	unsigned char sep = 0;

	patptr = patspace;
	*patptr = 0;

    while (i) {
		if ((v & i) && *defs) {
			if (sep++) {
				strcat(patptr, ",");
			}
			strcat(patptr, *defs);
		}
        i = i * 2;
        defs++;
	}
	return patptr;
}
#endif

#ifdef DEBUG
/*
 * append string s at d
 */
void
append(char *d, char *s)
{
    while (*s) {
        *d++ = *s++;
    }
    *d = 0;
}

char
iswhite(unsigned char c)
{
    switch (c) {
    case ' ': case '\t': case '\n':
        return 1;
    default:
        return 0;
    }
}

char xxbuf[200];

void
hexdump(char *tag, char *h, int l)
{
    int i;
    char *z = xxbuf;
    unsigned char c;

    strcpy(xxbuf, tag);

    for (i = 0; i < l; i++) {
        c = h[i];
        if ((i % 16) == 0) {
            fdprintf(2," %s\n%04x  ", xxbuf, i);
            z = xxbuf;
            *z = 0;
        }
        fdprintf(2,"%02x ", c);
        if ((i % 4) == 3) printf(" ");
        if ((c < ' ') || (c > 0x7e)) c = '.';
        *z++ = c;
        *z = 0;
    }
    while ((i++ % 16) != 0) {
        if ((i % 4) == 3) printf(" ");
        fdprintf(2,"   ");
    }
    printf(" %s\n", xxbuf);
}

/*
 * return the index in an array of the first occurrance of a char
 * return 0xff for miss
 */
unsigned char
lookupc(char *s, char c)
{
    unsigned char i;
    for (i = 0; s[i]; i++) {
        if (c == s[i]) {
            return i;
        }
    }
    return 0xff;
}

/*
 * fdprintf - printf-like function that writes to a Unix file descriptor
 * Uses sprintf to format to a static buffer, then writes via write() syscall
 */
int
fdprintf(unsigned char fd, char *fmt, ...)
{
    static char buf[1024];
    va_list args;
    int len;
    int result;

    va_start(args, fmt);
    len = vsprintf(buf, fmt, args);
    va_end(args);

    if (len > 0) {
        result = write(fd, buf, len);
        return result;
    }

    return len;
}

/*
 * fdputs - write a string to a Unix file descriptor
 * More efficient than fdprintf for simple string output (no formatting overhead)
 */
int
fdputs(unsigned char fd, char *s)
{
    int len;

    len = strlen(s);
    if (len > 0) {
        return write(fd, s, len);
    }
    return 0;
}
#endif

/*
 * Every output write is checked.  A full filesystem answers ENOSPC
 * and c0 used to ignore it, handing c1 a truncated AST or assembly
 * stream; the failure then surfaced in the wrong pass, naming the
 * source instead of the write.
 */
static void
outfailed(void)
{
	char *m = errno == ENOSPC ?
		"c0: no space left on device\n" :
		"c0: cannot write output file\n";

	write(2, m, strlen(m));
	exit(1);
}

static void
outbytes(int fd, char *p, int n)
{
	if (write(fd, p, n) != n)
		outfailed();
}

/* Binary AST emission helpers */
extern unsigned char astFd;

void emit1(unsigned char b)
{
	outbytes(astFd, (char *)&b, 1);
}

void emit2(unsigned short w)
{
	unsigned char buf[2];
	buf[0] = w & 0xff;
	buf[1] = (w >> 8) & 0xff;
	outbytes(astFd, (char *)buf, 2);
}

/*
 * A long goes into the AST laid out the way the machine lays one down
 * - high word first, each word little-endian within itself - so the
 * Z80 build stores it and pass2 loads it and neither shifts anything.
 * See QLONG.md and NUXI; read4 on the other side is this backwards.
 */
void emit4(unsigned long l)
{
	unsigned char buf[4];

#ifdef CCC
	*(unsigned long *)buf = l;
#else
	buf[0] = (l >> 16) & 0xff;
	buf[1] = (l >> 24) & 0xff;
	buf[2] = l & 0xff;
	buf[3] = (l >> 8) & 0xff;
#endif
	outbytes(astFd, (char *)buf, 4);
}

void emitN(char *s, unsigned char len)
{
	emit1(len);
	if (len > 0)
		outbytes(astFd, s, len);
}

void emitS(char *s)
{
	emitN(s, strlen(s));
}

/*
 * Interning: the full @id-form name -> a single id, so c1 carries a
 * 2-byte id instead of a strdup'd string.  Only c0 sees a whole name:
 * pass0 tokenizes each identifier separately, so a static's "_@4.@6"
 * is assembled here and nowhere else.  Linear table - a file has a few
 * hundred distinct names and this runs once per name.
 *
 * The table is galloc'd, not static: c0's heap is what is left of 64k
 * after the image, and a six-kilobyte .bss wedge of this would be six
 * kilobytes the symbol table cannot use.  A one-shot allocation from
 * the heap instead rides alongside the symbol table and returns it all
 * at exit.
 */
#define ITMAX0  16
#define ITBUF0  176

struct iblock {
    struct iblock *next;
    unsigned short max;     /* entries in this block */
    unsigned short n;       /* entries used */
    unsigned short used;    /* name bytes used */
    unsigned short bufsz;
};

static struct iblock *ithead;
static struct iblock *ittail;
static unsigned short nicnt;

extern char *galloc(unsigned int size);	/* error.c: calloc, fatal on OOM */

#define ITIDS(b)    ((unsigned short *)((char *)(b) + sizeof(struct iblock)))
#define ITOFFS(b)   ((unsigned short *)((char *)(b) + sizeof(struct iblock) + 2 * (b)->max))
#define ITBYTES(b)  ((char *)(b) + sizeof(struct iblock) + 4 * (b)->max)

/*
 * A block of entries and their name bytes, one allocation.  Blocks are
 * chained rather than a single table grown by copying: the copy holds
 * the old table and the new at once, and on the machine that is the
 * allocation that does not fit.  A lookup walks the chain - there are
 * a few blocks, and the walk is once per emitted static.
 */
static struct iblock *
itblock(unsigned short need)
{
    struct iblock *b;

    b = (struct iblock *)galloc(sizeof(struct iblock) + 4 * ITMAX0 +
        (need > ITBUF0 ? need : ITBUF0));
    b->next = 0;
    b->max = ITMAX0;
    b->bufsz = (need > ITBUF0 ? need : ITBUF0);
    if (ittail)
        ittail->next = b;
    else
        ithead = b;
    ittail = b;
    return b;
}

unsigned short
intern(char *name)
{
    struct iblock *b;
    unsigned short i, len;

    for (b = ithead; b; b = b->next)
        for (i = 0; i < b->n; i++)
            if (strcmp(ITBYTES(b) + ITOFFS(b)[i], name) == 0)
                return ITIDS(b)[i];
    len = strlen(name) + 1;
    b = ittail;
    if (!b || b->n >= b->max || b->used + len > b->bufsz)
        b = itblock(len);
    ITOFFS(b)[b->n] = b->used;
    strcpy(ITBYTES(b) + b->used, name);
    b->used += len;
    ITIDS(b)[b->n] = ++nicnt;
    b->n++;
    return nicnt;
}

/*
 * Append the interned names to pass0's .nam as a second section: count
 * (M) + the NUL-terminated static @id-forms, one per interned id in
 * order.  c1 scans it for the NK_STATIC id.  Appending is far cheaper
 * than rewriting the .nam in place (its offset array + score bitmap
 * would all shift), and the whole thing is skipped when a file has no
 * statics.
 */
void
namWrite(char *o1)
{
	static char nf[128];
	unsigned char two[2];
	struct iblock *b;
	int n, fd, i;

	if (!nicnt)
		return;
	strcpy(nf, o1);
	n = strlen(nf);
	strcpy(nf + n - 3, "nam");	/* base.ast -> base.nam */
	fd = open(nf, 1);		/* O_WRONLY, no truncation */
	if (fd < 0)
		outfailed();
	lseek(fd, 0, SEEK_END);
	two[0] = nicnt & 0xff;
	two[1] = (nicnt >> 8) & 0xff;
	outbytes(fd, (char *)two, 2);
	for (b = ithead; b; b = b->next)
		for (i = 0; i < b->n; i++)
			outbytes(fd, ITBYTES(b) + ITOFFS(b)[i],
			    strlen(ITBYTES(b) + ITOFFS(b)[i]) + 1);
	close(fd);
}

/* raw bytes, no length prefix - caller emits the count */
void emitRaw(char *s, unsigned short len)
{
	if (len > 0)
		outbytes(astFd, s, len);
}

/*
 * Position control for the .ast being written.  A count that is only
 * known when its block or function ends is written as a placeholder
 * and filled in from here; the file is a plain seekable file and the
 * writes are raw.
 */
long
astTell(void)
{
	return lseek(astFd, 0L, SEEK_CUR);
}

void
astPut1(long off, unsigned char v)
{
	long save = astTell();

	lseek(astFd, off, SEEK_SET);
	outbytes(astFd, (char *)&v, 1);
	lseek(astFd, save, SEEK_SET);
}

/* Assembly output helpers - write to asmFd */
extern unsigned char asmFd;

void asmStr(char *s)
{
	outbytes(asmFd, s, strlen(s));
}

void asmLine(char *s)
{
	asmStr(s);
	outbytes(asmFd, "\n", 1);
}

void asmLabel(char *name)
{
	asmStr(name);
	asmLine(":");
}

void asmDb(int val)
{
	char buf[16];
	fmtstr(buf, "\t.db %d", val & 0xff);
	asmLine(buf);
}

/*
 * Check if a character is printable ASCII for string literals.
 * Excludes the double quote that ends an asz string and the
 * backslash that starts an escape inside one.
 */
int
isPrintable(unsigned char c)
{
	return c >= 0x20 && c <= 0x7e && c != '"' && c != '\\';
}

char asciibuf[64];
/*
 * Emit a string as .db with ASCII literals and hex for non-printable.
 * Groups printable chars up to 60, breaks on non-printable.
 * Format: .db "text", 0x##, "more text", 0x0
 * asz takes strings in double quotes; single quotes are char literals.
 */
void asmDbStr(unsigned char *data, int len)
{
	char *p;
	int i, start, runlen;
	unsigned char c;
	int needcomma;

	asmStr("\t.db ");
	needcomma = 0;

	i = 0;
	while (i <= len) {  /* <= to include null terminator */
		c = (i < len) ? data[i] : 0;

		/* Check for printable run */
		if (isPrintable(c)) {
			start = i;
			runlen = 0;
			while (i <= len && runlen < 60) {
				c = (i < len) ? data[i] : 0;
				if (!isPrintable(c))
					break;
				runlen++;
				i++;
			}
			/* Emit the printable run as "string" */
			if (needcomma)
				asmStr(", ");
			asmStr("\"");
			p = asciibuf;
			while (start < i) {
				*p++ = data[start++];
			}
			*p = 0;
			asmStr(asciibuf);
			asmStr("\"");
			needcomma = 1;
		} else {
			/* Emit non-printable as hex */
			if (needcomma)
				asmStr(", ");
			fmtstr(asciibuf, "0x%c%c",
			    "0123456789abcdef"[(c >> 4) & 0xf],
			    "0123456789abcdef"[c & 0xf]);
			asmStr(asciibuf);
			needcomma = 1;
			i++;
		}
	}
	asmStr("\n");
}

void asmDw(int val)
{
	char buf[16];
	/* both builds must SPELL a word the same way; the 16-bit form
	 * is canonical, exactly as pass2's outd narrows.  The long
	 * masking this replaces printed 65535 on the host and -1 from
	 * the self-hosted build anyway - the mask vanished somewhere in
	 * the long path - and the assembler reads both the same. */
	fmtstr(buf, "\t.dw %d", (int)(short)val);
	asmLine(buf);
}

void asmDwSym(char *name)
{
	asmStr("\t.dw ");
	asmLine(name);
}

void asmDs(int size)
{
	char buf[16];
	fmtstr(buf, "\t.ds %d", size);
	asmLine(buf);
}

/* Segment tracking - emit .text/.data/.bss only when segment changes */
static unsigned char curSeg = 0;  /* SEG_TEXT */

void setSeg(unsigned char seg)
{
	if (seg == curSeg)
		return;
	curSeg = seg;
	switch (seg) {
	case 0: asmLine("\t.text"); break;  /* SEG_TEXT */
	case 1: asmLine("\t.data"); break;  /* SEG_DATA */
	case 2: asmLine("\t.bss"); break;   /* SEG_BSS */
	}
}

/*
 * vim: tabstop=4 shiftwidth=4 expandtab:
 */
