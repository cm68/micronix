/*
 * execute a binary
 *
 * sys/exec.c 
 * Changed: <2021-12-24 05:56:43 curt>
 */
#include <types.h>
#include <sys/sys.h>
#include <sys/fs.h>
#include <sys/stat.h>
#include <sys/inode.h>
#include <sys/proc.h>
#include <sys/buf.h>
#include <sys/signal.h>
#include <sys/ovl.h>
#include <obj.h>
#include <errno.h>
#ifdef PTRACE
#include "ptrace_priv.h"
#endif
extern void sleep(INT16, UINT8);
extern void mrelse(void);
extern void readin(void);
extern void send(struct proc *, UINT8);
extern void irelse(struct inode *);
extern void wakeup(INT16);
extern UINT8 valid(UINT16, UINT16);
extern UINT8 rdhdr(void);
extern UINT8 xchk(UINT8 *);
extern UINT8 access(struct inode *, INT16);

#define HALT	0x76            /* system call trap */

/*
 * The argument block is built by the exec service page
 * (sys/execscript.c) directly into the new image's initial stack, in
 * segments of their own, while the old image is still mapped.  Nothing
 * goes through the buffer cache.  The block is placed flush at the top
 * of user memory, so the stack it costs is exactly the block and the
 * image gets everything below it; the strings are measured first so
 * their final addresses are known before the copy.
 */

/*
 * Objext header for cpm-format programs.
 */
struct obj cpmhdr = {
    OBJECT,                     /* standard ident byte */
    /*
     * CONF_NORELO, not NORELOC.  The name written here is not defined
     * in obj.h or anywhere else in the tree - both copies of the
     * header have only CONF_NORELO - so this has never been the
     * constant it reads as.  0x80 in the conf byte is the no
     * relocation flag, which is what the comment says it wants.
     */
    CONF_NORELO,                /* no relocation bits */
    0, 0, 0, 0, 0,              /* table, text, data, bss, heap size */
    0x100,                      /* text offset */
    0,                          /* data offset */
};

struct inode *ip = 0;             /* shared with the execscript page */
struct obj hdr = 0;               /* ditto */
UINT8 *xname;                    /* the call being built */
UINT8 **xargs, **xenv;

UINT8 *xs_name;              /* pathname being exec'd, user */
UINT8 **xs_args;             /* the argv handed to exec */
UINT8 *xs_newname;           /* interpreter path, user copy */
UINT8 **xs_newargs;          /* staged argv, user */
UINT8 xs_error;              /* errno from the module */
UINT8 xs_depth;              /* #! nesting */
UINT16 xs_sp;                /* user-stack scratch cursor */

extern UINT16 exec_seg;
extern INT16 (*exec_fn) ();

UINT8 zpage[512] = 0;   /* zero page for clearing bss */

/*
 * The worker for both entries: execve(name, args, env) and exec(name,
 * args), the old call, with an empty environment.  The stack carries
 *
 *	argc, argv[0..], 0, envp[0..], 0
 *
 * and crt0 points environ at envp.  A program exec'd through call 11
 * therefore starts with no variables; through call 56, with the ones
 * its caller handed over.
 */

/* prototypes for functions defined below */
INT16 getbyte(char *);
INT16 nread(struct inode *, UINT8 *, UINT16);
INT16 putbyte(int, char *);
INT16 zerouser(char *, int);
int out(int, int);
struct inode * iname(UINT8 *);
void copy(char *, char *, int);

/*
 * Run one stage of the exec service page.  Code 0 parses and stages a
 * #! script; 1..4 are argscan, fit, argalloc and argbuild; 5 and 6 are
 * arginstall and setusr after mrelse; 7 is argfree on failure.  None of
 * them does file I/O, so the page stays put while it runs.
 */
static UINT8
execsvc(code)
    INT16 code;
{
    if (exec_fn == 0 || exec_seg == 0) {
        u.error = ENOEXEC;
        return 0;
    }
    return (UINT8) ovlcall1((INT16 (*) (INT16)) exec_fn, exec_seg, code);
}

void
doexec(name, args, env)
    UINT8 *name, **args, **env;
{
    static UINT8 execing = 0;

    while (execing)
        sleep(&execing, PRIWAIT);
    execing = 1;
    xname = name;
    xargs = args;
    xenv = env;
    xs_depth = 0;
    xs_sp = (UINT16) u.sp;

    if (xchk(xname) && execsvc(1) && rdhdr() && execsvc(2) &&
        execsvc(3) && execsvc(4)) {
        /*
         * Tell the tracer the user task's id, then its program name,
         * before mrelse() drops the old image's pages (after which
         * `xname` is no longer readable).  Port 0xd1 carries the task
         * byte followed by the name, NUL-terminated.  The device and
         * inode of the new image follow on 0xd0 after readin().
         */
        out(0xd1, u.task);                     /* user task id */
        {
            UINT8 *p;
            for (p = xname; ; p++) {
                UINT8 c = getbyte(p);
                out(0xd1, c);
                if (c == 0)
                    break;
            }
        }
        mrelse();
        execsvc(5);             /* arginstall */
        execsvc(6);             /* setusr */
        readin();
#ifdef PTRACE
        /*
         * A tracer that asked to stop on exec gets control here, at
         * the new image's entry, before crt0 calls main.  resched is
         * set, so the syscall return goes through next() rather than
         * back to the new user image.
         */
        if ((u.p->mode & TRACE) && (u.p->trace & TRACEEXEC)) {
            u.p->trace &= ~TRACEEXEC;
            ptrace_stop(u.p, SIGTRAP);
        }
#endif
        /*
         * Tell the simulator which task, device and inode now runs, so
         * its tracer can load the new image's symbol table.  Task byte,
         * device (major then minor), then the inode number, low byte
         * first.
         */
        out(0xd0, u.task);                     /* task byte */
        out(0xd0, ip->i_major);                /* device: major */
        out(0xd0, ip->i_minor);                /* device: minor */
        out(0xd0, (UINT8) ip->i_inum);         /* inode number, low */
        out(0xd0, (UINT8) (ip->i_inum >> 8));  /* inode number, high */
        if (u.error)
            send(u.p, SIGKILL);
    } else
        execsvc(7);             /* argfree */
    if (ip)
        irelse(ip);
    execing = 0;
    wakeup(&execing);
}

