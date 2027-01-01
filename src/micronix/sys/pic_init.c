/*
 * The generic 8259 interrupt controller, init half.
 *
 * sys/pic_init.c
 *
 * pic_init brings the 8259s up and fills the resident line table;
 * intoff and pic_irr serve the boot attach loop.  None runs after boot,
 * so this whole file folds into highmem.o and is reclaimed as buffer
 * headers.  The resident half (pic_eoi, inton) is in sys/pic.c.
 *
 * The board is discovered, not assumed: the master is brought up, the
 * slave is programmed and then probed to see whether it answered, and the
 * line table is filled from what is there.  The master's board type is
 * read from the Wunderbus DIP switch (a MultIO does not implement it),
 * which decides whether the slave can CAS-vector or must be polled.
 * (The SS1 probe joins ahead of this.)
 */
#include <types.h>
#include <sys/pic.h>
#include <sys/pic8259.h>
#include <sys/tty.h>
extern UINT8 intoff(UINT16);
extern UINT8 pic_init(void);

extern INT16 in(), out();
extern INT16 di(), ei();

/*
 * The vector stubs the tables jump to.  There is no source table and no
 * copy: the vector setting code writes the four bytes of each entry at
 * its home in low memory, where the 8259 will fetch it.
 */
extern INT16 int0(), int1(), int2(), int3(), int4(), int5(), int6(), int7();
extern INT16 sint0(), sint1(), sint2();
extern INT16 ovlint2(), ovlint3(), ovlint4();
extern INT16 ovlint5w(), ovlint6w(), ovlint7w();
extern INT16 ss1_clkint(), ss1_txint(), ss1_rxint();
extern INT16 ss1_casint(), ss1_sp2int(), ss1_sp3int(), ss1_sp4int();
extern INT16 ss1_sp5int();

/* the slave 8259's vector table (slavevec.s) */
extern UINT8 slave_vectors[];

/*
 * Write one vector entry: jp <fn>, padded to the 8259's four bytes.
 */

/* prototypes for functions defined below */
static
int in(int);
int out(int, int);
void
vecset(v, fn)
    UINT16 v;
    INT16 (*fn) ();
{
    register UINT8 *p;

    p = (UINT8 *) v;
    *p++ = 0xC3;
    *p++ = (UINT8) ((UINT16) fn);
    *p++ = (UINT8) ((UINT16) fn >> 8);
    *p++ = 0;
}

/*
 * The Wunderbus/MultIO master: IR0..IR7 are the eight resident stubs.
 */
static
void
master_vectors()
{
    vecset(0x200, int0);
    vecset(0x204, int1);
    vecset(0x208, int2);
    vecset(0x20c, int3);
    vecset(0x210, int4);
    vecset(0x214, int5);
    vecset(0x218, int6);
    vecset(0x21c, int7);
}

/*
 * The SS1 master: IR0/IR1 are the master stubs, IR2..IR4 the slave's
 * cascade stubs, IR5/IR6 the resident overlay lines, IR7 the cascade
 * itself (the slave vectors itself).
 */
static
void
ss1_mvec()
{
    vecset(0x200, int0);
    vecset(0x204, int1);
    vecset(0x208, sint0);
    vecset(0x20c, sint1);
    vecset(0x210, sint2);
    vecset(0x214, ovlint5w);
    vecset(0x218, ovlint6w);
    vecset(0x21c, ss1_casint);
}

/*
 * The SS1 slave: IR0 is VI7, IR1 the 8253 heartbeat, IR6/IR7 the 2651,
 * and the FPU lines are spurious.
 */
static
void
ss1_svec()
{
    vecset(0x220, ovlint7w);
    vecset(0x224, ss1_clkint);
    vecset(0x228, ss1_sp2int);
    vecset(0x22c, ss1_sp3int);
    vecset(0x230, ss1_sp4int);
    vecset(0x234, ss1_sp5int);
    vecset(0x238, ss1_txint);
    vecset(0x23c, ss1_rxint);
}

