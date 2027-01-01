/*
 * strace - trace the system calls of a process
 *
 * strace [-E] [-f] [-o file] [-v] [-n number] -p pid
 * strace [-E] [-f] [-o file] [-v] [-n number] program [args...]
 *
 * A lone program argument that does not name a program but reads as a
 * shell command line is run through /bin/sh -c, so a quoted pipeline
 * can be traced as one command.  The name is tried first, so a file
 * whose name really does contain a blank still runs as named.
 *
 * The kernel does the stopping, not the decoding.  A process attached
 * to /dev/proc stops at the entry of every system call when syscall
 * tracing is on; it stops on the far side of a HALT the tracer wrote as
 * a breakpoint.  With -f the kernel holds a fork child at birth, the
 * child is attached and followed, and every report carries its pid.
 * -E stops at entry only and writes no return breakpoint, which keeps
 * the tracee's return path untouched for isolating a tracer fault.
 *
 * Everything the kernel is asked for is a stop and a memory read.  The
 * call number and its arguments are decoded here, because the kernel
 * has no business knowing what a call means.
 *
 * vim: tabstop=4 shiftwidth=4 noexpandtab:
 */

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <sys/ptrace.h>

extern long seekraw(int, unsigned, int);
extern int errno;

/*
 * The system call table: the number of bytes the return address moves
 * past the call - the call byte plus its inline arguments, which is
 * the kernel's nbytes + 1 - the name, and which arguments are present
 * and where.  It is the same table the disassembler and the simulator
 * use, copied rather than shared so the command is a plain program
 * with no host headers.
 */
struct syscall {
    char argbytes;
    char *name;
    int flag;
};

#define SF_NAME		1
#define SF_NAME2	2
#define SF_FD		4
#define SF_ARG1		8
#define SF_ARG2		16
#define SF_ARG3		32
#define SF_ARG4		64
#define SF_BUF		128
#define SF_SMALL	256

static struct syscall syscalls[] = {
    3, "indir", SF_ARG1,		/* 0 */
    1, "exit", SF_FD,			/* 1 */
    1, "fork", 0,			/* 2 */
    5, "read", SF_FD | SF_ARG1 | SF_ARG2 | SF_BUF,	/* 3 */
    5, "write", SF_FD | SF_ARG1 | SF_ARG2 | SF_BUF,	/* 4 */
    5, "open", SF_NAME | SF_ARG2,	/* 5 */
    1, "close", SF_FD,			/* 6 */
    1, "wait", 0,			/* 7 */
    5, "creat", SF_NAME | SF_ARG2,	/* 8 */
    5, "link", SF_NAME | SF_NAME2,	/* 9 */
    3, "unlink", SF_NAME,		/* 10 */
    5, "exec", SF_NAME | SF_ARG2,	/* 11 */
    3, "chdir", SF_NAME,		/* 12 */
    1, "time", 0,			/* 13 */
    7, "mknod", SF_NAME | SF_ARG2 | SF_ARG3,	/* 14 */
    5, "chmod", SF_NAME | SF_ARG2,	/* 15 */
    5, "chown", SF_NAME | SF_ARG2,	/* 16 */
    3, "sbrk", SF_ARG1 | SF_SMALL,	/* 17 */
    5, "stat", SF_NAME | SF_ARG2,	/* 18 */
    5, "seek", SF_FD | SF_ARG1 | SF_ARG2,	/* 19 */
    1, "getpid", 0,			/* 20 */
    7, "mount", SF_NAME | SF_NAME2 | SF_ARG3,	/* 21 */
    3, "umount", SF_NAME,		/* 22 */
    1, "setuid", 0,			/* 23 */
    1, "getuid", 0,			/* 24 */
    1, "stime", 0,			/* 25 */
    0, "unimp", 0,			/* 26 */
    1, "alarm", SF_FD,			/* 27 */
    3, "fstat", SF_FD | SF_ARG1,	/* 28 */
    1, "pause", 0,			/* 29 */
    1, "bad", 0,			/* 30 */
    3, "stty", SF_FD | SF_ARG1,		/* 31 */
    3, "gtty", SF_FD | SF_ARG1,		/* 32 */
    5, "access", SF_NAME | SF_ARG2,	/* 33 */
    1, "nice", 0,			/* 34 */
    1, "sleep", SF_FD,			/* 35 */
    1, "sync", 0,			/* 36 */
    3, "kill", SF_FD | SF_ARG1,		/* 37 */
    1, "bad", 0,			/* 38 */
    1, "bad", 0,			/* 39 */
    1, "bad", 0,			/* 40 */
    1, "dup", SF_FD,			/* 41 */
    1, "pipe", 0,			/* 42 */
    3, "times", SF_ARG1,		/* 43 */
    9, "profil", SF_ARG1 | SF_ARG2 | SF_ARG3 | SF_ARG4,	/* 44 */
    3, "dup2", SF_FD | SF_ARG1,		/* 45 */
    5, "ftruncate", SF_FD | SF_ARG1 | SF_ARG2,	/* 46 */
    1, "bad", 0,			/* 47 */
    5, "signal", SF_ARG1 | SF_ARG2,	/* 48 */
    5, "mkdir", SF_NAME | SF_ARG2,		/* 49 */
    3, "rmdir", SF_NAME,			/* 50 */
    1, "bad", 0,			/* 51 */
    1, "bad", 0,			/* 52 */
    1, "bad", 0,			/* 53 */
    5, "ioctl", SF_FD | SF_ARG1 | SF_ARG2,	/* 54 */
    3, "reboot", SF_ARG1,		/* 55 */
    7, "execve", SF_NAME | SF_ARG2 | SF_ARG3,	/* 56 */
    3, "jobctl", SF_FD | SF_ARG1,	/* 57 */
    1, "select", 0,			/* 58 */
    0, 0, 0
};

