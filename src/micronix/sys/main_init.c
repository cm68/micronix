/*
 * the kernel startup
 *
 * This is init-only code: it runs once from main() in task 0 and is
 * then dead.  It is linked high - into the region between _ebss and
 * the 0xd000 scratch window - and main_data.c's expand_bufs() mints
 * buffer headers over it once the init-only functions have returned.
 * The resident data it touches (plist, ilist, flist, mlist, nbuf,
 * btop, rootdir, map0) lives in main_data.c.
 *
 * sys/main_init.c
 * Changed: <2026-09-26 curt>
 */
#include <types.h>
#include <sys/fs.h>
#include <sys/sys.h>
#include <sys/stat.h>
#include <sys/inode.h>
#include <sys/mount.h>
#include <sys/proc.h>
#include <sys/file.h>
#include <sys/buf.h>
#include <sys/con.h>
#include <sys/signal.h>
#include <sys/dlabel.h>
#include <obj.h>
#include <sys/ovl.h>

#include "build.h"
extern INT8 ovlattach(UINT16);
extern void pr(UINT8 *, INT16);
extern void brelse(struct buf *);
extern void cus(void);
extern void plogo(void);
extern void pinit(void);
extern void meminit(void);
extern void binit(void);
extern void pcon(void);
extern void bopen(UINT16, UINT16);
extern void panic(UINT8 *);
extern void irelse(struct inode *);
extern void ovlplaceall(void);
extern UINT8 intr_attach(void);
extern INT8 intr_attached(UINT16);

/*
 * resident data, defined in main_data.c (and malloc.c / con.c)
 */
extern struct proc *swapproc;
extern struct inode *rootdir;
extern UINT16 nbuf;
extern UINT16 totmem;
extern struct buf *btop;
extern UINT8 map0[];
extern UINT8 lowbss[];           /* uhdr.s's _lowbss: the freed low memory */
extern UINT8 nmtab;             /* uhdr.s's _nmtab: the published count */
extern UINT8 procstride;        /* uhdr.s's _procstride: sizeof(struct proc) */
extern UINT8 segmap[];          /* malloc.c */
extern UINT16 nsegs;
extern UINT16 lastseg;            /* uhdr.s's _lastseg: the allocator hint */
extern UINT8 segalloc(void);    /* malloc.c: a segment is a byte */
extern void swapinit(void);          /* malloc.c */
extern void nodev(void);             /* con.c */
extern UINT16 kino;               /* uhdr.s's _kino: the inode we booted from */

/*
 * A module page.  setdev.c has its own copy of these two numbers for the
 * same file it reads here; the loader has to agree with it.
 */
#define PAGESHIFT 12
#define PAGESZ	(1 << PAGESHIFT)

/*
 * Enumerate the drives behind one controller: read each unit's label and
 * print the drives that answer.  This is init-only code, reclaimed once
 * main() returns.  The geometry is read into a local struct dlgeom, not
 * the driver's own, because the driver's data layout is its own business
 * - the driver's strat installs a minimal geometry for the label read the
 * first time it sees a drive with none.  A unit with nothing behind it
 * does not answer, and the driver's watchdog turns that silence into an
 * error in a couple of seconds.
 */

/* prototypes for functions defined below */
INT16 nread(struct inode *, UINT8 *, UINT16);
INT8 memprobe(void);
INT16 tmount(INT16, struct inode *, UINT8, UINT8 *);
UINT16 imap(struct inode *, UINT16, UINT16 *, UINT8);
struct buf * bread(UINT16, UINT16);
struct inode * iget(INT16, INT16);
void copy(char *, char *, int);
void zero(char *, int);
static void
drvprobe(major, name, ndrv)
    UINT8 major;        /* < NBDEV (10) and < NCDEV (13) */
    UINT8 *name;
    UINT8 ndrv;
{
    struct dlgeom g;
    struct buf *b;
    struct dlabel *lp;
    UINT8 *p;
    UINT16 dev, unit, mb;

    for (unit = 0; unit < ndrv; unit++) {
        dev = (major << 8) | (DL_WHOLE << 5) | unit;
        zero(&g, sizeof g);
        if (dllabel(dev, DL_WHOLE, &g, 0, 0) != 1)
            continue;
        b = bread(0, dev);
        if (b == 0)
            continue;
        p = bhold(b);
        lp = (struct dlabel *) &p[DL_OFFSET];
        mb = (UINT16) ((UINT32) g.tracks * g.heads * g.sectors >> 11);
        pr("%s%d: %s %s, %d MB\n", name, unit, lp->d_mfg, lp->d_model, mb);
        brel();
        brelse(b);
    }
}

