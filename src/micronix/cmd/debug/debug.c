/*
 * debug - a small /dev/proc debugger
 *
 * debug -p pid [-s symbolfile]
 * debug [-s symbolfile] program [args...]
 *
 * Commands:
 *	d <addr>[,count]	dump memory, 16 bytes and ascii per line
 *	l <addr>,count		disassemble count instructions
 *	r [reg[=value]] ...	dump or set registers
 *	t [count]		trace count instructions
 *	c			continue to the next halt
 *	q			detach and quit
 *
 * Addresses and register values are hexadecimal.  Counts are decimal
 * unless they begin with 0x or end in h.
 */

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <sys/ptrace.h>
#include <obj.h>
#include "disz80.h"

extern long seekraw(int, unsigned, int);
extern int errno;

static int pid;
static int pfd = -1;

static int
nofacility(e)
int e;
{
    return e == ENOENT || e == ENXIO || e == ENODEV || e == ENOTTY;
}

static void
nodebug()
{
    fprintf(stderr, "debug: kernel built without debug facility\n");
    exit(1);
}

/* ------------------------------------------------------------------ */
/* symbols							      */
/* ------------------------------------------------------------------ */

struct sym {
    char name[16];
    unsigned short value;
    struct sym *next;
};

static struct sym *syms;

static void
add_sym(name, value)
char *name;
unsigned short value;
{
    struct sym *s;

    if ((s = malloc(sizeof(*s))) == 0)
	return;
    strncpy(s->name, name, 15);
    s->name[15] = 0;
    s->value = value;
    s->next = syms;
    syms = s;
}

char *
get_symname(value)
unsigned short value;
{
    struct sym *s;

    for (s = syms; s; s = s->next)
	if (s->value == value)
	    return s->name;
    return 0;
}

unsigned int
get_reloc(addr)
unsigned short addr;
{
    return 0;
}

int fmt_indir_sc = 1;

static int
load_symtext(name)
char *name;
{
    FILE *f;
    char line[120];
    char a[24], b[24];
    unsigned v;
    int n = 0;

    if ((f = fopen(name, "r")) == 0)
	return -1;
    while (fgets(line, sizeof line, f)) {
	if (line[0] == '#')
	    continue;
	if (sscanf(line, "%s %s 0x%x", a, b, &v) == 3) {
	    add_sym(b, (unsigned short)v);
	    n++;
	} else if (sscanf(line, "%x %s", &v, a) == 2) {
	    add_sym(a, (unsigned short)v);
	    n++;
	}
    }
    fclose(f);
    return n;
}

static int
load_syms(name)
char *name;
{
    FILE *f;
    struct obj h;
    unsigned char flag;
    unsigned short value;
    char nm[16];
    int symlen, n, i;

    if ((f = fopen(name, "rb")) == 0)
	return -1;
    if (fread(&h, 1, sizeof h, f) != sizeof h || h.ident != OBJECT) {
	fclose(f);
	return load_symtext(name);
    }
    if (h.table == 0) {
	fclose(f);
	return 0;
    }
    symlen = (h.conf & CONF_SYMASK) * 2 + 1;
    if (fseek(f, 16L + h.text + h.data, 0) < 0) {
	fclose(f);
	return -1;
    }
    n = 0;
    for (i = 0; i < h.table / (symlen + 3); i++) {
	if (fread(&value, 1, 2, f) != 2 ||
	    fread(&flag, 1, 1, f) != 1 ||
	    fread(nm, 1, symlen, f) != symlen)
	    break;
	nm[symlen] = 0;
	if (flag & SF_DEF) {
	    add_sym(nm, value);
	    n++;
	}
    }
    fclose(f);
    return n;
}

/* ------------------------------------------------------------------ */
/* numbers and names						      */
/* ------------------------------------------------------------------ */

static int
hex(c)
int c;
{
    if (c >= '0' && c <= '9')
	return c - '0';
    if (c >= 'a' && c <= 'f')
	return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
	return c - 'A' + 10;
    return -1;
}

static void
skipwhite(s)
char **s;
{
    while (**s == ' ' || **s == '\t' || **s == '\r' || **s == '\n')
	(*s)++;
}

/* hexadecimal, with an optional 0x and an optional trailing h */
static unsigned
gethex(s)
char **s;
{
    unsigned v = 0;
    int c;

    skipwhite(s);
    if ((*s)[0] == '0' && ((*s)[1] == 'x' || (*s)[1] == 'X'))
	*s += 2;
    while ((c = hex(**s)) >= 0) {
	v = (v << 4) | c;
	(*s)++;
    }
    if (**s == 'h' || **s == 'H')
	(*s)++;
    return v;
}