#define NSYS	(sizeof syscalls / sizeof syscalls[0])

#define NTRACE	20		/* NPROC: at most one trace per slot */
#define DUMPMAX	128		/* longest buffer -n can show */

/*
 * One traced process.  Each has its own open /dev/proc handle, its own
 * pending call and its own breakpoint, because -f can have the parent
 * and several children stopped at once.
 */
struct tracee {
    int pid;
    int fd;
    int pending;		/* a call line is open */
    int code;			/* the pending call */
    unsigned short sc;		/* its descriptor address */
    unsigned short bpaddr;
    int bpbyte;			/* -1 when no breakpoint is armed */
    unsigned short buf;		/* read/write buffer for -n */
    unsigned short bufn;
    int buftype;		/* 0 none, 1 read, 2 write */
    unsigned short stp;		/* stat/tms buffer for -v */
    int sttype;			/* 0 none, 1 stat, 2 tms */
    char line[320];		/* the call, held until its result */
};

static struct tracee tr[NTRACE];
static int ntr;

static int db_read(struct tracee *, unsigned short, char *, int);
static int db_write(struct tracee *, unsigned short, char *, int);
static int db_byte(struct tracee *, unsigned short);
static int db_word(struct tracee *, unsigned short);

static int follow;		/* -f: children are traced too */
static int entryonly;		/* -E: stop at entries, no return breakpoint */
static int verbose;		/* -v: decode structs and vectors */
static int dumpn;		/* -n: bytes of a buffer to show */
static FILE *out;		/* -o, or stderr */
static int pid;			/* the process named by -p */
static int pfd = -1;		/* its initial /dev/proc handle */

/* ------------------------------------------------------------------ */
/* output							      */
/* ------------------------------------------------------------------ */

static void
pre(t)
struct tracee *t;
{
    if (follow)
	fprintf(out, "%d ", t->pid);
}

/*
 * A number in a call line: small values read better as decimal, and
 * everything else - addresses, flags, pointers - as hex.
 */
static int
aprint(p, v)
char *p;
int v;
{
    unsigned short u;

    u = (unsigned short) v;
    if (u <= 255)
	return sprintf(p, "%d", u);
    return sprintf(p, "0x%04x", u);
}

/*
 * A null-terminated string out of the target, bounded and with the
 * quotes left to the caller.
 */
