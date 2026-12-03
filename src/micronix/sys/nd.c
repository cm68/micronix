/*
 * The network disk driver.  sys/nd.c
 *
 * A block device whose strat() proxies block I/O to a network card the
 * way sys/hdca.c proxies it to the HDCA: arm a continuation, issue the
 * command, return; the op-done interrupt resumes the armed phase and the
 * 512 bytes move through the data port.  What a disk driver does that is
 * not here - seek, geometry, headers - is because a disk has moving parts
 * and a label; a network block device has neither, only a flat block
 * number and a card that fetches or stores it.
 *
 * The card serves one request at a time (hwsim/d1/nic.c), so one request
 * runs and the rest queue on the single drive, exactly as the HDCA's
 * requests queue on their drives.
 */

#include <types.h>
#include <sys/sys.h>
#include <sys/buf.h>
#include <sys/con.h>
#include <sys/proc.h>
#include <sys/ioctl.h>
#include <sys/nd.h>
#include <sys/net.h>
#include <sys/ovl.h>
#include <errno.h>
extern void iodone(struct buf *);
extern void sleep(INT16, UINT8);
extern void wakeup(INT16);
extern UINT8 inton(UINT16);
static INT8 exclude();

extern INT16 in(), out();
extern UINT8 inton(UINT16);

struct nd ndinfo[NND];

static INT16 ndmutex;		/* the card, 0 = free */
static void (*ndintr)(struct nd *);	/* the phase the op-done interrupt resumes */
static struct nd *ndintarg;
static void (*ndresume)(struct nd *);	/* the phase taken off the latch to run */
static struct nd *ndresumearg;	/* its argument */
static UINT8 nddead;		/* seconds the request has been in flight */
static UINT8 ndstat;		/* the status that raised the interrupt */

static void release(struct nd *);

/*
 * One byte in and out of the card's data area at the current pointer.
 */

/* prototypes for functions defined below */
int in(int);
int out(int, int);
static void phase00(struct nd *);
static void phase04(struct nd *);
static void phase09(struct nd *);
static void phase11(struct nd *, INT16);
static void phase12(struct nd *);
static UINT8
ndin()
{
	return (in(ND_DATA));
}

static void
ndout(b)
	UINT8 b;
{
	out(ND_DATA, b);
}

/*
 * Point the card at the block number and write it - four bytes, most
 * significant first, the way the HDCA's header is four bytes.
 *
 * The block number is a UINT16 (struct buf's blk), so the top two bytes
 * are always zero.  The two that are not written through a UINT8 cast:
 * that is the shape lower.c's byte-extraction pattern matches (a NARROW
 * over a shift), and it loads the byte straight out of the word instead
 * of emitting a shift (and the `& 0xff` that does not make it a NARROW
 * at all) - which is ~200 bytes of unrolled srl/rr otherwise.
 */
static void
ndblk(blk)
	UINT16 blk;
{
	out(ND_CMD, ND_BLOCK);
	ndout(0);
	ndout(0);
	ndout((UINT8) (blk >> 8));
	ndout((UINT8) blk);
}

/*
 * Move a block between the card and the buffer.  bhold() has mapped the
 * buffer's segment and handed back its data address.
 */
static void
ndrdat(p)
	register UINT8 *p;
{
	register UINT16 n;

	out(ND_CMD, ND_RAMDATA);
	n = 512;
	while (n--)
		*p++ = ndin();
}

static void
ndwdat(p)
	register UINT8 *p;
{
	register UINT16 n;

	out(ND_CMD, ND_RAMDATA);
	n = 512;
	while (n--)
		ndout(*p++);
}

/*
 * Drive arbitration, the HDCA's exclude()/release() without the drive
 * table: the card serves one request at a time, and a request that finds
 * it busy is queued on the single drive.
 */
static INT8
exclude(np)
	struct nd *np;
{
	if (!ndmutex) {
		ndmutex = 1;
		return (0);
	}
	np->n_flags |= NDWAIT;
	np->n_next = np->n_buf;
	return (-1);
}

static void
release(np)
	struct nd *np;
{
	if (np->n_next) {
		np->n_buf = np->n_next;
		np->n_next = 0;
		np->n_flags &= ~NDWAIT;
		wakeup(np);     /* a strategy waiting for the slot */
		phase00(np);
		return;
	}
	ndmutex = 0;
}

/*
 * The strategy entry: a block I/O from the buffer cache.
 */
INT16
ndstrat(b)
	struct buf *b;
{
	struct nd *np;

	if (minor(b->dev) == NET_MINOR) {	/* ioctl only */
		b->flags |= BERROR;
		b->error = ENXIO;
		iodone(b);
		return (0);
	}
	np = &ndinfo[0];		/* one drive */

	/*
	 * One request queued behind the one on the card.  Wait for the
	 * slot rather than overwrite it, and do not touch the request in
	 * flight: phase00() takes n_buf as n_cur when the request starts.
	 * The test and the sleep are inside one di(); release() wakes
	 * this channel when it takes the queue.
	 */
	for (;;) {
		di();
		if (!np->n_next)
			break;
		sleep(np, PRIBIO);
	}
	np->n_buf = b;
	if (exclude(np) < 0) {
		ei();
		return (0);
	}
	phase00(np);
	ei();
	return (0);
}

/*
 * Begin a request: write the block number, issue the read or write, and
 * arm the op-done phase.
 */
static void
phase00(np)
	struct nd *np;
{
	struct buf *b;
	UINT8 *p;

	np->n_cur = np->n_buf;
	b = np->n_cur;
	np->n_flags &= ~NDERROR;
	nddead = 0;
	ndblk(b->blk);
	di();
	if (b->flags & BREAD) {
		out(ND_CMD, ND_READ);
		ndintr = phase04;
	} else {
		p = bhold(b);
		ndwdat(p);
		brel();
		out(ND_CMD, ND_WRITE);
		ndintr = phase09;
	}
	ndintarg = np;
	ei();
}