/*
 * System initialization
 */
void
main()
{
    UINT8 ronly = 0;

    cus();                      /* custom hardware */
    zero(lowbss, 416);          /* clear the freed low-memory bss */
    nmtab = NMOUNT;             /* publish the mount table's size, 0x3ea */
    procstride = sizeof(struct proc);  /* and the process table's, 0x3ec */
    enable();                   /* enable interrupts */
    plogo();
    pinit();                    /* plist, see below */
    meminit();                  /* memory */
    binit();                    /* buffers (segalloc's the boot page) */
    pcon();                     /* below */
    bopen(rootdev, WRITE);
    if (u.error) {
        u.error = 0;
        bopen(rootdev, READ);
        if (u.error)
            panic("Can't read root device");
        ronly = 1;
        pr("\nRoot device is read-only\n\n");
    }
    tmount(rootdev, 0, ronly, "/");
    if ((rootdir = iget(1, rootdev)) == 0)
        panic("Can't get root dir");
    u.cdir = rootdir;
    rootdir->count = 2;
    irelse(rootdir);
    u.p->tty = 0;               /* not tied to any tty */
    ovlplaceall();              /* the driver modules riding in our own file */
    coninit();                  /* the console tty, now that its page exists */
    intr_attach();              /* tickle each card, wire its interrupt line */

    /*
     * Enumerate the drives behind each controller: read every unit's
     * label and print the drives that answer.  This is init-only code, so
     * it costs no resident space; a unit with nothing behind it does not
     * answer, and the driver's watchdog turns that silence into an error
     * in a couple of seconds.
     *
     * Enumerate only controllers that answered their interrupt probe.
     * "No card" and "no drive" are different questions, and the tickle
     * has already answered the first: a card that is not in the machine
     * raised no line and is not in intrseg[].  Reading a unit through a
     * controller that is not there would only report the watchdog timing
     * out, which is not news about a drive.  Drivers that declare no
     * probe at all return -1 and are still enumerated.
     */
    {
        struct ovlhdr *h;
        UINT8 i, j;
        UINT8 nm[12];

        for (i = 1; i < nbdev; i++)
            if (biosw[i].strat != &nodev && bdevseg[i] &&
                intr_attached(bdevseg[i]) != 0) {
                h = ovlbmap(i);
                if (h && h->ndrv) {
                    for (j = 0; j < 12; j++)
                        nm[j] = h->name[j];
                    drvprobe(i, nm, h->ndrv);
                }
            }
    }
    /*
     * A unit that did not answer sets u.error - that is how the driver
     * reports the silence - and the enumeration is over, so none of it
     * is the system's error.  It must not outlive the probe: swapinit()
     * reads u.error as "the swap device's open failed", and a stale one
     * there costs the machine its swap over a drive that is not fitted.
     */
    u.error = 0;
    ovlbmap(major(rootdev));

    /*
     * The swap map, last, and here rather than in the swapper.
     *
     * sys/trap.c forks the login process and the parent becomes the
     * swapper, and fork() swaps a child out when there is a swap device
     * to put it on (sys/fork.c).  So the swapper's own loop is not the
     * first thing that can reach the map - the fork that makes the
     * swapper can - and a map still all zeros would fail the first
     * allocation and kill the child it was meant to make room for.
     *
     * Here rather than earlier because it opens the swap device, which
     * reads its label, and that is a bread: it wants the buffer cache,
     * the drivers and the overlay area, and after ovlplaceall() all
     * three are up.  It is also before expand_bufs() mints the rest of
     * the pool, which is what makes the label read a block already in
     * the cache rather than a seek (sys/malloc.c, swapinit).
     */
    swapinit();
}