static void
readname(t, addr, buf, n)
struct tracee *t;
unsigned short addr;
char *buf;
int n;
{
    int i, c;

    for (i = 0; i < n - 1; i++) {
	c = db_byte(t, (unsigned short) (addr + i));
	if (c < 0)
	    break;
	buf[i] = c;
	if (c == 0)
	    break;
    }
    buf[i] = 0;
}

/* ------------------------------------------------------------------ */
/* target memory						      */
/* ------------------------------------------------------------------ */

/*
 * /dev/proc's read and write move the target's 64K at the file offset,
 * so one seek per access is all a byte needs.  The address wraps in
 * the target's own 16 bits.
 */
static int
db_read(t, addr, buf, n)
struct tracee *t;
unsigned short addr;
char *buf;
int n;
{
    if (t->fd < 0 || seekraw(t->fd, addr, 0) < 0)
	return -1;
    if (read(t->fd, buf, n) != n)
	return -1;
    return 0;
}

static int
db_write(t, addr, buf, n)
struct tracee *t;
unsigned short addr;
char *buf;
int n;
{
    if (t->fd < 0 || seekraw(t->fd, addr, 0) < 0)
	return -1;
    if (write(t->fd, buf, n) != n)
	return -1;
    return 0;
}

static int
db_byte(t, addr)
struct tracee *t;
unsigned short addr;
{
    char c;

    if (db_read(t, addr, &c, 1) < 0)
	return -1;
    return (unsigned char) c;
}

static int
db_word(t, addr)
struct tracee *t;
unsigned short addr;
{
    unsigned char b[2];

    if (db_read(t, addr, (char *) b, 2) < 0)
	return -1;
    return b[0] | (b[1] << 8);
}

/* ------------------------------------------------------------------ */
/* decoding							      */
/* ------------------------------------------------------------------ */

/*
 * A pointer to a vector of strings, as exec and execve take: read the
 * pointers until the terminator or the cap, and show each string.
 */
/*
 * A pointer to a vector of strings, as exec and execve take: read the
 * pointers until the terminator or the cap, and append each string to
 * the call line.  Returns the new end of the line.
 */
static char *
appendargv(t, p, addr, max)
struct tracee *t;
char *p;
unsigned short addr;
int max;
{
    char buf[48];
    int i, w;

    p += sprintf(p, "[");
    for (i = 0; i < max; i++) {
	w = db_word(t, (unsigned short) (addr + i * 2));
	if (w <= 0)
	    break;
	if (i)
	    p += sprintf(p, ", ");
	readname(t, (unsigned short) w, buf, sizeof buf);
	p += sprintf(p, "\"%s\"", buf);
    }
    p += sprintf(p, "]");
    return p;
}

/*
 * The in-core stat block, as stat and fstat copy it out: dev, ino,
 * then struct dsknod (mode, nlink, uid, gid, size0, size1, addr[8],
 * atime, mtime).  The fields are read from their offsets rather than
 * from a header, so the command stays a plain program.
 */
static void
showstat(t, addr)
struct tracee *t;
unsigned short addr;
{
    unsigned char b[36];
    unsigned long size, atime, mtime;
    unsigned short mode;
    int type;

    if (db_read(t, addr, (char *) b, 36) < 0)
	return;
    mode = b[4] | (b[5] << 8);
    size = ((unsigned long) b[9] << 16) | b[10] | (b[11] << 8);
    atime = (unsigned long) b[28] | ((unsigned long) b[29] << 8) |
	((unsigned long) b[30] << 16) | ((unsigned long) b[31] << 24);
    mtime = (unsigned long) b[32] | ((unsigned long) b[33] << 8) |
	((unsigned long) b[34] << 16) | ((unsigned long) b[35] << 24);
    switch (mode & 060000) {
    case 040000: type = 'd'; break;
    case 020000: type = 'c'; break;
    case 060000: type = 'b'; break;
    default:	type = '-'; break;
    }
    pre(t);
    fprintf(out, "    %c%03o dev %u ino %u nlink %u uid %u gid %u size %lu",
	type, mode & 0777, b[0] | (b[1] << 8), b[2] | (b[3] << 8),
	b[6], b[7], b[8], size);
    fprintf(out, " atime %lu mtime %lu\n", atime, mtime);
}