/*
 * The op-done continuation for a read: pull the block into the buffer
 * and finish the request.
 */
static void
phase04(np)
	struct nd *np;
{
	UINT8 *p;

	if (ndstat & ND_ERROR) {
		phase11(np, EIO);
		return;
	}
	p = bhold(np->n_cur);
	ndrdat(p);
	brel();
	np->n_stat = 0;
	phase12(np);
}

/*
 * The op-done continuation for a write: the block is stored.
 */
static void
phase09(np)
	struct nd *np;
{
	if (ndstat & ND_ERROR)
		phase11(np, EIO);
	else {
		np->n_stat = 0;
		phase12(np);
	}
}

/*
 * The request failed: mark the buffer and finish it.
 */
static void
phase11(np, err)
	struct nd *np;
	INT16 err;
{
	np->n_flags |= NDERROR;
	np->n_stat = err;
	if (np->n_cur && !np->n_cmd) {
		np->n_cur->flags |= BERROR;
		np->n_cur->error = err;
	}
	phase12(np);
}

/*
 * The request finished: iodone, then start the next queued request.
 */
static void
phase12(np)
	struct nd *np;
{
	if (np->n_cmd)
		np->n_cmd = 0;
	else
		iodone(np->n_cur);
	np->n_buf = 0;
	np->n_cur = 0;
	release(np);
	wakeup(np);         /* a close waiting for the drive to drain */
}

/*
 * The watchdog.  A request whose op-done was never processed - because
 * the line is masked, or because the card has stopped answering - sits
 * here past NDDEADLINE seconds and is failed with ENXIO, the only way it
 * ever ends.  The probe reads a drive's label before the drive is opened,
 * so this is what turns that silence into a skip.
 */
INT16
ndtick()
{
	struct nd *np;

	if (!ndmutex)
		return (0);
	if (++nddead <= NDDEADLINE)
		return (0);
	di();
	ndintr = 0;
	ndintarg = 0;
	out(ND_CMD, ND_ACK);        /* dismiss the card's latched cause */
	ei();
	np = &ndinfo[0];
	if (np->n_cur)
		phase11(np, ENXIO);
	return (0);
}

/*
 * The interrupt handler.  The line is level-asserted, so it is
 * acknowledged before the armed phase runs: the status is latched in
 * ndstat for the phase's error check, and ND_ACK drops op-done and the
 * line.  The ack has to come first because the phase may start the next
 * queued request, whose own op-done must not be cleared by this one's.
 */
INT16
ndint()
{
	ndstat = in(ND_STATUS);
	if (!(ndstat & ND_OPDONE))
		return (0);
	out(ND_CMD, ND_ACK);
	if (ndintr) {
		/*
		 * Take the phase off the latch before running it, as
		 * disk2int() does: the phase may start the next queued
		 * request and arm its continuation, and clearing after
		 * the call would throw that arming away.
		 */
		ndresume = ndintr;
		ndresumearg = ndintarg;
		ndintr = 0;
		ndintarg = 0;
		(*ndresume) (ndresumearg);
	}
	return (0);
}

/*
 * Open the drive.  There is no label to read and no geometry to learn.
 */
INT16
ndopen(dev, mode)
	UINT16 dev, mode;
{
	return (0);
}

/*
 * Close the drive: wait for any I/O to drain.
 */
INT16
ndclose(dev)
	UINT16 dev;
{
	struct nd *np;

	np = &ndinfo[0];
	/*
	 * Wait for the drive to drain.  The test and the sleep are inside
	 * one di(), and phase12() and release() wake this channel as the
	 * queue moves, so a completion cannot slip between them.
	 */
	for (;;) {
		di();
		if (!np->n_cur && !np->n_buf && !np->n_next)
			break;
		sleep(np, PRIBIO);
	}
	ei();
	return (0);
}

/*
 * The ND has no command block: it is a flat block device, and every
 * control operation a disk needs - format, seek, geometry - is
 * meaningless here.  The card's socket face is a character device of its
 * own (char major 6, sys/net.c) and does not come through this vector.
 */
INT16
ndcioctl(dev, cmd, r, b)
	UINT16 dev, cmd;
	struct cdb *r;
	struct buf *b;
{
	u.error = ENOTTY;
	return (-1);
}

struct biovec ndbvec = { &ndopen, &ndclose, &ndstrat, &ndcioctl };

/*
 * The probe: make the card raise its interrupt so the attach loop
 * (sys/probe_init.c) can discover which line it is on.
 *
 * ND_ACK is the clear: it drops op-done, error and the line, so the
 * CLEAR the attach loop runs before the tickle - and again after its
 * EOI - leaves the line quiet.  The tickle is an
 * ND_READ of block 0: the card completes it, raises the line, and the
 * done bit is left standing for pic_irr() to see.  Nothing consumes the
 * data; the CLEAR that follows drops the done bit and the line.  The
 * wait is bounded because the card may not be in the machine at all,
 * and that is the answer the attach loop wants.
 */
#define PROBEWAIT	10000

INT16
ndprobe(mode)
	INT16 mode;
{
	register INT16 n;

	if (mode == PROBE_CLEAR) {
		out(ND_CMD, ND_ACK);
		return (0);
	}
	ndblk(0);
	out(ND_CMD, ND_READ);
	for (n = 0; n < PROBEWAIT; n++)
		if (in(ND_STATUS) & ND_OPDONE)
			break;
	return (0);
}

/*
 * vim: tabstop=4 shiftwidth=4 expandtab:
 */