/* decimal, unless it is written as hex */
static unsigned
getcount(s)
char **s;
{
    unsigned v = 0;
    int c;

    skipwhite(s);
    if ((*s)[0] == '0' && ((*s)[1] == 'x' || (*s)[1] == 'X'))
	return gethex(s);
    while (**s >= '0' && **s <= '9') {
	v = v * 10 + (**s - '0');
	(*s)++;
    }
    return v;
}

static unsigned
getaddr(s)
char **s;
{
    return gethex(s);
}

/* ------------------------------------------------------------------ */
/* memory							      */
/* ------------------------------------------------------------------ */

/*
 * One byte of the traced process.  The handle reads words, and the Z80 is
 * little-endian, so the low byte lives at the even address.
 */
int
db_byte(a)
unsigned short a;
{
    int w;

    if (pfd < 0 || seekraw(pfd, (unsigned)(a & ~1), 0) < 0)
	return -1;
    if (read(pfd, (char *)&w, 2) != 2)
	return -1;
    return (a & 1) ? ((w >> 8) & 0xff) : (w & 0xff);
}

unsigned char
dis_byte(a)
unsigned short a;
{
    int c;

    c = db_byte(a);
    return (c < 0) ? 0xff : (unsigned char)c;
}

static int
printable(c)
int c;
{
    return c >= 0x20 && c < 0x7f;
}

static void
dump(addr, count)
unsigned short addr;
unsigned count;
{
    unsigned i, j;
    int c;

    for (i = 0; i < count; i += 16) {
	printf("%04x: ", (addr + i) & 0xffff);
	for (j = 0; j < 16 && i + j < count; j++) {
	    c = db_byte((addr + i + j) & 0xffff);
	    if (c < 0) {
		printf("-- ");
		continue;
	    }
	    printf("%02x ", c);
	}
	while (j++ < 16)
	    printf("   ");
	printf(" |");
	for (j = 0; j < 16 && i + j < count; j++) {
	    c = db_byte((addr + i + j) & 0xffff);
	    putchar(c >= 0 && printable(c) ? c : '.');
	}
	printf("|\n");
    }
}

static void
list(addr, count)
unsigned short addr;
unsigned count;
{
    char buf[80];
    int len, i, c;

    while (count--) {
	c = db_byte(addr);
	if (c < 0) {
	    printf("debug: cannot read %04x\n", addr);
	    return;
	}
	len = format_instr(addr, buf);
	printf("%04x: ", addr);
	for (i = 0; i < len; i++) {
	    c = db_byte((addr + i) & 0xffff);
	    if (c < 0)
		printf("-- ");
	    else
		printf("%02x ", c);
	}
	while (i++ < 4)
	    printf("   ");
	printf(" %s\n", buf);
	addr = (addr + len) & 0xffff;
    }
}

/* ------------------------------------------------------------------ */
/* registers							      */
/* ------------------------------------------------------------------ */

static int
regslot(name)
char *name;
{
    if (!strcmp(name, "af")) return 1;
    if (!strcmp(name, "bc")) return 2;
    if (!strcmp(name, "de")) return 3;
    if (!strcmp(name, "hl")) return 4;
    if (!strcmp(name, "ix")) return 5;
    if (!strcmp(name, "iy")) return 6;
    if (!strcmp(name, "sp")) return 7;
    if (!strcmp(name, "pc")) return 8;
    if (!strcmp(name, "af'")) return 9;
    if (!strcmp(name, "bc'")) return 10;
    if (!strcmp(name, "de'")) return 11;
    if (!strcmp(name, "hl'")) return 12;
    if (!strcmp(name, "ir")) return 13;
    return 0;
}

static int
getreg(r, slot)
struct regs *r;
int slot;
{
    switch (slot) {
    case 1: return r->af;
    case 2: return r->bc;
    case 3: return r->de;
    case 4: return r->hl;
    case 5: return r->ix;
    case 6: return r->iy;
    case 7: return r->sp;
    case 8: return r->pc;
    case 9: return r->af2;
    case 10: return r->bc2;
    case 11: return r->de2;
    case 12: return r->hl2;
    case 13: return r->ir;
    }
    return 0;
}