/*
 * struct tms: four 32-bit counters.
 */
static void
showtms(t, addr)
struct tracee *t;
unsigned short addr;
{
    unsigned char b[16];
    unsigned long v[4];
    int i;

    if (db_read(t, addr, (char *) b, 16) < 0)
	return;
    for (i = 0; i < 4; i++)
	v[i] = (unsigned long) b[i * 4] | ((unsigned long) b[i * 4 + 1] << 8) |
	    ((unsigned long) b[i * 4 + 2] << 16) |
	    ((unsigned long) b[i * 4 + 3] << 24);
    pre(t);
    fprintf(out, "    utime %lu stime %lu cutime %lu cstime %lu\n",
	v[0], v[1], v[2], v[3]);
}

/*
 * The bytes a read or write moved.  The buffer is still the caller's
 * at the breakpoint, so it is read then; a write's data is unchanged
 * by the kernel.
 */
static void
dumpbuf(t, addr, n)
struct tracee *t;
unsigned short addr;
int n;
{
    int i, j, c;

    for (i = 0; i < n; i += 16) {
	pre(t);
	fprintf(out, "    ");
	for (j = 0; j < 16 && i + j < n; j++) {
	    c = db_byte(t, (unsigned short) (addr + i + j));
	    if (c < 0)
		fprintf(out, "-- ");
	    else
		fprintf(out, "%02x ", c);
	}
	while (j++ < 16)
	    fprintf(out, "   ");
	fprintf(out, " |");
	for (j = 0; j < 16 && i + j < n; j++) {
	    c = db_byte(t, (unsigned short) (addr + i + j));
	    if (c < 0)
		c = '.';
	    fprintf(out, "%c", (c >= 32 && c < 127) ? c : '.');
	}
	fprintf(out, "|\n");
    }
}

/*
 * Print the call the entry stop is sitting on.  sc is the address the
 * RST 1 pushed: for a direct call it points at the call byte, and for
 * an indirect one at the zero byte followed by the address of the real
 * "rst 1 / number" pair.
 *
 * Return the address of the instruction after the descriptor, which is
 * where the kernel will continue the process and where the return code
 * can be caught.  Set up the pending state -n and -v will use.
 */