/* the two clock boards' entry points (ss1_clock*.c, upd1990*.c) */
extern INT16 ss1_clockinit(void), ss1_rtcinit(), ss1_rtcwrite();
extern INT16 upd_clockinit(void), upd_rtcinit(), upd_rtcwrite();

/* the two console boards' entry points (ss1_uart.c, mio.s/inits.s) */
extern INT16 ss1_putc(struct tty *, INT16);
extern INT16 ss1_uart_init();
extern INT16 ss1_start(struct tty *), ss1_stop(), ss1_set();
extern INT16 ace_putc(), ace_start(), ace_stop(), ace_set(), ace_minit();

/* the CompuPro SS1's two CAS-cascaded 8259s */
#define SS1MPIC0 0x70
#define SS1MPIC1 0x71
#define SS1SPIC0 0x72
#define SS1SPIC1 0x73

/* the Wunderbus master and the polled MultIO slave */
#define MBASE    0x48
#define MSELECT  (MBASE + 7)
#define PIC0     (MBASE + 4)
#define PIC1     (MBASE + 5)

#define SBASE    0x40
#define SSELECT  (SBASE + 7)
#define SPIC0    (SBASE + 4)
#define SPIC1    (SBASE + 5)

#define PENABLE   0x28
#define SPICONLY  0x08
#define CASCADE_IR 2           /* the slave yanks on VI2, the master's IR2 */

/*
 * Point the group select at this PIC, where there is one.
 */
static
void
picselect(p)
    struct pic8259 *p;
{
    if (p->sel)
        out(p->sel, p->selval);
}

/*
 * Did the 8259 at p answer?  Its ICWs are already programmed, so OCW1 is
 * the IMR: write two values and read them back.  A missing PIC reads open
 * bus - the same value whatever is written - so both have to round-trip.
 */
static
INT16
picprobe(p)
    struct pic8259 *p;
{
    UINT8 a, b;

    picselect(p);
    out(p->icw1, 0x00);
    a = in(p->icw1);
    out(p->icw1, 0xff);
    b = in(p->icw1);
    out(p->icw1, 0xff);         /* leave it masked */
    return (a == 0x00 && b == 0xff);
}

/*
 * Bring the board up and fill the resident table.  The master is level
 * triggered, 4-byte vectors, and its vector table is moved to a boundary
 * and named in the ICWs.  A Wunderbus I/O master answers its DIP switch
 * at group 0's second register; a MultIO reads open bus there.  Only a
 * MultIO master has the cascade hardware, so only there is the slave
 * programmed CAS-vectored; a slave under a Wunderbus master is polled.
 * The clock (IR7) and, with a slave, the cascade (IR2) are left unmasked;
 * the attach loop opens the VI lines.
 */
