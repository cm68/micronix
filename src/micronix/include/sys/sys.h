/*
 * sort of a kitchen sink, really
 *
 * include/sys/sys.h
 * Changed: <2021-12-23 14:35:26 curt>
 */

/*
 * parameters
 */
#define NPROC	20
#define NINODE	50
#define NMOUNT	10
#define NFILE	60

/*
 * The device switch tables are two namespaces: a block major and a char
 * major with the same number are unrelated.  Each has its own table and
 * its own major-to-segment map, so a module may be block 5 and another
 * char 5 without either knowing about the other.
 */
#define NBDEV	10
#define NCDEV	13

extern UINT16 bdevseg[NBDEV];	/* block major -> module segment, 0 = none */
extern UINT16 cdevseg[NCDEV];	/* char major -> module segment, 0 = none */

/*
 * Where the low page publishes its sizes (uhdr.s): a byte at each fixed
 * address, in the freed low memory.  nmtab is NMOUNT at boot, nbufs is
 * the buffer cache's header count, and procstride is sizeof(struct
 * proc), so a program reading /dev/mem - kstat, df, ps, init - does not
 * have to be built with any of them.  The convention is the one the
 * pointers at 0x1003 and 0x1005 use.
 */
#define NMTAB_ADDR	0x3ea
#define NBUFS_ADDR	0x3eb
/*
 * Monitor stop hook, the next byte after the sizes above.  When it is
 * nonzero the monitor sends a STOP trap from a user task to the
 * supervisor instead of entering its own debugger; ptrace sets it while
 * it is single-stepping a traced child.  The monitor's map image ends at
 * 0x3ff and the tail is not used after boot.
 */
#define STOPHOOK	0x3ed
#define PROCSIZE_ADDR	0x3ec
#define NOPEN	16
#define NSIG	16
#define MINRUN	2               /* minimum run time before swapout */
#define MAXMEM	0xffff          /* maximum process size */
#define MAXSEG	256             /* max 4K memory segments, not inc. kernel */
#define USERSEG 15              /* u page segment; the buffer window is 14 */
#define BUFSEG  14              /* the buffer-cache window (bwin, uio.c) */
#define BUFWIN  (BUFSEG * 0x1000)   /* ... its page base; the pool tops out at SCRWIN */

/*
 * The scratch window, and the only page left that a driver may hold.
 *
 * It is the page the firmware has always remapped to reach another
 * segment: mem.s's getbyte/putbyte/memrw borrow it and put it back, which
 * is what the superblock's window used to do before the superblock
 * became an ordinary pinned buffer (getsb(), uio.c).  A driver
 * that needs a segment of its own visible *beside* a buffer cannot have
 * BUFSEG for it, because that is where the buffer is, and this is the one
 * other page there is.
 *
 * swin()/srel() (uio.c) hold it the way bhold()/brel() hold the buffer
 * window, and carry the same two rules: never sleep holding one, and call
 * nothing that maps this window while one is held.  Sharing it with mem.s
 * is safe because mem.s holds interrupts off across its own borrow, so no
 * handler can ever see the register half borrowed.
 */
#define SCRSEG  12              /* the scratch window (swin, uio.c) */
#define SCRWIN  (SCRSEG * 0x1000)   /* ... its page base, 0xc000 */

/*
 * Per-process job control state.
 *
 * The shell owns job identity, grouping and policy; the kernel only
 * remembers two switches per process, because only the kernel can act
 * on them: whether the scheduler may run the process, and whether its
 * terminal input is open.  They are indexed by process slot rather
 * than added to struct proc, whose layout is pinned by ps, kstat and
 * the simulator.
 *
 * The same names are the jobctl() operation bits.  JOBSTOP and
 * JOBTTYOUT are also the state bits; JOBCONT and JOBTTYIN clear them.
 */
#define JOBSTOP		01	/* not scheduled */
#define JOBCONT		02	/* schedulable again */
#define JOBTTYOUT	04	/* terminal input closed: reads see eof */
#define JOBTTYIN	010	/* terminal input open again */
#define JOBTRACE	020	/* held by ptrace, not the shell */

extern UINT8 jctl[];

/*
 * Priorities
 */
#define PRIMEM	100
#define PRISWAP 90
#define PRIBIO	90
#define PRINOD	80
#define SIGPRI	80              /* below here, signal can wake a sleeper */
#define PRIPIPE 70              /* rdwri.c */
#define PRITTI	60              /* tty.c */
#define PRITTO	60              /* tty.c */
#define PRIWAIT 55              /* fork.c */
#define PRISYS	50              /* system.c */
#define PRIUSER 40              /* sleep.c, system.c */

/*
 * constants
 */
#define READ	0
#define WRITE	1
#define UPDATE	2
#define ERROR	-1
#define HERTZ	8

/*
 * the 8080 carry flag is used to signal an error in the
 * system call interface.   this is it's bit position in AF.
 */
#define ERRBIT	1

/*
 * vim: tabstop=4 shiftwidth=4 expandtab:
 */