static unsigned short
showcall(t, r, sc)
struct tracee *t;
struct regs *r;
unsigned short sc;
{
    struct syscall *sp;
    unsigned short real, argbase, ret;
    unsigned short namep, name2p, a1, a2, a3, a4;
    char nbuf[40];
    char *p;
    int code, direct, off, i;

    direct = db_byte(t, sc) != 0;
    if (direct) {
	code = db_byte(t, sc);
	argbase = (unsigned short) (sc + 1);
    } else {
	real = db_word(t, (unsigned short) (sc + 1));
	if (real < 0 || db_byte(t, real) != 0xcf) {
	    p = t->line;
	    if (follow)
		p += sprintf(p, "%d ", t->pid);
	    sprintf(p, "<bad indirect call at %04x>", sc);
	    return 0;
	}
	code = db_byte(t, (unsigned short) (real + 1));
	argbase = (unsigned short) (real + 2);
    }
    if (code < 0 || code >= (int) NSYS || syscalls[code].name == 0) {
	p = t->line;
	if (follow)
	    p += sprintf(p, "%d ", t->pid);
	sprintf(p, "<bad call %d>", code);
	return 0;
    }
    sp = &syscalls[code];
    if (direct)
	ret = (unsigned short) (sc + sp->argbytes);
    else
	ret = (unsigned short) (sc + 3);
    /*
     * fork is the one call whose return address is not the byte after
     * the descriptor.  The stub puts a three-byte jump to the child
     * there; the child resumes on the jump, while the parent skips it,
     * so the parent's next instruction - and the breakpoint that must
     * catch its result - is three bytes further on.
     */
    if (code == 2)
	ret = (unsigned short) (ret + 3);

    /*
     * Find the argument words in their table order before rendering:
     * the flag order is the descriptor order.
     */
    namep = name2p = a1 = a2 = a3 = a4 = 0;
    off = 0;
    if (sp->flag & SF_NAME) {
	namep = db_word(t, (unsigned short) (argbase + off));
	off += 2;
    }
    if (sp->flag & SF_ARG1) {
	a1 = db_word(t, (unsigned short) (argbase + off));
	off += 2;
    }
    if (sp->flag & SF_NAME2) {
	name2p = db_word(t, (unsigned short) (argbase + off));
	off += 2;
    }
    if (sp->flag & SF_ARG2) {
	a2 = db_word(t, (unsigned short) (argbase + off));
	off += 2;
    }
    if (sp->flag & SF_ARG3) {
	a3 = db_word(t, (unsigned short) (argbase + off));
	off += 2;
    }
    if (sp->flag & SF_ARG4) {
	a4 = db_word(t, (unsigned short) (argbase + off));
	off += 2;
    }

    /*
     * Render the whole call now, but hold it until the breakpoint
     * result: with -f another tracee can stop in between, and a line
     * must never be left half printed.
     */
    p = t->line;
    if (follow)
	p += sprintf(p, "%d ", t->pid);
    p += sprintf(p, "%s(", sp->name);
    i = 0;
    if (sp->flag & SF_FD) {
	p += sprintf(p, "%u", (unsigned short) r->hl);
	i++;
    }
    if (sp->flag & SF_NAME) {
	if (i++)
	    p += sprintf(p, ", ");
	readname(t, namep, nbuf, sizeof nbuf);
	p += sprintf(p, "\"%s\"", nbuf);
    }
    if (sp->flag & SF_ARG1) {
	if (i++)
	    p += sprintf(p, ", ");
	p += aprint(p, a1);
    }
    if (sp->flag & SF_NAME2) {
	if (i++)
	    p += sprintf(p, ", ");
	readname(t, name2p, nbuf, sizeof nbuf);
	p += sprintf(p, "\"%s\"", nbuf);
    }
    if (sp->flag & SF_ARG2) {
	if (i++)
	    p += sprintf(p, ", ");
	if (verbose && (code == 11 || code == 56))
	    p = appendargv(t, p, a2, 3);
	else
	    p += aprint(p, a2);
    }
    if (sp->flag & SF_ARG3) {
	if (i++)
	    p += sprintf(p, ", ");
	if (verbose && code == 56)
	    p = appendargv(t, p, a3, 3);
	else
	    p += aprint(p, a3);
    }
    if (sp->flag & SF_ARG4) {
	if (i++)
	    p += sprintf(p, ", ");
	p += aprint(p, a4);
    }
    p += sprintf(p, ")");

    t->code = code;
    t->sc = sc;
    t->buf = 0;
    t->bufn = 0;
    t->buftype = 0;
    t->stp = 0;
    t->sttype = 0;
    if (dumpn && (code == 3 || code == 4)) {
	t->buf = a1;
	t->bufn = a2;
	t->buftype = (code == 3) ? 1 : 2;
    }
    if (verbose) {
	if (code == 18) {		/* stat */
	    t->stp = a2;
	    t->sttype = 1;
	} else if (code == 28) {	/* fstat */
	    t->stp = a1;
	    t->sttype = 1;
	} else if (code == 43) {	/* times */
	    t->stp = a1;
	    t->sttype = 2;
	}
    }
    return ret;
}

/* ------------------------------------------------------------------ */
/* tracing							      */
/* ------------------------------------------------------------------ */

static int
nofacility(e)
int e;
{
    return e == ENOENT || e == ENXIO || e == ENODEV || e == ENOTTY;
}

static void
nodebug()
{
    fprintf(stderr, "strace: kernel built without debug facility\n");
    exit(1);
}

static struct tracee *
find(pid)
int pid;
{
    int i;

    for (i = 0; i < ntr; i++)
	if (tr[i].pid == pid)
	    return &tr[i];
    return 0;
}

/*
 * Arm a breakpoint at the instruction after a call.  If the address is
 * not in the target's image the read fails and the call simply has no
 * result line: a trace that keeps going is better than one that stops.
 */
