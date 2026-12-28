/*
 * asz main file - arg processing and file handling
 * used to be trasm.  see README and LICENSE files
 *
 * /usr/src/cmd/asz/asz.c
 *
 * this file has interpolated the original sio.c
 * because it became almost trivial after the buffer stuff was
 * stripped out
 *
 * this file mostly rewritten because it had truly lame file name
 * handling:  output only went to a.out, and all specified files
 * were assembled into it.
 *
 * now, instead, for a file foo.s, we write foo.o as the gods intended
 *
 * on top of that, we assemble stdin to a.out
 */

#ifdef linux
#include <stdlib.h>
#include <unistd.h>
#include <stdio.h>
#include <string.h>
#include <signal.h>
#else
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#endif
#include <fcntl.h>
#include <stdarg.h>
#ifdef CPM
extern int bdos(int, int);
#endif

#include "asm.h"

#ifdef CCC
/* no stdio to flush on exit */
void
_cleanup(void)
{
}
#endif

#ifdef DEBUG
char verbose;
#endif

char m_flag;
char n_flag;
char no_relax;  /* -8: no jp->jr relaxation (8080 mode) */
char z280_flag; /* -2: enable Z280 instructions and addressing modes */

char *progname;

int lineNum;

int outfd = -1;
int tmpfd = -1;
int relfd = -1;         /* relocation scratch - see add_reloc in asm.c */
int infd = -1;
int inbuffd = -1;
char std_in;

/*
 * write a whole block to a descriptor
 */
void
wrall(fd, buf, n)
int fd;
char *buf;
int n;
{
    int k;

    while (n > 0) {
        k = write(fd, buf, n);
        if (k <= 0)
            return;
        buf += k;
        n -= k;
    }
}

#ifdef CPM
#define OUTFD 2
#else
#define OUTFD 1
#endif

void
say(s)
char *s;
{
    wrall(OUTFD, s, strlen(s));
}

void
errs(s)
char *s;
{
    wrall(2, s, strlen(s));
}

void
fail(msg, arg)
char *msg;
char *arg;
{
    say(msg);
    say(arg);
    say("\n");
    exit(1);
}

#ifdef CCC
extern long seekraw(int, unsigned, int);
#endif

void
seek0(fd)
int fd;
{
#ifdef CCC
    seekraw(fd, 0, 0);
#else
    lseek(fd, 0L, SEEK_SET);
#endif
}

char *
putdecw(p, n, w)
char *p;
int n;
int w;
{
    char tmp[8];
    int i = 0;

    do {
        tmp[i++] = '0' + n % 10;
        n /= 10;
    } while (n);
    while (i < w)
        tmp[i++] = '0';
    while (i > 0)
        *p++ = tmp[--i];
    *p = 0;
    return p;
}

char *
putdec(p, n)
char *p;
int n;
{
    return putdecw(p, n, 0);
}

char *
puthex(p, n, w)
char *p;
unsigned n;
int w;
{
    char *d = "0123456789abcdef";
    int i;

    for (i = w - 1; i >= 0; i--) {
        p[i] = d[n & 15];
        n >>= 4;
    }
    p += w;
    *p = 0;
    return p;
}

void
sayint(n)
int n;
{
    char b[12];
    char *p;

    p = putdec(b, n);
    wrall(OUTFD, b, p - b);
}

void
saywhere()
{
    say(infile);
    say(":");
    sayint(lineNum);
    say(" ");
}

static char outb[128];
static char tmpb[128];
static int olen;
static int tlen;

void
flushout()
{
    if (olen) {
        wrall(outfd, outb, olen);
        olen = 0;
    }
    if (tlen) {
        wrall(tmpfd, tmpb, tlen);
        tlen = 0;
    }
}

/*
 * outputs a byte onto output file
 *
 * out = byte to output
 */
void
outbyte(out)
char out;
{

#ifdef DEBUG
    if (verbose > 4)
        printf("outbyte: 0x%x\n", out);
#endif

    outb[olen++] = out;
    if (olen == sizeof(outb)) {
        wrall(outfd, outb, olen);
        olen = 0;
    }
}

