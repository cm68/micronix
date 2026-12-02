/*
 * the kernel's resident data and the buffer-pool grower
 *
 * This is the data half of the old main.c.  The init-only code that
 * used to share this file moved to main_init.c, which is linked high
 * (into the region expand_bufs() below reclaims as buffer headers).
 * What stays here is resident: the process/inode/file/mount tables,
 * the kernel configuration globals (formerly con.c) and the two MMU
 * map register arrays, plus expand_bufs() itself - it cannot be
 * reclaimed, because it is the routine that mints the buffer headers
 * over the init-only code, and would overwrite itself if it lived there.
 *
 * sys/main.c
 * Changed: <2026-09-20 curt>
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
#include <sys/ovl.h>
#include <sys/signal.h>
extern void pr(UINT8 *, INT16);

/*
 * Kernel configuration, formerly con.c.  These are resident globals:
 * they must not move into the reclaimed highmem region.
 */
UINT16 rootdev = 0x0300;          /* hddma drive 0 (Seagate 5 meg) */
UINT16 swapdev = 0x0000;          /* none until setdev points it at a slice */
UINT16 swapsize = 0;              /* no. of swap blocks */
UINT16 swapaddr = 0;              /* block number of first swap block */

/*
 * static initialization.
 */
struct proc plist[NPROC] = 0;
struct proc *swapproc = &plist[0];
struct proc *initproc = &plist[1];
struct inode ilist[NINODE] = 0;
struct inode *rootdir = 0;
struct file flist[NFILE] = 0;
extern struct mount mlist[];    /* uhdr.s's _mlist: the mount table */

/*
 * Buffer stuff initialized in binit
 */
UINT16 nbuf = 0;                  /* buffered by nothing but MAXBUFS */
UINT16 totmem = 0;                /* total memory in K, saved by pcon() */
struct buf *btop = 0;

UINT8 map0[];

UINT8 lowbss[];                  /* the freed low memory, 0x260 (uhdr.s) */
extern UINT8 nbufs;             /* uhdr.s's _nbufs: the published count */
extern UINT16 nsegs;            /* malloc.c: free 4K segments */

extern UINT8 segalloc(void);    /* malloc.c: a segment is a byte */
extern void nodev(void);             /* con.c */

/*
 * The ceiling on the pool.  expand_bufs() would otherwise mint whatever
 * the resident .bss leaves between _ebss and SCRWIN.  That was past what
 * the count can carry when this was written - 282 buffers, and nbuf
 * wrapped at 256 - and it is under the cap now, the kernel having
 * grown into the headroom; the cap stays as the ceiling-independent
 * bound.  256 is also 32 of the 4K segments the blocks come from, which
 * is what the budget is really made of, and no filesystem here wants
 * more cache than that.
 *
 * DEBUGBUFS is the opt-in for a much smaller clamp, so a cache bug shows
 * up quickly instead of an hour into a recompile.  "make DEBUGBUFS=1" in
 * sys is how the host build asks for it.
 */
#ifdef DEBUGBUFS
#define MAXBUFS  32
#else
#define MAXBUFS  256
#endif

/*
 * Keep enough 4K segments free for user processes.  The cache is sized
 * once, at boot, after the driver modules and the first process have
 * taken their segments, and it cannot be given back later: a machine
 * with little memory must not spend the rest on blocks it is not using.
 * Thirty-two segments is 128K, or about eight processes with four pages
 * apiece.  At 384K that still leaves a useful pool; at 512K the header
 * area, not this reserve, is what limits the pool.
 */
#define MINUSERSEGS 32

/*
 * The signon report: the machine summary, printed once the buffer cache
 * is at its final size, so the cache-block count is the one that matters.
 */

/* prototypes for functions defined below */
void zero(char *, int);
void
signon()
{
    UINT8 i;

    pr("%d processes\n", NPROC);
    pr("disks: ");
    for (i = 1; i < nbdev; i++)
        if (biosw[i].strat != &nodev && bdevseg[i]) {
            ovlbmap(i);
            pr("%s ", devname);
        }
    pr("\nroot dev: ");
    if (ovlbmap(major(rootdev)))
        pr("%s/%d\n", devname, minor(rootdev));
    else
        pr("nodev/%d\n", minor(rootdev));
    if (swapdev) {
        pr("swap dev: ");
        if (ovlbmap(major(swapdev)))
            pr("%s/%d\n", devname, minor(swapdev));
        else
            pr("nodev/%d\n", minor(swapdev));
    } else
        pr("swap dev: nodev/0\n");
    pr("%dK memory\n", totmem);
    pr("%d cache blocks\n", nbuf);
}

/*
 * Grow the buffer cache to the full budget: the .bss end up to SCRWIN,
 * the scratch window.  Mint headers contiguously off &blist[8] (== _ebss)
 * until they reach SCRWIN, pulling one 4K segment (8 blocks) from
 * segalloc() per group of 8 headers.  The pool blocks themselves live in
 * those unmapped segments, reached through the BUFSEG window: block i
 * has data = BUFWIN + (i&7)*512, xmem = seg.
 *
 * The ceiling is the scratch window (SCRWIN), just below the driver page
 * (OVLBASE): a header past it would be borrowed over by swin()/srel() and
 * mem.s.  highmem is parked at _ebss and may run over the scratch - it
 * never borrows it - so it reaches the driver page, but the pool cannot.
 */
void
expand_bufs()
{
    struct buf *b;
    UINT8 seg;
    UINT8 j;
    UINT16 maxbuf, cap;

    /*
     * Each group of eight blocks takes one segment.  Start with the
     * eight boot blocks, then spend what remains above the user-page
     * reserve.  The ceiling is MAXBUFS either way.
     */
    maxbuf = MAXBUFS;
    if (nsegs > MINUSERSEGS) {
        cap = 8 + (nsegs - MINUSERSEGS) * 8;
        if (cap < maxbuf)
            maxbuf = cap;
    } else
        maxbuf = 8;

    b = blist + 8;
    while ((INT16)b + sizeof(*b) <= (INT16)SCRWIN && nbuf < maxbuf) {
        seg = segalloc();
        /*
         * The inner loop carries the maxbuf test too.  The group is
         * eight headers, so stopping only at the top of the while would
         * overshoot the ceiling by up to seven - and one past it is a
         * counter that has wrapped.  The segment is already in hand at
         * that point, so the last group may leave some of its eight
         * blocks unused; the pool does not have to be a whole segment.
         */
        for (j = 0; j < 8 && nbuf < maxbuf &&
                     (INT16)b + sizeof(*b) <= (INT16)SCRWIN; j++, b++) {
            zero(b, sizeof(*b));
            b->data = (UINT8 *)BUFWIN + j * 512;
            b->xmem = seg;
            nbuf++;
        }
    }
    /*
     * Publish the header count at 0x3eb for kstat.  One byte: exactly
     * 256, the most MAXBUFS allows, reads as zero.  The pool never has
     * fewer than binit's eight, so zero unambiguously means 256.
     */
    nbufs = nbuf;
    btop = b;
    signon();
}

/*
 * vim: tabstop=4 shiftwidth=4 expandtab:
 */