static void
arm(t, ret)
struct tracee *t;
unsigned short ret;
{
    char halt = (char) 0x76;	/* HALT */
    int save;

    if (ret == 0 || entryonly) {
	fprintf(out, "%s\n", t->line);
	return;
    }
    save = db_byte(t, ret);
    if (save >= 0 && db_write(t, ret, &halt, 1) == 0) {
	t->bpaddr = ret;
	t->bpbyte = save;
	t->pending = 1;
    } else
	fprintf(out, "%s\n", t->line);
}

/*
 * The breakpoint was reached: put the byte back, point pc at it, and
 * finish the call line.  Then show whatever -n or -v asked for.
 */
static void
result(t, r)
struct tracee *t;
struct regs *r;
{
    char c;
    int n, sig, st;

    if (t->bpbyte >= 0) {
	c = (char) t->bpbyte;
	db_write(t, t->bpaddr, &c, 1);
	r->pc = t->bpaddr;
	ioctl(t->fd, PIOCSETREGS, (char *) r);
    }
    fprintf(out, "%s", t->line);
    if (r->af & 1)
	fprintf(out, " = -1 (errno %u)", (unsigned short) r->hl);
    else
	fprintf(out, " = %u", (unsigned short) r->hl);
    if (verbose && t->code == 7) {
	sig = r->de & 0xff;
	st = (r->de >> 8) & 0xff;
	if (sig == 0)
	    fprintf(out, " (exited %d)", st);
	else
	    fprintf(out, " (signal %d)", sig);
    }
    fprintf(out, "\n");

    if (dumpn && t->buftype) {
	if (t->buftype == 1) {
	    if (!(r->af & 1)) {
		n = (unsigned short) r->hl;
		if (n > t->bufn)
		    n = t->bufn;
		if (n > dumpn)
		    n = dumpn;
		dumpbuf(t, t->buf, n);
	    }
	} else {
	    n = t->bufn;
	    if (n > dumpn)
		n = dumpn;
	    dumpbuf(t, t->buf, n);
	}
    }
    if (verbose && t->sttype && !(r->af & 1)) {
	if (t->sttype == 1)
	    showstat(t, t->stp);
	else
	    showtms(t, t->stp);
    }

    t->pending = 0;
    t->bpbyte = -1;
    t->buftype = 0;
    t->sttype = 0;
}

/*
 * Bind a handle to a process and turn on the stops we want.  The first
 * tracee, already attached by main, is set up directly; a fork child
 * comes here.
 */
static struct tracee *
attachone(pid)
int pid;
{
    struct tracee *t;
    int on = 1;

    if (ntr >= NTRACE)
	return 0;
    t = &tr[ntr];
    t->fd = open("/dev/proc", O_RDWR);
    if (t->fd < 0)
	return 0;
    if (ioctl(t->fd, PIOCATTACH, (char *) &pid) < 0) {
	close(t->fd);
	t->fd = -1;
	return 0;
    }
    t->pid = pid;
    t->pending = 0;
    t->bpbyte = -1;
    t->buftype = 0;
    t->sttype = 0;
    ioctl(t->fd, PIOCSYSCALL, (char *) &on);
    if (follow && !entryonly)
	ioctl(t->fd, PIOCFORK, (char *) &on);
    ntr++;
    return t;
}

static void
drop(t)
struct tracee *t;
{
    int last;

    ioctl(t->fd, PIOCDETACH, (char *) 0);
    close(t->fd);
    last = --ntr;
    if (t != &tr[last])
	memcpy(t, &tr[last], sizeof *t);
}

/*
 * A fork returned in the parent: the child is held at birth.  Bind a
 * handle to it, put back the breakpoint byte it inherited from the
 * parent's image, and let it run.  If it cannot be followed, release
 * it rather than leave it stopped.
 */
static void
followchild(pid, bpaddr, bpbyte)
int pid;
unsigned short bpaddr;
int bpbyte;
{
    struct tracee *c;
    char b;

    c = attachone(pid);
    if (c == 0) {
	int fd = open("/dev/proc", O_RDWR);

	if (fd >= 0) {
	    if (ioctl(fd, PIOCATTACH, (char *) &pid) == 0)
		ioctl(fd, PIOCDETACH, (char *) 0);
	    close(fd);
	}
	return;
    }
    if (bpbyte >= 0) {
	b = (char) bpbyte;
	db_write(c, bpaddr, &b, 1);
    }
    ioctl(c->fd, PIOCRUN, (char *) 0);
}