UINT8
pic_init()
{
    register INT16 base;
    UINT8 i;
    INT16 cascade_ok;

    /*
     * The SS1 first: two CAS-cascaded 8259s on the CPU board.  Program
     * them and probe the master; a card that is not there takes the
     * writes harmlessly and never reads them back.
     */
    pics[0].icw0 = SS1MPIC0;
    pics[0].icw1 = SS1MPIC1;
    pics[0].sel = 0;
    pics[0].selval = 0;
    pics[0].cascade_ir = 0xff;
    pics[0].polled = 0;
    pics[1].icw0 = SS1SPIC0;
    pics[1].icw1 = SS1SPIC1;
    pics[1].sel = 0;
    pics[1].selval = 0;
    pics[1].cascade_ir = 7;
    pics[1].polled = 0;

    /* the slave first, so it is not signalling when the master arms */
    base = 0x220;
    out(SS1SPIC0, 0x1d | (base & 0xe0));   /* ICW1: cascade, level, ICW4 */
    out(SS1SPIC1, (base >> 8) & 0xff);     /* ICW2: vector base high byte */
    out(SS1SPIC1, 7);                      /* ICW3: slave id = master IR7 */
    out(SS1SPIC1, 0x08);                   /* ICW4: buffered slave */
    out(SS1SPIC1, 0xff);                   /* OCW1: mask everything */
    base = 0x200;
    out(SS1MPIC0, 0x1d | (base & 0xe0));   /* ICW1: cascade, level, ICW4 */
    out(SS1MPIC1, (base >> 8) & 0xff);     /* ICW2: vector base high byte */
    out(SS1MPIC1, 0x80);                   /* ICW3: the cascade is IR7 */
    out(SS1MPIC1, 0x0c);                   /* ICW4: buffered master */
    out(SS1MPIC1, 0xff);                   /* OCW1: mask everything */

    if (picprobe(&pics[0])) {
        /* the SS1 answered: eight lines */
        npics = 2;
        nlines = 8;
        for (i = 0; i < 7; i++) {       /* VI0-6, the master's IR0-6 */
            linepic[i] = 0;
            lineir[i] = i;
        }
        linepic[7] = 1;                 /* VI7, the slave's IR0 */
        lineir[7] = 0;
        clockinit = ss1_clockinit;
        rtcinit = ss1_rtcinit;
        rtcwrite = ss1_rtcwrite;
        console_minit = ss1_uart_init;
        console_minor = TTY_SS1;        /* /dev/console is the 2651 */
        ss1_svec();                     /* the vectors, only if it answered */
        ss1_mvec();
        out(SS1MPIC1, 0x7f);            /* mask IR0-6, open IR7 (the cascade) */
        out(SS1SPIC1, 0x7d);            /* open the timer (IR1) and RxRDY
                                         * (IR7); VI7 is the attach loop's.
                                         * TxRDY (IR6) stays closed until the
                                         * console tty exists (ss1_uart.c) -
                                         * the monitor leaves the 2651
                                         * transmitter on, so it is already
                                         * asking */
        return (0);
    }

    /*
     * The master's board type.  A Wunderbus I/O board answers a DIP
     * switch at group 0's second register (0x49); a MultIO does not
     * implement it and reads open bus.  That decides whether the master
     * has cascade hardware: a MultIO master lets its slave CAS-vector
     * on INTA, while a Wunderbus master cannot and the slave must be
     * polled.
     */
    out(MSELECT, 0);                    /* group 0: the control group */
    cascade_ok = (in(MBASE + 1) == 0xff);

    /* no SS1: the Wunderbus/MultIO master, then the (optional) slave */
    pics[0].icw0 = PIC0;
    pics[0].icw1 = PIC1;
    pics[0].sel = MSELECT;
    pics[0].selval = PENABLE;
    pics[0].cascade_ir = 0xff;
    pics[0].polled = 0;
    pics[1].icw0 = SPIC0;
    pics[1].icw1 = SPIC1;
    pics[1].sel = SSELECT;
    pics[1].selval = SPICONLY;
    pics[1].cascade_ir = CASCADE_IR;
    pics[1].polled = 1;

    /* the master */
    master_vectors();
    base = 0x200;
    out(MSELECT, PENABLE);
    if (cascade_ok) {
        out(PIC0, 0x1d | (base & 0xe0)); /* ICW1: level, 4-byte, cascade, ICW4 */
        out(PIC1, (base >> 8) & 0xff);   /* ICW2: vector base high byte */
        out(PIC1, 1 << CASCADE_IR);      /* ICW3: the slave id is IR2 */
        out(PIC1, 0x0c);                 /* ICW4 */
    } else {
        out(PIC0, 0x1f | (base & 0xe0)); /* ICW1: level, 4-byte, single, ICW4 */
        out(PIC1, (base >> 8) & 0xff);   /* ICW2: vector base high byte */
        out(PIC1, 0x0c);                 /* ICW4 */
    }
    out(PIC1, 0xff);                    /* OCW1: mask everything */

    /*
     * Program the slave, then probe it - a card that is not there takes
     * the writes harmlessly and never reads them back.  A cascaded slave
     * gets its own vector table: the u-page table is copied to its
     * 32-byte boundary and named in ICW2, so a CAS acknowledge fetches
     * its stub.  A polled slave gets no vector; the master's IR2 stub
     * polls it instead.
     */
    if (cascade_ok) {
        INT16 saddr = (INT16) slave_vectors;
        INT16 sbase = saddr & ~0x1f;
        UINT8 *bp = (UINT8 *) sbase;
        UINT8 *src = slave_vectors;
        INT16 k;

        for (k = 0; k < 12; k++)
            bp[k] = src[k];
        out(SSELECT, SPICONLY);
        out(SPIC0, 0x1d | (sbase & 0xe0)); /* ICW1: cascade, VECL */
        out(SPIC1, (sbase >> 8) & 0xff);   /* ICW2: the table's base */
    } else {
        out(SSELECT, SPICONLY);
        out(SPIC0, 0x1d);                   /* ICW1: cascade, no vector */
        out(SPIC1, 0x00);                   /* ICW2: no vector, polled */
    }
    out(SPIC1, CASCADE_IR);             /* ICW3: slave id = the master's IR2 */
    out(SPIC1, 0x00);                   /* ICW4 */
    out(SPIC1, 0xff);                   /* OCW1: mask everything */

    if (picprobe(&pics[1])) {
        /* the slave answered: five lines, VI2 is the cascade */
        npics = 2;
        nlines = 5;
        for (i = 0; i < 2; i++) {       /* VI0-1, the master's IR0-1 */
            linepic[i] = 0;
            lineir[i] = i;
        }
        for (i = 0; i < 3; i++) {       /* VI3-5, the slave's IR0-2 */
            linepic[2 + i] = 1;
            lineir[2 + i] = i;
        }
        pics[1].polled = cascade_ok ? 0 : 1;
        out(MSELECT, PENABLE);
        out(PIC1, 0x03);                /* mask IR0-1, open IR2 (cascade) + IR3-7 */
    } else {
        /* no slave: three lines, and IR2 is an ordinary line */
        npics = 1;
        nlines = 3;
        for (i = 0; i < 3; i++) {       /* VI0-2, the master's IR0-2 */
            linepic[i] = 0;
            lineir[i] = i;
        }
        vecset(0x208, sint0);           /* line 2 via intrupt, not cascade */
        out(MSELECT, PENABLE);
        out(PIC1, 0x07);                /* mask IR0-2, open IR3-7 */
    }

    clockinit = upd_clockinit;
    rtcinit = upd_rtcinit;
    rtcwrite = upd_rtcwrite;
    console_putc = ace_putc;
    console_start = ace_start;
    console_stop = ace_stop;
    console_set = ace_set;
    console_minit = ace_minit;
    console_minor = TTY_ACE0;           /* /dev/console is the first ACE */
    return (0);
}

/*
 * Mask line a.
 */
UINT8
intoff(a)
    UINT16 a;
{
    struct pic8259 *p;
    UINT8 m;

    p = &pics[linepic[a]];
    di();
    picselect(p);
    m = in(p->icw1) | (1 << (lineir[a] & 7));
    out(p->icw1, m);
    ei();
    return (0);
}

/*
 * Which lines are pending, as a bit mask.  Read each PIC's IRR and fold
 * each line's bit in.  The output bit walks with a variable rather than
 * (1 << l), which c1 would emit nothing for.
 */
INT16
pic_irr()
{
    register UINT8 i, l;
    register INT16 mask, irr, bit;

    mask = 0;
    for (i = 0; i < npics; i++) {
        picselect(&pics[i]);
        out(pics[i].icw0, 0x0a);        /* OCW3: read the IRR */
        irr = in(pics[i].icw0);
        bit = 1;
        for (l = 0; l < nlines; l++) {
            if (linepic[l] == i) {
                if (irr & 1)
                    mask |= bit;
                irr >>= 1;
            }
            bit <<= 1;
        }
    }
    return (mask);
}

/*
 * vim: tabstop=4 shiftwidth=4 expandtab:
 */