static void
putreg(r, slot, v)
struct regs *r;
int slot;
unsigned v;
{
    switch (slot) {
    case 1: r->af = v; break;
    case 2: r->bc = v; break;
    case 3: r->de = v; break;
    case 4: r->hl = v; break;
    case 5: r->ix = v; break;
    case 6: r->iy = v; break;
    case 7: r->sp = v; break;
    case 8: r->pc = v; break;
    case 9: r->af2 = v; break;
    case 10: r->bc2 = v; break;
    case 11: r->de2 = v; break;
    case 12: r->hl2 = v; break;
    case 13: r->ir = v; break;
    }
}

static void
allregs(r)
struct regs *r;
{
    printf("af %04x  bc %04x  de %04x  hl %04x\n", r->af, r->bc, r->de, r->hl);
    printf("ix %04x  iy %04x  sp %04x  pc %04x\n", r->ix, r->iy, r->sp, r->pc);
    printf("af'%04x  bc'%04x  de'%04x  hl'%04x  ir %04x\n",
	r->af2, r->bc2, r->de2, r->hl2, r->ir);
}

static void
regs(s)
char *s;
{
    struct regs r;
    char name[8];
    unsigned v;
    int slot, set = 0, any = 0;

    if (ioctl(pfd, PIOCGETREGS, (char *)&r) < 0) {
	printf("debug: cannot read registers\n");
	return;
    }
    skipwhite(&s);
    if (*s == 0) {
	allregs(&r);
	return;
    }
    while (*s) {
	int i = 0, hasval = 0;

	/* one token: a name, optionally followed by =value */
	while (*s && *s != ' ' && *s != '\t' && *s != '\r' &&
	       *s != '\n' && *s != '=' && i < 7)
	    name[i++] = *s++;
	name[i] = 0;
	if (*s == '=') {
	    hasval = 1;
	    s++;
	    v = gethex(&s);
	}
	slot = regslot(name);
	if (!slot) {
	    if (name[0])
		printf("debug: no register %s\n", name);
	    while (*s && *s != ' ' && *s != '\t' &&
		   *s != '\r' && *s != '\n')
		s++;
	    skipwhite(&s);
	    continue;
	}
	if (hasval) {
	    putreg(&r, slot, v);
	    set = 1;
	    any = 1;
	    printf("%s=%04x\n", name, v);
	} else {
	    printf("%s=%04x\n", name, getreg(&r, slot));
	    any = 1;
	}
	skipwhite(&s);
    }
    if (!any)
	allregs(&r);
    if (set && ioctl(pfd, PIOCSETREGS, (char *)&r) < 0)
	printf("debug: cannot set registers\n");
}

/* ------------------------------------------------------------------ */
/* tracing							      */
/* ------------------------------------------------------------------ */

static void
show(a)
unsigned short a;
{
    char buf[80];
    int len, i, b;

    len = format_instr(a, buf);
    printf("%04x: ", a);
    for (i = 0; i < len; i++) {
	b = db_byte((a + i) & 0xffff);
	if (b < 0)
	    printf("-- ");
	else
	    printf("%02x ", b);
    }
    while (i++ < 4)
	printf("   ");
    printf(" %s\n", buf);
}

static void
trace(count)
unsigned count;
{
    struct regs r;
    unsigned n;
    int c;

    for (n = 0; n < count; n++) {
	if (ioctl(pfd, PIOCGETREGS, (char *)&r) < 0) {
	    printf("debug: process is gone\n");
	    return;
	}
	show(r.pc);
	c = ioctl(pfd, PIOCSTEP, (char *)0);
	if (c < 0) {
	    printf("debug: process is gone\n");
	    return;
	}
    }
    if (ioctl(pfd, PIOCGETREGS, (char *)&r) == 0)
	allregs(&r);
}

static void
cont()
{
    if (ioctl(pfd, PIOCCONT, (char *)0) < 0) {
	printf("debug: process is gone\n");
	return;
    }
    printf("debug: stopped\n");
}

/* ------------------------------------------------------------------ */
/* main								      */
/* ------------------------------------------------------------------ */

static void
usage()
{
    fprintf(stderr, "usage: debug -p pid [-s symbolfile]\n");
    fprintf(stderr, "       debug [-s symbolfile] program [args...]\n");
    exit(1);
}