/*
 * Resume one tracee and wait for whichever of them moves.  The kernel
 * answers the pid and the stop reason; a process that exited comes
 * back once and then drops out of the set.
 */
static void
trace()
{
    struct regs r;
    struct tracee *t;
    unsigned short sc;
    int wpid, why, ret, buf[2];
    int i;

    ioctl(tr[0].fd, PIOCRUN, (char *) 0);
    for (;;) {
	if (ioctl(tr[0].fd, PIOCWAIT, (char *) buf) < 0)
	    break;
	wpid = buf[0];
	why = buf[1];
	t = find(wpid);
	if (t == 0) {
	    t = attachone(wpid);
	    if (t == 0)
		continue;
	}
	if (why == PSYS_EXIT) {
	    if (t->pending)
		fprintf(out, "%s = ?\n", t->line);
	    drop(t);
	    if (ntr == 0)
		break;
	    continue;
	}
	if (ioctl(t->fd, PIOCGETREGS, (char *) &r) < 0) {
	    if (t->pending)
		fprintf(out, "%s = ?\n", t->line);
	    drop(t);
	    if (ntr == 0)
		break;
	    continue;
	}
	if (why == PSYS_ENTRY) {
	    if (t->pending) {
		fprintf(out, "%s = ?\n", t->line);
		t->pending = 0;
		t->bpbyte = -1;
	    }
	    sc = db_word(t, r.sp);
	    if (sc < 0) {
		fprintf(out, "<unreadable stack at %04x>\n", r.sp);
		ioctl(t->fd, PIOCRUN, (char *) 0);
		continue;
	    }
	    ret = showcall(t, &r, sc);
	    arm(t, ret);
	    ioctl(t->fd, PIOCRUN, (char *) 0);
	    continue;
	}
	if (t->bpbyte >= 0) {
	    if (t->pending && t->code == 2 && follow && !(r.af & 1))
		followchild((unsigned short) r.hl, t->bpaddr, t->bpbyte);
	    result(t, &r);
	    ioctl(t->fd, PIOCRUN, (char *) 0);
	    continue;
	}
	if (t->pending) {
	    fprintf(out, "%s = ?\n", t->line);
	    t->pending = 0;
	}
	ioctl(t->fd, PIOCRUN, (char *) 0);
    }
    /*
     * Any line still open belongs to a process that left without a
     * result - exec replaced its image, or it exited.  Close them.
     */
    for (i = 0; i < ntr; i++)
	if (tr[i].pending)
	    fprintf(out, "%s = ?\n", tr[i].line);
}

/* ------------------------------------------------------------------ */
/* main								      */
/* ------------------------------------------------------------------ */

static void
usage()
{
    fprintf(stderr, "usage: strace [-E] [-f] [-o file] [-v] [-n number] -p pid\n");
    fprintf(stderr, "       strace [-E] [-f] [-o file] [-v] [-n number] program [args...]\n");
    exit(1);
}

/*
 * Does this read as a shell command line?  A blank or a shell
 * metacharacter says yes.  The caller asks only after the name itself
 * failed to exec, so a file whose name contains a blank still wins.
 */
static int
shellcommand(line)
char *line;
{
    char *p;

    for (p = line; *p; p++)
	if (strchr(" \t\n|&;<>()$`\\\"'*?[]{}~#!", *p))
	    return 1;
    return 0;
}

