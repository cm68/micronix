/*
 * The exec service page.
 *
 * sys/execscript.c
 *
 * The resident exec path calls this page through ovlcall for every
 * stage of building the new image's stack:
 *
 *	0  parse and stage a #! script
 *	1  argscan      measure argv/envp
 *	2  fit          image and block fit
 *	3  argalloc     reserve the block's pages
 *	4  argbuild     copy strings and vectors into the new stack
 *	5  arginstall   hand the pages to the process after mrelse
 *	6  setusr       pc, ids, signal dispositions
 *	7  argfree      release a failed exec's pages
 *
 * None of it calls a disk or character driver, so the page stays at
 * OVLBASE for the whole call.  The #! line itself is read by resident
 * rdhdr(): nread() can map a disk module over this same page, and a
 * service that read the file would be pulled out from under its own
 * return address.
 *
 * For #!, the new argv is staged in the old user stack:
 *
 *	[interp, arg?, script, args[1..], 0]
 *
 * The resident loop then opens the interpreter and runs again.  The
 * vectors and strings are below the caller's stack pointer, one level
 * below the previous level, so a script whose interpreter is itself a
 * script nests without stepping on the outer level's strings.
 *
 * The caller's own argv is never modified; a failed interpreter exec
 * leaves the old image and its arguments exactly as they were.
 */
#include <types.h>
#include <sys/sys.h>
#include <sys/fs.h>
#include <sys/proc.h>
#include <sys/buf.h>
#include <sys/inode.h>
#include <sys/stat.h>
#include <sys/signal.h>
#include <obj.h>
#include <errno.h>

extern struct user u;
extern struct obj hdr;
extern struct inode *ip;
extern UINT8 *xargs, **xenv;
extern INT16 getbyte(char *);
extern UINT16 getword(UINT8 **);
extern INT16 copyout(char *, char *, int);
extern INT16 putword(UINT16, UINT16 *);
extern UINT8 segalloc(void);
extern void segfree(UINT16);
extern void newmap(struct proc *), taskload(struct proc *);
extern UINT16 nsegs;
extern void zero(char *, int);
extern UINT8 memwant;
extern void sleep(INT16, UINT8);
extern void mfree(struct proc *);

extern UINT8 *xs_name;              /* pathname being exec'd, user */
extern UINT8 **xs_args;             /* the argv handed to exec */
extern UINT8 *xs_newname;           /* interpreter path, user copy */
extern UINT8 **xs_newargs;          /* staged argv, user */
extern UINT8 xs_error;              /* errno back to the resident path */
extern UINT16 xs_sp;                /* user-stack scratch cursor */

/* The argument block's working state, here rather than resident. */
static UINT16 nargs = 0;
static UINT16 nenv = 0;
static UINT16 nbytes = 0;
static UINT16 argsize = 0;
static UINT8 argseg[16];
static UINT8 argfirst;
static UINT8 argheld;
static UINT8 argpage;
static struct buf argbuf;