/*
 * writes a byte to the temp file
 *
 * tmp = byte to write to tmp
 */
void
outtmp(tmp)
char tmp;
{
#ifdef DEBUG
    if (verbose > 4)
        printf("outtmp: 0x%x\n", tmp);
#endif
    tmpb[tlen++] = tmp;
    if (tlen == sizeof(tmpb)) {
        wrall(tmpfd, tmpb, tlen);
        tlen = 0;
    }
}

/*
 * Signal handler for assembly timeout
 *
 * Catches SIGALRM to detect infinite loops or hangs during assembly.
 * The main() function sets a 5-second alarm that triggers this handler
 * if assembly doesn't complete in time.
 */
#ifdef linux
void
timeoutHdlr(int sig)
{
    errs("\n\n*** TIMEOUT after 5 seconds ***\n");
    exit(1);
}
#endif

/*
 * print usage message
 */
void
usage()
{
	errs("usage: ");
	errs(progname);
	errs(" [-vmn982l] [ -D name ] [ -o <objectfile> ] [<sourcefile>]\n\t-v\tincrease verbosity\n");
	errs("\t-l\twrite a listing (<source>.lst): address, bytes, source, symbols\n");
	errs("\t-9\t9 character symbol names (default 15)\n");
	errs("\t-8\t8080 mode (no jp->jr relaxation)\n");
	errs("\t-2\tZ280 mode (Z280 instructions and addressing modes)\n");
	errs("\t-D name\tdefine a name for #ifdef/#ifndef\n");
	errs("\t-n\tno timeout\n");
	exit(1);
}

char *infile;
char *outfile;
char tmpbuf[128];

#define T_BIAS  0x80
#define T_EOF   (T_BIAS + 42)
#define FILEBUFSIZE 256


/*
 * Long enough for the longest data line the compiler emits: the
 * string pool writes whole pooled literals as one .db, and rewrite.c
 * carries text templates that spell past 800 characters.  256 was
 * the old size, and a longer line was TRUNCATED SILENTLY - the tail
 * of pass2's long-negate template simply left the binary, and the
 * self-hosted compiler printed the next literal in the pool where
 * "ld h,a" should have been.
 */
/*
 * 512, and it was 1024.  It only ever holds a line of CODE now -
 * get_line consumes a comment where it starts rather than copying it
 * in to be cut out later - and the longest the compiler emits is 270
 * characters, a .db of rule text in c1/rules.s.  The longest in any
 * hand-written assembly in the tree is 82.
 *
 * Not smaller than that.  Overflow here is gripe("line too long"),
 * which stops the build, and a .db line is generated from tables that
 * can grow; 512 is most of twice the largest ever seen.
 */
unsigned char linebuf[512];
unsigned char *lineptr = linebuf;
char l_flag;                    /* -l: write a listing file */
int lstfd = -1;
unsigned char filebuf[FILEBUFSIZE+1];
unsigned char *limit = 0;
unsigned char *inptr = 0;
char saw_eof;  /* set when CP/M EOF (^Z) encountered */

extern char pass;

void gripe(char *);

/*
 * #ifdef/#ifndef support.
 *
 * These conditionals deliberately test only names supplied with -D on
 * the assembler command line.  They are therefore the same in both
 * assembly passes, unlike assembler symbols, which pass 0 discovers as
 * it goes.  The line reader handles the directives before the tokenizer
 * sees them, so inactive lines are never assembled.
 */
#define MAXDEFS  16
#define MAXCOND  8

static char *defines[MAXDEFS];
static unsigned char ndefines;

struct condstate {
    unsigned char parent;
    unsigned char active;
    unsigned char else_seen;
};

static struct condstate condstack[MAXCOND];
static unsigned char ncond;
static unsigned char condactive = 1;

static void
add_define(name)
char *name;
{
    if (ndefines >= MAXDEFS)
        fail("too many -D names ", name);
    defines[ndefines++] = name;
}