main(argc, argv)
int argc;
char **argv;
{
    char *prog = 0;
    char *outname = 0;
    int i, pi = 0, gen = 0;
    int pp[2];
    int on = 1;
    char c;

    /* execvpe needs the 0 terminator, not the kernel's -1 */
    argv[argc] = 0;
    pid = 0;
    out = stderr;
    for (i = 1; i < argc; i++) {
	if (!strcmp(argv[i], "-f"))
	    follow = 1;
	else if (!strcmp(argv[i], "-E"))
	    entryonly = 1;
	else if (!strcmp(argv[i], "-v"))
	    verbose = 1;
	else if (!strcmp(argv[i], "-o") && i + 1 < argc)
	    outname = argv[++i];
	else if (!strcmp(argv[i], "-n") && i + 1 < argc) {
	    dumpn = atoi(argv[++i]);
	    if (dumpn > DUMPMAX)
		dumpn = DUMPMAX;
	}
	else if (!strcmp(argv[i], "-p") && i + 1 < argc)
	    pid = atoi(argv[++i]);
	else {
	    prog = argv[i];
	    pi = i;
	    break;
	}
    }
    if ((pid > 0 && prog) || (pid <= 0 && !prog))
	usage();

    if (prog) {
	if (pipe(pp) < 0) {
	    perror("strace: pipe");
	    exit(1);
	}
	pid = fork();
	if (pid < 0) {
	    perror("strace: fork");
	    exit(1);
	}
	if (pid == 0) {
	    close(pp[1]);
	    if (read(pp[0], &c, 1) != 1)
		exit(1);
	    close(pp[0]);
	    /*
	     * The p in execvpe: a bare name is looked up in PATH, as the
	     * shell would have done, and the e passes the environment on
	     * instead of the empty one exec(2) gives.
	     */
	    if (execvpe(prog, &argv[pi], environ) < 0 &&
		errno == ENOENT && pi == argc - 1 && shellcommand(prog)) {
		char *shargv[4];

		shargv[0] = "sh";
		shargv[1] = "-c";
		shargv[2] = prog;
		shargv[3] = 0;
		execvpe("/bin/sh", shargv, environ);
	    }
	    perror("strace: exec");
	    exit(1);
	}
	close(pp[0]);
	gen = 1;
    }

    /*
     * The trace file is opened after the fork, so the target does not
     * inherit it.
     */
    if (outname) {
	if ((out = fopen(outname, "w")) == 0) {
	    perror("strace: output");
	    if (gen) {
		close(pp[1]);
		kill(pid, 9);
	    }
	    exit(1);
	}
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
	perror("strace: open /dev/proc");
	exit(1);
    }
    if (ioctl(pfd, PIOCATTACH, (char *) &pid) < 0) {
	int e = errno;

	close(pfd);
	if (gen) {
	    close(pp[1]);
	    kill(pid, 9);
	}
	if (nofacility(e))
	    nodebug();
	errno = e;
	perror("strace: attach");
	exit(1);
    }
    if (ioctl(pfd, PIOCSYSCALL, (char *) &on) < 0) {
	int e = errno;

	close(pfd);
	if (gen) {
	    close(pp[1]);
	    kill(pid, 9);
	}
	if (nofacility(e))
	    nodebug();
	errno = e;
	perror("strace: syscall trace");
	exit(1);
    }
    if (follow && !entryonly && ioctl(pfd, PIOCFORK, (char *) &on) < 0) {
	int e = errno;

	close(pfd);
	if (gen) {
	    close(pp[1]);
	    kill(pid, 9);
	}
	if (nofacility(e))
	    nodebug();
	errno = e;
	perror("strace: follow fork");
	exit(1);
    }
    if (gen) {
	if (write(pp[1], "x", 1) != 1) {
	    perror("strace: start");
	    ioctl(pfd, PIOCDETACH, (char *) 0);
	    close(pfd);
	    exit(1);
	}
	close(pp[1]);
    }

    tr[0].pid = pid;
    tr[0].fd = pfd;
    tr[0].pending = 0;
    tr[0].bpbyte = -1;
    tr[0].buftype = 0;
    tr[0].sttype = 0;
    ntr = 1;

    trace();

    /*
     * trace() drops handles as their processes leave.  Close whatever
     * is still in the table, including the initial one if it survived.
     */
    for (i = 0; i < ntr; i++) {
	ioctl(tr[i].fd, PIOCDETACH, (char *) 0);
	close(tr[i].fd);
    }
    if (out != stderr)
	fclose(out);
    if (gen)
	wait((int *) 0);
    return 0;
}

/* vim: tabstop=4 shiftwidth=4 noexpandtab: */