static INT16
shebang()
{
    UINT8 *line, *ipath, *opath, *p, *q;
    UINT16 base, av, d, na, ne, i;

    if (xs_name == 0)           /* the placement call from ovlplace */
        return 0;

    line = u.shebang;           /* read by rdhdr() */
    if (line[0] != '#' || line[1] != '!') {
        xs_error = ENOEXEC;
        return 0;
    }
    for (p = line; *p; p++)
        if (*p == '\n' || *p == '\r') {
            *p = 0;
            break;
        }
    p = line + 2;
    while (*p && *p <= ' ')
        p++;
    if (*p == 0) {
        xs_error = ENOEXEC;
        return 0;
    }
    ipath = p;
    while (*p > ' ')
        p++;
    if (*p)
        *p++ = 0;
    while (*p && *p <= ' ')
        p++;
    opath = 0;
    if (*p) {
        opath = p;
        q = p;
        while (*p && *p != '\n' && *p != '\r')
            p++;
        while (p > q && p[-1] <= ' ')
            p--;
        *p = 0;
    }

    /*
     * One copy of the whole line, so the interpreter and its argument
     * are already user strings; their addresses are the offsets the
     * parse left in u.shebang.  The vector goes below the copy.
     */
    base = xs_sp - 64;
    if (base < 0x1000) {
        xs_error = E2BIG;
        return 0;
    }
    if (copyout(line, (UINT8 *) base, 64) < 0) {
        xs_error = E2BIG;
        return 0;
    }

    na = 0;
    if (xs_args)
        for (; getword(xs_args + na); na++)
            ;
    ne = 3 + (opath != 0) + (na ? na - 1 : 0);
    av = (base - 2 * ne) & 0xfffe;
    if (av < 0x1000) {
        xs_error = E2BIG;
        return 0;
    }

    xs_newname = (UINT8 *) (base + (ipath - line));
    d = av;
    putword((UINT16) xs_newname, (UINT16 *) d);
    d += 2;
    if (opath) {
        putword((UINT16) (base + (opath - line)), (UINT16 *) d);
        d += 2;
    }
    putword((UINT16) xs_name, (UINT16 *) d);
    d += 2;
    for (i = 1; i < na; i++) {
        putword(getword(xs_args + i), (UINT16 *) d);
        d += 2;
    }
    putword(0, (UINT16 *) d);

    xs_newargs = (UINT8 **) av;
    xs_sp = av - 2;
    xs_error = 0;
    return 1;
}
/*
 * Check fit.  The argument block is placed at the top of user memory,
 * so the image and its heap, plus the block, must all fit.  The
 * header's sizes are the file's, so add them a step at a time: a sum
 * that wraps would look small and let an image run past the end of
 * user memory.
 */
UINT8
fit()
{
    UINT16 brake, tbrake, sp;

    if (hdr.dataoff > MAXMEM - hdr.data) {
        u.error = ENOMEM;
        return 0;
    }
    brake = hdr.dataoff + hdr.data;
    if (hdr.bss > MAXMEM - brake) {
        u.error = ENOMEM;
        return 0;
    }
    brake += hdr.bss;

    if (hdr.textoff > MAXMEM - hdr.text) {
        u.error = ENOMEM;
        return 0;
    }
    tbrake = hdr.textoff + hdr.text;
    if (tbrake > brake)
        brake = tbrake;

    /*
     * The block uses the top byte as well as the rest of user memory,
     * so its base is one past 0xffff - argsize.  The image and heap
     * must end at or below it.
     */
    sp = 0xFFFF - argsize + 1;
    if (brake > sp || hdr.heap > sp - brake) {
        u.error = ENOMEM;
        return 0;
    }
    u.brake = (UINT8 *) brake;
    return 1;
}

/*
 * The length of a user string, bounded.  getbyte reads the caller's
 * address space through the 0xc000 window; the bound keeps an
 * unterminated string from walking the machine.
 */
static UINT16
ulen(s)
    UINT16 s;
{
    UINT16 n;

    for (n = 0; n < MAXMEM; n++)
        if (getbyte(s + n) == 0)
            break;
    return n;
}

/*
 * Count the vectors and measure the strings.
 *
 * The block is placed flush at the top of user memory, so the total
 * has to be known before the copy.  This pass reads the vectors and
 * walks the strings for their lengths; argbuild() then copies them
 * straight into the new segments.  The extra read is deliberate: it
 * makes the stack cost exactly the arguments and nothing more.
 *
 * argsize is argc (2) + the two null terminators (4) + a pointer for
 * every string + the strings themselves.
 */
UINT8
argscan(args, env)
    UINT8 **args, **env;
{
    UINT16 i, s, len, need;

    nargs = nenv = nbytes = 0;
    argsize = 6;                /* argc, and the argv/envp terminators */

    if (args) {
        for (i = 0; (s = getword(args + i)) != 0; i++) {
            len = ulen(s);
            if (len > MAXMEM - 3) {
                u.error = E2BIG;
                return 0;
            }
            need = len + 3;             /* string, null, pointer */
            if (argsize > MAXMEM - need) {
                u.error = E2BIG;
                return 0;
            }
            argsize += need;
            nbytes += len + 1;
            nargs++;
        }
    }
    if (env) {
        for (i = 0; (s = getword(env + i)) != 0; i++) {
            len = ulen(s);
            if (len > MAXMEM - 3) {
                u.error = E2BIG;
                return 0;
            }
            need = len + 3;
            if (argsize > MAXMEM - need) {
                u.error = E2BIG;
                return 0;
            }
            argsize += need;
            nbytes += len + 1;
            nenv++;
        }
    }

    /*
     * Keep page 0 out of the stack: a block that reaches below 0x1000
     * would overwrite the grow segment mrelse() leaves in mem[0].
     */
    if (argsize > 0xEFFF) {
        u.error = E2BIG;
        return 0;
    }
    return 1;
}