/*
 * Copy one 512-byte block into the module page under construction.
 *
 * The destination is the overlay window itself, and pointedly not the
 * scratch window: this is init-only code, folded to data and parked at
 * _ebss (sys/GNUmakefile), and the park runs from 0xcbc9 up past 0xdfff -
 * so the page the scratch window shows is the page this function is
 * executing from, and holding it pulls the code out from under the
 * instruction pointer.  0xc000 is below the park and is where the page is
 * going anyway, so the page is built where it will run.  Nothing else
 * wants the frame for the moment the copy is on: the read that fills it
 * has already happened, and reading is what maps the frame back.
 *
 * map0 only: the registers are write-only.  u.drv and the map register
 * are kept together across the copy so an interrupt cannot put a
 * different page back under the next instruction of the loop.
 */
static
void
putblk(bp, seg, off)
    struct buf *bp;
    UINT8 seg;
    UINT16 off;
{
    UINT8 save;

    /*
     * u.drv goes with the map register, before it.  The tick runs a
     * driver through ovlcall() while this copy is on, and its restore
     * puts back the page u.drv names; if that still named the page we
     * came in with, the rest of the block would go there instead of
     * into the module page.
     */
    save = u.drv;
    u.drv = (UINT8) seg;
    map0[2 * OVLSEG] = (UINT8) seg;
    copy(bhold(bp), (UINT8 *) OVLBASE + off, 512);
    brel();
    u.drv = save;
    map0[2 * OVLSEG] = save;
}

/*
 * A hole in the file: a block the file does not own, which reads as zeros.
 * The kernel's own image is written to a diskette through a writer that
 * skips an all-zero block rather than spend a diskette block on it, and
 * the module pages have such blocks - a page of driver code is rarely all
 * nonzero, and the padding between pages always is not.  A hole is not a
 * read failure: it is the zero half of a sparse file, and it goes into
 * the page as zeros.
 */
static
void
putzero(seg, off)
    UINT16 seg, off;
{
    UINT8 save;
    UINT8 *p;
    UINT16 n;

    save = u.drv;
    u.drv = (UINT8) seg;
    map0[2 * OVLSEG] = (UINT8) seg;
    p = (UINT8 *) OVLBASE + off;
    for (n = 0; n < 512; n++)
        *p++ = 0;
    u.drv = save;
    map0[2 * OVLSEG] = save;
}

/*
 * Place the driver modules that ride in the kernel's own file.
 *
 * The build appends one 4K page per driver past the object's own extent,
 * and setdev stamps the root driver's page into the slot the kernel is
 * already running with.  The rest are reachable only by reading the file
 * back, and that is what this does: the loader left the inode it booted
 * this kernel from in kino, the object header at the front of that file
 * gives the extent the build padded to - the same arithmetic setdev's
 * modbase() does, and it must include the symbol table, which an
 * unstripped kernel carries - and every whole page past it is a module.
 * A page's first bytes are the major it serves, so the order they were
 * appended in does not matter and there is no table of them here.
 *
 * This is init-only code, so it costs no resident space, and it runs
 * before the swapper forks (trap.c), so nothing else is in flight while
 * the frame is spoken for.  The page is built through the frame itself
 * rather than through the scratch window (putblk below).
 */