static unsigned char
is_defined(p, len)
char *p;
int len;
{
    int i, j;
    char *q;

    for (i = 0; i < ndefines; i++) {
        q = defines[i];
        for (j = 0; j < len && q[j] && q[j] == p[j]; j++)
            ;
        if (j == len && q[j] == '\0')
            return 1;
    }
    return 0;
}

void
cond_reset()
{
    ncond = 0;
    condactive = 1;
}

static unsigned char
name_char(c)
unsigned char c;
{
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
           (c >= '0' && c <= '9') || c == '_' || c == '@';
}

static unsigned char
wordis(p, len, s)
unsigned char *p;
int len;
char *s;
{
    int i;

    for (i = 0; i < len; i++)
        if (p[i] != s[i])
            return 0;
    return s[len] == '\0';
}

/*
 * Recognize and process a conditional directive line.  Returns 1 if
 * the line was a conditional directive (and may be discarded), 0 for
 * an ordinary source line.
 */
static unsigned char
conditional(line)
unsigned char *line;
{
    unsigned char *p, *word, *name;
    int wlen, nlen;
    unsigned char parent, neg, yes;
    struct condstate *st;

    p = line;
    while (*p == ' ' || *p == '\t')
        p++;
    if (*p != '#')
        return 0;
    p++;
    word = p;
    while ((*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z'))
        p++;
    wlen = p - word;

    if (wordis(word, wlen, "ifdef") || wordis(word, wlen, "ifndef")) {
        neg = wordis(word, wlen, "ifndef");
        while (*p == ' ' || *p == '\t')
            p++;
        name = p;
        while (name_char(*p))
            p++;
        nlen = p - name;
        if (nlen == 0)
            gripe("expected name after #ifdef/#ifndef");
        while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')
            p++;
        if (*p != '\0' && *p != T_EOF)
            gripe("extra text after #ifdef/#ifndef");
        parent = condactive;
        if (ncond >= MAXCOND)
            gripe("too many nested #ifdef/#ifndef");
        st = &condstack[ncond++];
        st->parent = parent;
        st->else_seen = 0;
        yes = is_defined((char *) name, nlen);
        if (neg)
            yes = !yes;
        st->active = (parent && yes) ? 1 : 0;
        condactive = st->active;
        return 1;
    }
    if (wordis(word, wlen, "else")) {
        while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')
            p++;
        if (*p != '\0' && *p != T_EOF)
            gripe("extra text after #else");
        if (ncond == 0)
            gripe("#else without #ifdef/#ifndef");
        st = &condstack[ncond - 1];
        if (st->else_seen)
            gripe("duplicate #else");
        st->else_seen = 1;
        st->active = (st->parent && !st->active) ? 1 : 0;
        condactive = st->active;
        return 1;
    }
    if (wordis(word, wlen, "endif")) {
        while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')
            p++;
        if (*p != '\0' && *p != T_EOF)
            gripe("extra text after #endif");
        if (ncond == 0)
            gripe("#endif without #ifdef/#ifndef");
        st = &condstack[--ncond];
        condactive = st->parent;
        return 1;
    }
    return 0;
}

int
fillbuf()
{
    int i;

    if (saw_eof)
        return 0;

#ifdef CPM
    if (std_in && pass == 0) {
        int c;

        i = 0;
        while (i < FILEBUFSIZE) {
            c = bdos(1, 0) & 0xff;
            if (c == 0x1a)
                break;
            if (c == '\r')
                continue;
            filebuf[i++] = c;
        }
    } else
#endif
    i = read(infd, (char *)filebuf, FILEBUFSIZE);
    if (i < 0) {
        gripe("io error on read");
    } else if (i == 0) {
        return 0;
    } else {
        inptr = filebuf;
        limit = &filebuf[i];
    }
    if (pass == 0 && std_in) {
        wrall(inbuffd, (char *)filebuf, i);
    }
    return i;
}

/*
 * read a line into a null-terminated C string, ending with a newline.
 * comments and trailing whitespace are stripped.
 *
 * A COMMENT IS CONSUMED, NOT STORED.  It used to be copied into the
 * buffer and then cut out again afterwards, which meant the buffer
 * had to be big enough for the longest COMMENT rather than the
 * longest line of code - and c1 writes the whole AST of an expression
 * into one, so the longest the compiler emits is 2,226 characters
 * against a longest code line of 270.
 *
 * That cost a kilobyte of bss to hold text that was thrown away two
 * loops later, and it needed a special case for the line that did not
 * fit: cut it if it began with a semicolon, gripe otherwise.  Neither
 * is needed now.  The delimiter ends the line, the rest of the input
 * is read and dropped, and what "line too long" means is what it says
 * - a line of code too long to assemble.
 */
static void
skip_comment()
{
    unsigned char c;

    while (1) {
        if (inptr >= limit && fillbuf() == 0)
            return;
        c = *inptr++;
        if (c == 0x1A) {
            saw_eof = 1;
            return;
        }
        if (c == '\n')
            return;
    }
}

void
get_line()
{
    int i;
    unsigned char c;
    unsigned char prev;
    int in_string;

    for (;;) {
        list_line();		/* the line now ending gets its listing record */

        lineptr = linebuf;
        prev = 0;
        in_string = 0;

        for (i = 0; i < sizeof(linebuf) - 2; i++) {
            if (inptr >= limit) {
                if (fillbuf() == 0) {
                    *lineptr++ = T_EOF;
                    break;
                }
            }
            c = *inptr++;
            /* CP/M EOF marker - treat rest of file as empty */
            if (c == 0x1A) {
                saw_eof = 1;
                *lineptr++ = T_EOF;
                break;
            }

            /*
             * A quote toggles; a semicolon outside quotes ends the line.
             * The escape test looks at the character before, which is
             * what the second pass over the buffer used to do.
             */
            if (c == '"' && prev != '\\') {
                in_string = !in_string;
            } else if (c == ';' && !in_string) {
                skip_comment();
                *lineptr++ = '\n';
                break;
            }

            *lineptr++ = c;
            prev = c;
            if (c == '\n')
                break;
        }
        if (i == sizeof(linebuf) - 2)
            gripe("line too long");

        *lineptr = '\0';
        lineNum++;

        /* strip trailing whitespace before newline */
        i = strlen((char *)linebuf);
        while (i >= 2 && (linebuf[i - 2] == ' ' || linebuf[i - 2] == '\t' ||
                          linebuf[i - 2] == '\r')) {
            linebuf[i - 2] = '\n';
            linebuf[i - 1] = '\0';
            i--;
        }

        lineptr = linebuf;
        list_take();		/* hand the stripped line to the listing */

        if (linebuf[0] == T_EOF) {
            if (ncond)
                gripe("unterminated #ifdef/#ifndef");
            lineptr = linebuf;
            return;
        }

        if (conditional(linebuf))
            continue;           /* compiler/preprocessor directive */
        if (!condactive)
            continue;           /* inactive #ifdef/#ifndef branch */
        lineptr = linebuf;
        return;
    }
}

/*
 * returns the next character in the source, or T_EOF if complete
 */
unsigned char
nextchar()
{
    unsigned char c;

    if (!*lineptr)
        get_line();

    c = *lineptr;
    if (c != T_EOF) {
        lineptr++;
    }

    return c;
}

/*
 * consumes to end of line
 */
void
consume()
{
    *lineptr = '\0';
}

/*
 * if looking at whitespace, skip it
 */
unsigned char
skipwhite()
{
    unsigned char c;

    while(1) {
        c = peekchar();
        if ((c == '\t') || (c == ' ')) {
            c = nextchar();
        } else {
            break;
        }
    }
    return c;
}

/*
 * is this an alphabetic, underscore or '@'
 *
 * '@' is here for the compiler, which puts it in front of every label
 * the programmer wrote.  C keeps labels in a namespace of their own,
 * so "out:" is a good label and says nothing about any "out"
 * elsewhere; this assembler has no such namespace, and a line
 * beginning "out" is the instruction with a stray colon after it.
 * Every mnemonic was exposed that way - "out", "end", "in", "set" and
 * "cp" are all names a person reaches for at the bottom of a loop.
 *
 * A character C cannot spell is the whole point, so the prefix cannot
 * be '_': the compiler already puts one in front of every global, and
 * a label "out" and a function "out" would both arrive as "_out".  '@'
 * meant nothing here before this line, so no source that assembled
 * yesterday reads differently today - it only makes something that
 * was an error into a name.
 */

/*
 * converts an escaped char into its value
 *
 * \[bernetv] = c escape for control chars
 * \000 (octal) =
 * \<anything else> = same
 */
char
escape()
{
    char c;
    int i = 0;

    c = nextchar();
    switch (c) {
    case 'b':
        return '\b';
    case 'e':
        return 0x1B;
    case 'r':
        return '\r';
    case 'n':
        return '\n';
    case 't':
        return '\t';
    case 'v':
        return 0x0B;
    case '0': case '1': case '2': case '3':
    case '4': case '5': case '6': case '7':
        i = c - '0';
        while (1) {
            c = peekchar();
            if (c > '7' || c < '0') break;
            c = nextchar();
            i = (i << 3) + c - '0';
        }
        return i;
    default:
        return c;
    }
}

/*
 * checks if a string is equal
 *
 * It used to fold a to lower case first - the comment said "string a
 * is read as lower case" - except that it compared *a and not the
 * folded character, so the fold was computed for every character of
 * every comparison and then thrown away.  Two tests and an add per
 * character, and no case-insensitivity to show for them; this is the
 * same function with the dead half removed.  If a case-blind compare
 * is ever wanted it has to be written deliberately, because nothing
 * here has been getting one.
 */
char
match(a, b)
char *a;
char *b;
{
    while (*b) {
        if (*a != *b)
            return 0;
        a++;
        b++;
    }

    return *a == *b;
}

/*
 * parse number - handles quite a few formats:
 * decimal: 20, 78
 * hex:  0x0, 0X00, 000H, 00h
 * octal: 06, 003, 05o, 06O
 * binary: 0b0001010 0B0001010 01010B (lowercase 'b' suffix reserved for local labels)
 */
unsigned long
parsenum(s)
char *s;
{
    int i = strlen(s);
    unsigned long val = 0;
    int base = 10;
    char c;

    /* Check 0x/0b/0B prefix FIRST (before trailing radix check) */
    if (*s == '0' && s[1]) {
        c = s[1] | 0x20;
        if (c == 'x') {
            base = 16;
            s += 2;
            goto digits;
        }
        if (c == 'b') {
            base = 2;
            s += 2;
            goto digits;
        }
    }
    c = s[i-1];
    if (c == 'h' || c == 'H') {
        base = 16;
        s[i-1] = '\0';
    } else if (c == 'o' || c == 'O') {
        base = 8;
        s[i-1] = '\0';
    } else if (c == 'B') {
        /* uppercase B only - lowercase b reserved for local labels */
        base = 2;
        s[i-1] = '\0';
    } else if (*s == '0') {
        base = 8;
        s++;
    }
digits:

    while (*s) {
        int d;
        val *= base;
        c = *s | 0x20;
        d = c - '0';
        if (d > 9)
            d -= ('a' - '0') - 10;
        if ((d >= base) || (d < 0)) {
            gripe("numeric digit out of range");
        }
        val += d;
        s++;
    }
    return val;
}


/*
 * prints out an error message and exits
 */
void gripe2(char *, char *);

void
gripe(msg)
char *msg;
{
	gripe2(msg, "");
}

void
gripe2(msg, arg)
char *msg;
char *arg;
{
	saywhere();
	say(msg);
	say(arg);
	say("\n");
	say((char *)linebuf);
	exit(1);
}

static int
mktmp(name)
char *name;
{
    int fd;

    fd = creat(name, 0666);
    if (fd < 0)
        return -1;
    close(fd);
    return open(name, O_RDWR);
}

static char *
repl_ext(name, ext)
char *name;
char *ext;
{
    char *d = malloc(strlen(name) + 5);
    char *s;

    strcpy(d, name);
    s = strrchr(d, '.');
    if (!s)
        s = &d[strlen(d)];
    strcpy(s, ext);
    return d;
}

#ifdef CPM
#define TMPI "ASZ$$$I.TMP"
#define TMPM "ASZ$$$M.TMP"
#define TMPR "ASZ$$$R.TMP"
#else
#define TMPI "/tmp/atmi"
#define TMPM "/tmp/atm"
#define TMPR "/tmp/arl"
#endif

static int
opentmp(name, msg)
char *name;
char *msg;
{
    int fd;

#ifdef CPM
    strcpy(tmpbuf, name);
#else
    {
        char *p = tmpbuf;

        while (*name)
            *p++ = *name++;
        putdec(p, getpid());
    }
#endif
    if ((fd = mktmp(tmpbuf)) < 0)
        fail(msg, tmpbuf);
#ifndef CPM
    unlink(tmpbuf);
#endif
    return fd;
}

int
main(argc, argv)
int argc;
char **argv;
{
    char *s;
    int i;

    progname = *argv;
    argv++;
    argc--;

	while (argc) {
        s = *argv;

		if (*s++ != '-') {
            /* non-flag argument is input file */
            infile = *argv++;
            argc--;
            continue;
        }
        argv++;
        argc--;

	    while (*s) {
            switch (*s++) {

            case 'n':
            case 'N':
                n_flag++;
                break;

            case '8':
                no_relax++;
                break;

            case '2':
                z280_flag++;
                break;

            case 'D':
                if (*s) {
                    add_define(s);
                    s += strlen(s);
                } else if (argc > 0) {
                    add_define(*argv++);
                    argc--;
                } else {
                    usage();
                }
                break;

			case '9':
			case 'm':
			case 'M':
				m_flag++;
				break;

#ifdef DEBUG
			case 'v':
			case 'V':
				verbose++;
				break;
#endif

            case 'o':
            case 'O':
                outfile = *argv++;
                argc--;
                break;

            case 'l':
            case 'L':
                l_flag++;
                break;

			default:
				usage();
			}
		}
	}

#ifdef DEBUG
    if (verbose) {
        printf("verbose: %d\n", verbose);
    }
#endif

    if (infile) {
        infd = open(infile, O_RDONLY);
		if (infd < 0)
            fail("cannot open source file ", infile);
        if (!outfile)
            outfile = repl_ext(infile, ".o");
        if (l_flag) {
            char *lst = repl_ext(infile, ".lst");
            lstfd = creat(lst, 0666);
            if (lstfd < 0)
                fail("cannot open listing file ", lst);
        }
    } else {
        /* no filename specified - use stdin */
        std_in = 1;
        infd = 0;
        if (!outfile)
            outfile = "a.out";
        inbuffd = opentmp(TMPI, "cannot open tmp input buffer file ");
    }


#ifdef linux
    if (!std_in && !n_flag) {
	    /* Set up timeout handler to catch infinite loops */
	    signal(SIGALRM, timeoutHdlr);
	    alarm(5);  /* 5 second timeout */
	}
#endif

	tmpfd = opentmp(TMPM, "cannot open tmp file ");
    relfd = opentmp(TMPR, "cannot open tmp file ");

    if ((outfd = creat(outfile, 0666)) < 0)
        fail("cannot create output file ", outfile);

    assemble();

    flushout();
    seek0(tmpfd);
    do {
        i = read(tmpfd, tmpbuf, sizeof(tmpbuf));
        if (i < 0) {
            perror("cannot read tmp file");
            exit(1);
        }
        if (i > 0 && write(outfd, tmpbuf, i) != i) {
            perror("cannot write object file");
            exit(1);
        }
    } while (i == sizeof(tmpbuf));
    close(outfd);
    close(infd);
    close(tmpfd);
    close(relfd);
    if (lstfd >= 0)
        close(lstfd);
    return 0;
}

/* vim: set tabstop=4 shiftwidth=4 noexpandtab: */