/*
 * Map a new stack page in the buffer window.  bhold() on a fake header
 * stacks the segment it replaces and brel() puts it back, so the window
 * is the kernel's again after the build.  getbyte() reads the caller
 * through the other window (0xc000), which is what lets the old image
 * and the new stack be touched at the same time.
 */
static UINT8 *
argwin(page)
    UINT16 page;
{
    argbuf.xmem = argseg[page];
    argbuf.data = (UINT8 *) BUFWIN;
    argheld = 1;
    return (bhold(&argbuf));
}

static void
argrel()
{
    if (argheld) {
        brel();
        argheld = 0;
    }
    argpage = 0xff;
}

static void
argmap(page)
    UINT16 page;
{
    if (argheld && page == argpage)
        return;
    argrel();
    argwin(page);
    argpage = page;
}

static void
argput(addr, c)
    UINT16 addr; UINT8 c;
{
    argmap(addr >> 12);
    ((UINT8 *) BUFWIN)[addr & 0xFFF] = c;
}

static UINT8
argget(addr)
    UINT16 addr;
{
    argmap(addr >> 12);
    return (((UINT8 *) BUFWIN)[addr & 0xFFF]);
}

static void
argputw(addr, v)
    UINT16 addr, v;
{
    argput(addr, (UINT8) v);
    argput(addr + 1, (UINT8) (v >> 8));
}

/*
 * Copy one user string to the stack page.  *room is what is left of the
 * page; running out before the null means the list does not fit, which
 * is E2BIG rather than a write off the end.
 */
static UINT8
argcopy(s, dp, roomp)
    UINT16 s; UINT16 *dp, *roomp;
{
    UINT8 c;
    UINT16 d, room;

    d = *dp;
    room = *roomp;
    while (room) {
        c = getbyte(s++);
        argput(d, c);
        d++;
        room--;
        if (c == 0) {
            *dp = d;
            *roomp = room;
            return 1;
        }
    }
    return 0;
}

/*
 * Reserve the segments for the block's pages.  This happens before
 * mrelse(), while the old image still owns its pages, so a full machine
 * may have to make room first.  The old path allocated the stack only
 * after the old pages were free and never met this shortage; this one
 * waits for the swapper rather than failing the exec.
 */
UINT8
argalloc()
{
    UINT16 p, n;

    argfirst = (0xFFFF - argsize + 1) >> 12;
    n = 16 - argfirst;
    /*
     * The block is reserved before mrelse() frees the old image, so on a
     * small machine there may be no page to reserve yet.  That is not an
     * error: it is a shortage the swapper can fix by taking another
     * process out.  Asking for one here (memwant and a sleep on mfree,
     * the way grow() asks) is what makes exec work when the machine is
     * full instead of answering ENOMEM and leaving the command unrun.
     *
     * Sleeping inside the service page is safe.  doexec() holds the
     * system-wide execing lock, so no other process can enter this page
     * and change its staging state, and ovlcall1() has already put this
     * process's entry in u.drv, so a switch away and back maps the page
     * again.
     */
    while (nsegs < n) {
        memwant = 1;
        sleep(&mfree, PRIMEM);
    }
    for (p = 0; p < 16; p++)
        argseg[p] = 0;
    for (p = argfirst; p < 16; p++)
        argseg[p] = segalloc();
    return 1;
}

/*
 * Build the block flush at the top of user memory: the strings end at
 * 0xffff and the vectors sit below them, so the stack costs exactly
 * argsize and everything below it is left to the image.  The strings
 * are copied once here; argscan() has already measured them.
 */