int
main(argc, argv)
int argc;
char **argv;
{
    char line[128], *p, cmd;
    char *symfile = 0;
    char *prog = 0;
    unsigned addr, count;
    int i, pi = 0, gen = 0;
    int pp[2];
    char c;

    /* exec(2) needs the 0 terminator, not the kernel's -1 */
    argv[argc] = 0;
    pid = 0;
    for (i = 1; i < argc; i++) {
	if (!strcmp(argv[i], "-p") && i + 1 < argc)
	    pid = atoi(argv[++i]);
	else if (!strcmp(argv[i], "-s") && i + 1 < argc)
	    symfile = argv[++i];
	else {
	    prog = argv[i];
	    pi = i;
	    break;
	}
    }
    if ((pid > 0 && prog) || (pid <= 0 && !prog))
	usage();
    if (prog && !symfile)
	symfile = prog;
    if (symfile && load_syms(symfile) < 0) {
	perror("debug: symbols");
	exit(1);
    }

    if (prog) {
	if (pipe(pp) < 0) {
	    perror("debug: pipe");
	    exit(1);
	}
	pid = fork();
	if (pid < 0) {
	    perror("debug: fork");
	    close(pp[0]);
	    close(pp[1]);
	    exit(1);
	}
	if (pid == 0) {
	    close(pp[1]);
	    if (read(pp[0], &c, 1) != 1)
		exit(1);
	    close(pp[0]);
	    exec(prog, &argv[pi]);
	    perror("debug: exec");
	    exit(1);
	}
	close(pp[0]);
	gen = 1;
    }

    pfd = open("/dev/proc", O_RDWR);
    if (pfd < 0) {
	int e = errno;

	if (gen) {
	    close(pp[1]);
	    kill(pid, 9);
	}
	if (nofacility(e))
	    nodebug();
	errno = e;
	perror("debug: open /dev/proc");
	exit(1);
    }
    if (ioctl(pfd, PIOCATTACH, (char *)&pid) < 0) {
	int e = errno;

	close(pfd);
	if (gen) {
	    close(pp[1]);
	    kill(pid, 9);
	}
	if (nofacility(e))
	    nodebug();
	errno = e;
	perror("debug: attach");
	exit(1);
    }
    if (gen) {
	if (ioctl(pfd, PIOCEXEC, (char *)0) < 0) {
	    int e = errno;

	    close(pfd);
	    close(pp[1]);
	    kill(pid, 9);
	    if (nofacility(e))
		nodebug();
	    errno = e;
	    perror("debug: exec trace");
	    exit(1);
	}
	if (write(pp[1], "x", 1) != 1) {
	    perror("debug: start");
	    close(pfd);
	    close(pp[1]);
	    kill(pid, 9);
	    exit(1);
	}
	close(pp[1]);
	if (ioctl(pfd, PIOCCONT, (char *)0) < 0) {
	    perror("debug: exec");
	    close(pfd);
	    kill(pid, 9);
	    exit(1);
	}
    }

    for (;;) {
	printf("debug> ");
	fflush(stdout);
	if (fgets(line, sizeof line, stdin) == 0)
	    break;
	p = line;
	skipwhite(&p);
	cmd = *p;
	if (cmd == 0)
	    continue;
	p++;
	switch (cmd) {
	case 'd':
	    addr = getaddr(&p);
	    count = 16;
	    if (*p == ',') {
		p++;
		count = getcount(&p);
	    }
	    dump(addr, count);
	    break;
	case 'l':
	    addr = getaddr(&p);
	    if (*p == ',')
		p++;
	    count = getcount(&p);
	    if (count == 0)
		count = 1;
	    list(addr, count);
	    break;
	case 'r':
	    regs(p);
	    break;
	case 't':
	    count = 1;
	    skipwhite(&p);
	    if (*p)
		count = getcount(&p);
	    if (count == 0)
		count = 1;
	    trace(count);
	    break;
	case 'c':
	    cont();
	    break;
	case 'q':
	    goto done;
	case '?':
	case 'h':
	    printf("d addr[,count]   dump memory\n");
	    printf("l addr,count     disassemble\n");
	    printf("r [reg[=val]...] registers\n");
	    printf("t [count]        trace\n");
	    printf("c                continue\n");
	    printf("q                quit\n");
	    break;
	default:
	    printf("debug: unknown command %c\n", cmd);
	    break;
	}
    }
done:
    ioctl(pfd, PIOCDETACH, (char *)0);
    close(pfd);
    return 0;
}

/* vim: tabstop=4 shiftwidth=4 expandtab: */