/*
 * The two entries.  exec keeps its original two arguments and gets an
 * empty environment; execve adds the vector the shell builds.
 */
void
exec(name, args)
    UINT8 *name, **args;
{
    doexec(name, args, 0);
}

void
execve(name, args, env)
    UINT8 *name, **args, **env;
{
    doexec(name, args, env);
}

/*
 * Get the inode and check access.
 */
UINT8
xchk(name)
    UINT8 *name;
{
    if ((ip = iname(name)) != 0) {
        /*
         * A directory is not a program.  It is not ENOEXEC either:
         * that is the answer for a text file, which exec's caller
         * runs as a script.  A path search has to be able to tell the
         * two apart and keep looking, or "make" in a directory that
         * holds a directory named make runs the directory.
         */
        if ((ip->i_mode & IFMT) == IFDIR) {
            u.error = EACCES;
            return 0;
        }
        if ((ip->i_mode & IFMT) != IFREG || ip->size == 0) {
            u.error = ENOEXEC;
            return 0;
        }
        if (access(ip, IEXEC))
            return 1;
    }
    return 0;
}

/*
 * Read the header
 */
UINT8
rdhdr()
{
    INT16 n;

    u.offset = 0;
    u.segflg = KSEG;
    n = nread(ip, &hdr, sizeof(hdr));
    if (n < 0)
        return 0;
    if (n >= 2 && hdr.ident == '#' && hdr.conf == '!') {
        if (exec_fn == 0 || exec_seg == 0 || xs_depth >= 4) {
            u.error = ENOEXEC;
            return 0;
        }
        /*
         * Read the line here, in resident text.  The service page sits
         * at OVLBASE, and nread() can map a disk module over that same
         * window; a service module that reads the file itself would be
         * pulled out from under its own return address.  With the line
         * already in u.shebang the service only parses and stages,
         * which maps no module.
         */
        u.offset = 0;
        n = nread(ip, u.shebang, sizeof u.shebang - 1);
        if (n < 0) {
            u.error = ENOEXEC;
            return 0;
        }
        u.shebang[n] = 0;
        xs_name = xname;
        xs_args = xargs;
        xs_error = 0;
        xs_depth++;
        if (!execsvc(0)) {
            u.error = xs_error ? xs_error : ENOEXEC;
            return 0;
        }
        irelse(ip);
        ip = 0;
        if (!xchk(xs_newname))
            return 0;
        xname = xs_newname;
        xargs = xs_newargs;
        if (!rdhdr())
            return 0;
        return execsvc(1);
    }
    /*
     * The object header names the instruction set it was built for.
     * A Z80 cannot run Z280 code; a Z280 can run both.  Refusing the
     * wrong arch here is what makes the /bin/<arch> predicates mean
     * "this processor can execute this architecture".
     */
    if (hdr.ident == OBJECT) {
        UINT8 arch = hdr.conf & CONF_ARCH;
#ifdef Z280
        if (arch != CONF_ARCH_Z80 && arch != CONF_ARCH_Z280) {
            u.error = ENOEXEC;
            return 0;
        }
#else
        if (arch != CONF_ARCH_Z80) {
            u.error = ENOEXEC;
            return 0;
        }
#endif
    }
    if (hdr.ident != OBJECT) {  /* old cpm format */
        u.offset = 0;           /* rewind file */
        copy(&cpmhdr, &hdr, sizeof(hdr));
        hdr.text = ip->size;
        hdr.dataoff = hdr.text + hdr.textoff;
    }
    return 1;
}


/*
 * Read in the text and data segments
 */
void
readin()
{
    extern UINT8 rst1[];

    u.segflg = USEG;
    u.p->mode |= LOCKED;
    valid(rst1, 1);
    putbyte(HALT, rst1);
    valid(hdr.textoff, hdr.text);
    nread(ip, hdr.textoff, hdr.text);
    valid(hdr.dataoff, hdr.data);
    nread(ip, hdr.dataoff, hdr.data);

    /*
     * Zero the bss.  The Whitesmith's compiler never emitted a bss
     * (it put everything in data), so no code has ever done this;
     * ccc does, and a segment handed back by segalloc() still holds
     * whatever its previous owner left.  zerouser() ldir's a shared
     * zero page into the region.
     */
    valid(hdr.dataoff + hdr.data, hdr.bss);
    zerouser((UINT8 *) (hdr.dataoff + hdr.data), hdr.bss);

    u.p->mode &= ~LOCKED;       /* no core lock across exec */
}

/*
 * vim: tabstop=4 shiftwidth=4 expandtab:
 */