UINT8
argbuild(args, env)
    UINT8 **args, **env;
{
    UINT16 i, s, d, room, sp, av, a;

    sp = 0xFFFF - argsize + 1;
    av = sp + 2;
    a = av + 2 * (nargs + nenv + 2);   /* the string area; 0 if no strings */
    u.sp = (UINT16 *) sp;

    argheld = 0;
    argpage = 0xff;
    room = nbytes;

    argputw(sp, nargs);
    d = a;
    for (i = 0; i < nargs; i++) {
        s = getword(args + i);
        argputw(av + 2 * i, d);
        if (!argcopy(s, &d, &room))
            goto big;
    }
    argputw(av + 2 * nargs, 0xFFFF);        /* argv terminator, -1 (exec(2)) */
    for (i = 0; i < nenv; i++) {
        s = getword(env + i);
        argputw(av + 2 * (nargs + 1 + i), d);
        if (!argcopy(s, &d, &room))
            goto big;
    }
    argputw(av + 2 * (nargs + 1 + nenv), 0);    /* envp terminator */

    /*
     * The first bytes of argv[0], for ps, stopping at the null.  The
     * table field is fourteen so /bin/rshd survives; ps prints it with
     * the same width.
     */
    zero(u.p->args, 14);
    i = nbytes < 14 ? nbytes : 14;
    for (d = 0; d < i; d++) {
        ((UINT8 *) u.p->args)[d] = argget(a + d);
        if (((UINT8 *) u.p->args)[d] == 0)
            break;
    }

    argrel();
    return 1;

big:
    argrel();
    u.error = E2BIG;
    return 0;
}

/*
 * Hand the block's pages to the process after mrelse() has cleared the
 * old image.  mrelse() keeps page 15 - the old stack - so free it here,
 * now that nothing reads it, and install the pages the block uses.
 */
void
arginstall()
{
    UINT16 p, n;
    UINT8 old, grow;

    old = u.p->mem[15].seg;
    grow = u.p->mem[0].seg;
    n = 0;
    for (p = argfirst; p < 16; p++) {
        u.p->mem[p].seg = argseg[p];
        u.p->mem[p].per = FULL;
        argseg[p] = 0;              /* the process owns it now */
        n++;
    }
    if (old != grow)
        segfree(old);
    u.p->nsegs = 2 + n;             /* grow, the block's pages, and u */
    newmap(u.p);
    taskload(u.p);
}

/*
 * Release whatever a failed exec reserved.  On success the entries were
 * cleared by arginstall().
 */
void
argfree()
{
    UINT16 p;

    argrel();
    for (p = 0; p < 16; p++) {
        if (argseg[p]) {
            segfree(argseg[p]);
            argseg[p] = 0;
        }
    }
    argfirst = 0;
}

/*
 * Set up user's pc, id's, and signals.
 */
void
setusr()
{
    static INT16 *sp, *st;

    u.pc = hdr.textoff;
    u.u_euid = (ip->i_mode & ISUID) ? (ip->i_uid) : (u.u_uid);
    u.u_egid = (ip->i_mode & ISGID) ? (ip->i_gid) : (u.u_gid);
    for (sp = u.p->slist, st = sp + NSIG; sp < st; sp++)
        if (*sp > 1)
            *sp = 0;
}

/*
 * The service entry.  The resident exec path calls this through
 * ovlcall1(exec_fn, exec_seg, code); each code is one stage of the
 * exec build, and the page is mapped only for the call.
 */
INT16
execservice(code)
    INT16 code;
{
    switch (code) {
    case 0:
        return shebang();
    case 1:
        return argscan(xargs, xenv);
    case 2:
        return fit();
    case 3:
        return argalloc();
    case 4:
        return argbuild(xargs, xenv);
    case 5:
        arginstall();
        return 1;
    case 6:
        setusr();
        return 1;
    case 7:
        argfree();
        return 1;
    }
    return 0;
}

/* vim: set tabstop=4 shiftwidth=4 noexpandtab: */