void
ovlplaceall()
{
    struct obj hdr;
    struct inode *ip;
    INT32 modbase;
    UINT16 nmod, n, i, ra, bn;
    UINT8 seg, bmaj, cmaj;      /* segment and majors are bytes */
    INT16 bad;
    struct buf *bp;
    UINT8 *s;

    if (kino == 0)              /* the loader did not say: nothing to read */
        return;
    if ((ip = iget(kino, rootdev)) == 0)
        return;

    u.offset = 0;
    u.segflg = KSEG;
    if (nread(ip, (UINT8 *) &hdr, sizeof(hdr)) < 0) {
        irelse(ip);
        return;
    }
    /*
     * Round the extent up to a page with shifts, not division: a long
     * divide would pull a member out of libc.a, and libc's objects are
     * plain ones the linker parks below the slot (cmd/ld/ld.c's
     * pass1_layout), where the text of an earlier object has already
     * been written.  The shifts are qshl/qshr, which are in the u page
     * and linked either way.
     */
    modbase = (INT32) sizeof(hdr) + hdr.table + hdr.text + hdr.data;
    modbase = ((modbase + PAGESZ - 1) >> PAGESHIFT) << PAGESHIFT;
    if (modbase >= (INT32) ip->i_size) {     /* nothing was appended */
        irelse(ip);
        return;
    }
    nmod = (UINT16) ((ip->i_size - modbase) >> PAGESHIFT);

    for (n = 0; n < nmod; n++) {
        /*
         * The page's first block is the module's header, and the majors
         * in it settle whether the page is worth placing.  The driver the
         * kernel was booted from is already running out of the slot
         * setdev stamped into, so its appended page is a second copy of a
         * driver that is already here - and placing it again is not the
         * harmless thing it looks like.  A second placement puts a second
         * handler on the driver's interrupt line, so every interrupt its
         * card raises is served twice and the second pass runs a chip the
         * first has already drained; it arms a second tick over the same
         * driver; and it moves the driver to a segment of its own while
         * the copy the kernel is running from stays where it was.
         *
         * So the header is read before the segment is spent, and a page
         * whose binding is already placed is skipped.  Each namespace
         * answers for itself: a char major does not hide a block major
         * with the same number, or the reverse.
         */
        bn = imap(ip, (UINT16) (modbase >> 9) + n * 8, &ra, IREAD);
        if (bn == 0 || (bp = bread(bn, rootdev)) == 0) {
            pr("ovl: page %d will not read\n", n);
            continue;
        }
        s = bhold(bp);
        bmaj = ((struct ovlhdr *) s)->major;
        cmaj = ((struct ovlhdr *) s)->cmajor;
        brel();
        if ((bmaj && bmaj < NBDEV && bdevseg[bmaj]) ||
            (cmaj && cmaj < NCDEV && cdevseg[cmaj])) {
            brelse(bp);
            continue;
        }
        seg = segalloc();
        putblk(bp, seg, 0);
        brelse(bp);
        bad = 0;
        for (i = 1; i < PAGESZ / 512; i++) {
            bn = imap(ip, (UINT16) (modbase >> 9) + n * 8 + i, &ra, IREAD);
            if (bn == 0) {                  /* a hole reads as zeros */
                putzero(seg, i * 512);
                continue;
            }
            if ((bp = bread(bn, rootdev)) == 0) {   /* a real read failure */
                bad = 1;
                continue;
            }
            putblk(bp, seg, i * 512);
            brelse(bp);
        }
        if (bad) {
            pr("ovl: page %d is short\n", n);
            continue;
        }
        /*
         * ovlattach maps the page into the frame before it reads the
         * header, so afterwards OVLBASE is this module's header whether
         * the driver's init accepted it or refused.
         */
        ra = ovlattach(seg);
        if (ra)
            pr("ovl: %d/%d not placed\n", bmaj, cmaj);
    }
    irelse(ip);
}

/*
 * Initialize the first proc structure
 */
void
pinit()
{
    UINT8 i;

    u.p = swapproc;
    /*
     * mem.s reads the current map through curmem, and until the first
     * switch the current map is the kernel's own - the identity map the
     * swapper is given below.  Nothing reaches a user page before then,
     * but a zero here would point segment 0 into the window if it did.
     */
    curmem = (UINT8 *) u.p->mem;
    u.p->mode = ALLOC | ALIVE | AWAKE | LOADED | LOCKED | SYS;
    u.p->pri = PRISWAP;
    u.p->nice = 128;
    u.p->pid = 0;
    u.p->slist[SIGTINT] = (UINT16 (*)())1;    /* ignore record-available signal */
    u.p->slist[SIGBACK] = (UINT16 (*)())1;    /* ignore job-control notification */
    copy("swap", u.p->args, 5);

    for (i = 0; i < 17; i++) {  /* memory map */
        u.p->mem[i].seg = i;
        u.p->mem[i].per = FULL;
    }

    u.p->mem[16].seg = USERSEG; /* other procs will use seperate seg */
    u.p->nsegs = 17;            /* actually 16; used by mget() */
}

/*
 * Print the logo
 */
void
plogo()
{
    pr("\nMicronix 2.0\n");
#ifdef BUILD_DATE
    pr(BUILD_DATE);
#else
    pr("Created 11/9/83\n");
#endif
    pr("Copyright 1983 Gary Fitts\n\n");
}

/*
 * Check that there is enough memory to run.
 */
void
pcon()
{
    if (totmem < 128 || (totmem < 256 && swapdev == 0))
        panic("Not enough memory to run");
}

/*
 * The probe byte at 0x1000.  It is signed on purpose: after a zero is
 * written, the predecrement below has to read back as -1, which is how
 * the probe tells a page that answered from open bus.
 */
#define ADDR	(*(INT8*)0x1000)

/*
 * Read the probe byte through a function of its own.  The compiler
 * folds a load straight after a store to the same address, using the
 * value it just stored; that is exactly what must not happen here,
 * because the point of the read is to see whether the page held the
 * store at all.  Open bus reads 0xff, which looks like the -1 the
 * decrement would have written, so a folded first read lets the probe
 * run to MAXSEG and every machine report a full megabyte.
 */
INT8
memprobe()
{
    return ADDR;
}

/*
 * Find out how much memory is present.
 *
 * Memory runs up from segment 16 with no gap in it, so the first page
 * that is not there is where the machine ends and there is nothing above
 * it to ask about.  The probe stops on that page and the rest of the
 * window is marked used, not left free: segalloc() reads segmap[n] as
 * "in use" (the map is reused for allocation once this is done), and a
 * segment past the end of memory left looking free is one it can hand
 * out - which aliases real memory onto open bus, 0xff reads, and a
 * system that behaves as though the block it read was the block it
 * asked for.
 *
 * Set nsegs to the number of 4K segments, and set segmap[n] to 1 if the
 * nth segment is missing.
 */
void
meminit()
{
    INT16 n;

    di();
    nsegs = MAXSEG - 16;
    lastseg = 16;               /* the first segment past the kernel's own */
    for (n = 16; n < MAXSEG; n++) {
        map0[2] = n;
        ADDR = 0;
        if (memprobe() != 0 || --ADDR != -1)
            break;
    }
    for (; n < MAXSEG; n++) {
        segmap[n] = 1;
        nsegs--;
    }
    map0[2] = 1;                /* seg 1 -> page 1, back to identity */
    ei();

    totmem = (nsegs << 2) + 64;     /* full memory, saved for signon() */
}

/*
 * Initialize the blist. Called once from main().
 */
void
binit()
{
    struct buf *b;
    UINT8 seg;

    /*
     * Seed the 8 boot buffers from one 4K segment.  Buffer data now lives
     * in the unmapped physical segments, reached through the BUFSEG window:
     * block i has data = BUFWIN + (i&7)*512 and xmem = its segment.  blist
     * holds exactly the 8 boot headers (the last .bss object, see
     * textpad.s); expand_bufs() mints the rest contiguously off &blist[8]
     * once the init-only functions have returned.
     */
    seg = segalloc();
    nbuf = 8;
    btop = blist + nbuf;
    for (b = blist; b < btop; b++) {
        zero(b, sizeof(*b));
        b->data = (UINT8 *)BUFWIN + ((b - blist) & 7) * 512;
        b->xmem = seg;
    }
}

/*
 * vim: tabstop=4 shiftwidth=4 expandtab:
 */
