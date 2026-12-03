/*
 * the hdca is the port-mapped, non-dma hard drive controller
 * used in the M10, M20 and M26
 * 512 byte sectors are inherent in the controller
 */

#include "sim.h"
#include "config.h"
#include "hwsim.h"
#include "vimap.h"
#include "util.h"
#include "imd.h"
#include <unistd.h>
#include <strings.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>

static int hdca_vi_line = -1;   /* the VI line, from the -w wiring; -1 = not wired */

byte int_state;

#define INT_A   0x01    // driven by PSR_OPDONE and reset by new command
#define INT_B   0x02    // driven by R1_SDONE and reset by input from intclr

/*
 * drive geometry
 * we don't really use this, it's just for show.
 * the emulation uses files that are 244 tracks of 8 head of 32 sectors.
 * if we have an m20, we can't read it as an m26, etc.
 */
struct drivetype {
    char *name;
    int tracks;
    int heads;
    int secpertrack;
    int sectors;
} drives[] = {
    { "M26", 202, 8, 32, 51712 },
    { "M20", 244, 8, 21, 40992 },
    { "M10", 244, 4, 21, 20496 }
};

#ifndef NODEBUG
extern int trace_bio;
int trace_hdca;
#endif

/*
 * Fault injection.  The monitor's 'f' command (registered below, debug
 * builds only) arms one of these; the next seek or sector op then never
 * raises its completion interrupt, which is what a wedged drive looks
 * like.  sys/hdca.c's watchdog notices after HDDEADLINE seconds and
 * fails the request with EIO.  One-shot: each is consumed the moment it
 * takes effect, so the request after the failed one goes through clean.
 */
int hdca_fail_seek;     /* arm: the next seek never completes */
int hdca_fail_op;       /* arm: the next read/write never completes */

/*
 * The scripted form of the same thing: HDCA_FAIL_SEEK_AT / HDCA_FAIL_OP_AT
 * name the seek or op to fail (1-based), for a test that boots the fault
 * in rather than driving the monitor.  -1 means not armed.
 */
static int hdca_fail_seek_at = -1;
static int hdca_fail_op_at = -1;

#define SPT     32      // like an m26
#define HEADS   8       // like m26 and m20    
#define TRACKS  244     // like M10 and M20
#define SECLEN  512     // fixed sector size

#define secoff(s, h, t) \
    (512 * (((((t) * HEADS) + (h)) * SPT) + (s)))

#define DRIVES  4

static void *handle[DRIVES];       // file descriptor for data file
static int track[DRIVES];       // head location
static int stepping[DRIVES];    // are in middle of step

/*
 * the hdca has 1k of ram, 512 for data, and 512 for headers
 * there's a ram pointer that increments, etc.
 * for some silly reason, read data fills at +2 and the ram pointer
 * wraps around at 512. I think it has to do with the checksum timing.
 * wierdly, too, after a read, the pointer is reset to 0. this has
 * the effect of subsequent reads from the buffer getting the last 2
 * bytes read from disk.
 */
byte buffer[1024];
int ramptr;
int rampage;
#define SECTOR  0
#define HEADER  512

/*
 * port numbers and functions
 */
/*
 * Where the board is strapped.  The port constants below are offsets from
 * it, so moving the card moves its whole register set - which is the only
 * way this card is addressed.
 */
#define HDCA_BASE       0x50
static int hdca_base = HDCA_BASE;

#define	HDCA_CONTROL 	0x00        // write control
#define	HDCA_CMD        0x01        // write command
#define	HDCA_FUNC       0x02        // write selects/step
#define HDCA_DATA       0x03        // write data

#define	HDCA_PSR     	0x00        // primary status
#define	HDCA_SSR     	0x01        // secondary status
#define	HDCA_INT     	0x02        // interrupt clear

// 0x50 - HDCA control port
#define CONT_FRENBL     0x01        // enable drive select and function register
#define CONT_RUN        0x02        // controller run enable
#define CONT_DSKCLK     0x04        // use drive clock
#define CONT_WPROT      0x08        // enable disk writes
static byte control;

// 0x50 - primary status register
#define PSR_NTRK0       0x01        // 0 if track 0
#define PSR_OPDONE      0x02        // op done
#define PSR_COMPLT      0x04        // all seeks complete
#define PSR_TIMOUT      0x08        // time out
#define PSR_NFAULT      0x10        // not fault
#define PSR_NREADY      0x20        // not ready
#define PSR_ILEVEL      0x40        // index toggle
#define PSR_HALT        0x80        // not busy
static byte psr;

// 0x51 - HDCA command register
#define W1_RAMDATA  0       // reset ram pointer to data
#define W1_READSEC  1       // read a sector
#define W1_READHDR  3       // read a sector header
#define W1_WRITESEC 5       // write a sector
#define W1_WRITEHDR 7       // write a sector header
#define W1_RAMHDR   8       // reset ram pointer to header
static byte cmd;

// 0x51 - secondary status register
#define R1_REV      0xc0    // board revision
#define R1_DATACRC  0x02    // data crc error
#define R1_SDONE    0x01    // seek done 
static byte ssr;

// 0x52 HDCA function register
#define FUNC_DRV0   0x01    // drive select 0
#define FUNC_DRV1   0x02    // drive select 1
#define FUNC_STEP   0x04    // step
#define FUNC_DIR    0x08    // direction
#define FUNC_HEAD0  0x10    // head select 0
#define FUNC_HEAD1  0x20    // head select 1
#define FUNC_HEAD2  0x40    // head select 2
#define FUNC_HEAD3  0x80    // head select 3
#define FUNC_DRIVE      0x03
#define FUNC_HEAD       0xf0
static byte func;
static int hdca_hdr_sector = 1; /* the sector the next READHDR reports */

/*
 * set the interrupt line accordingly
 */
void
check_interrupt()
{
	trace(trace_hdca, "hdca: check_interrupt\n");
    set_vi(hdca_vi_line, 0, int_state ? 1 : 0);
}

/*
 * we need to make index toggle intelligently.
 * ok, we toggle every read of the status register after a seek until the first write header.
 * then we stop toggling until after we see a write header of sector 1.
 */
#define INDEXTOGGLE     20

int indextoggle = 1;

/*
 * A drive that is not there has no index pulse.  The index bit belongs
 * to the drive the controller is pointing at, not to the controller, so
 * it stays still for an unprovisioned unit instead of making the unit
 * look present to a probe.
 */
static int
drive_there(int id)
{
    char drivename[20];

    sprintf(drivename, "hdca-%d", id);
    return drive_present(drivename);
}

char *psr_b[] = { "ntrk0", "opdone", "complt", "timout", "nfault", "nready", "ilevel", "halt" };
static byte
rd_hdca_psr(portaddr p)
{
    if (indextoggle && drive_there(func & FUNC_DRIVE)) {
        // toggle index
        psr ^= PSR_ILEVEL;
    }
    trace(trace_hdca, "hdca: input primary status %x %s\n", psr, bitdef(psr, psr_b));
    return psr;
}

static char *control_b[] = { "frenbl", "run", "dskclk", "wprot", 0, 0, 0, 0 };
static void
wr_hdca_control(portaddr p, byte v)
{
    trace(trace_hdca, "hdca: control -> 0x%x %s\n", v, bitdef(v, control_b));
    if (!(psr & PSR_NFAULT) && (v & CONT_WPROT) && !(control & CONT_WPROT)) {
        psr |= PSR_NFAULT;
    }
    control = v;
}

/*
 * returns 0 if the drive is there, -1 if it is not.  A unit with no
 * image behind it must fail the command: imd_load answers null when
 * the image is locked against us or cannot be opened, and every use of
 * handle[drv] below would then be a null dereference.
 */
static int
select_drive(int id)
{
    char drivename[20];

    if (handle[id]) {
    	return 0;
    }
    sprintf(drivename, "hdca-%d", id);
    handle[id] = imd_load(drive_resolve(drivename), id, IMD_INPLACE);
    if (!handle[id]) {
        printf("hdca: no drive %s, command refused\n", drivename);
        return -1;
    }
    return 0;
}

/*
 * A track's sector headers are written one WRITEHDR at a time (the
 * driver's polled format), so they collect here and become the track's
 * imd_setfmt when the head moves on or a read or write takes over.
 */
static int fmt_active;
static int fmt_head, fmt_track, fmt_nsec;

static void
fmt_finish(int drv)
{
    if (fmt_active) {
        imd_setfmt(handle[drv], fmt_track, fmt_head, 1, fmt_nsec, 512, 1, 0);
        fmt_active = 0;
        fmt_nsec = 0;           /* the next track counts its own headers */
    }
}

/*
 * this is where we do actual disk read/writes to/from
 */
char iobuf[512];

static void
wr_hdca_cmd(portaddr p, byte v)
{
    int drv = func & FUNC_DRIVE;
    int head = buffer[HEADER+0];
    int htrk = buffer[HEADER+1];
    int sector = buffer[HEADER+2];
    int key = buffer[HEADER+3];
    int ret;

    /*
     * The operation is refused rather than run against a null handle.
     * Nothing is completed, so the guest sees the command that never
     * finished, which is what a missing unit looks like.
     */
    if (select_drive(drv) < 0) {
        return;
    }

    psr &= ~PSR_OPDONE;

    /*
     * A read or write is the phase after a seek: the driver has either
     * finished the seek or given up on it and gone to its watchdog, so a
     * sticky seek fault ends here.
     */
    if (v == W1_READSEC || v == W1_WRITESEC)
        hdca_fail_seek = 0;

    switch (v) {
    case 0: 
        trace(trace_hdca, "hdca cmd: set ram pointer to sector\n");
        rampage = SECTOR;
        ramptr = 0;
        break;
    case 8: 
        trace(trace_hdca, "hdca cmd: set ram pointer to header\n");
        rampage = HEADER;
        ramptr = 0;
        break;
    case 1:
        trace(trace_hdca, "hdca cmd: read sector with header bytes: %d %d %d %d\n",
            htrk, head, sector, key);
        fmt_finish(drv);
        ret = imd_read(handle[drv], htrk, head, sector, iobuf);
        if (ret != SECLEN) {
        	l("read fail drv: %d c: %d h: %d s: %d ret: %d\n",
                drv, htrk, head, sector, ret);
                /*
                 * A failed read must not hand back the last sector this
                 * buffer carried.  An unprovisioned unit that was opened
                 * as a blank image would otherwise answer unit 0's label,
                 * and the kernel would report a drive that is not there.
                 */
                bzero(iobuf, SECLEN);
        }
        bcopy(&iobuf[0], &buffer[2], 510);
        bcopy(&iobuf[510], &buffer[0], 2);
#ifndef NODEBUG
        if (traceflags & trace_bio) {
            hexdump(iobuf, 512);
        }
#endif
        psr |= PSR_OPDONE;
        psr &= ~PSR_HALT;
        rampage = SECTOR;
        ramptr = 0;             // points at the last 2 bytes of the sector!
        break;
    case 3:
        trace(trace_hdca, "hdca cmd: read header\n");
        /*
         * A header read deposits the header under the head into the header
         * RAM area.  A formatted track answers its head, the arm's track
         * and a sector advancing around it; an unformatted one answers
         * 0xff, so a probe sees the edge of what is there.
         */
        {
            int nsec, secsize, hsel;

            hsel = ((func & FUNC_HEAD) >> 4) ^ 0xf;
            imd_trkinfo(handle[drv], track[drv], hsel, &nsec, &secsize);
            if (nsec) {
                buffer[HEADER + 0] = hsel;
                buffer[HEADER + 1] = track[drv];
                buffer[HEADER + 2] = hdca_hdr_sector;
                hdca_hdr_sector = (hdca_hdr_sector % nsec) + 1;
                buffer[HEADER + 3] = 0;
            } else {
                buffer[HEADER + 0] = 0xff;
                buffer[HEADER + 1] = 0xff;
                buffer[HEADER + 2] = 0;
                buffer[HEADER + 3] = 0;
            }
        }
        psr |= PSR_OPDONE;
        psr &= ~PSR_HALT;
        break;
    case 5:
        trace(trace_hdca, "hdca cmd: write sector with header bytes: %d %d %d %d\n",
            htrk, head, sector, key);
        fmt_finish(drv);
        ret = imd_write(handle[drv], htrk, head, sector, buffer);
        if (ret != SECLEN) {
        	l("write fail drv: %d c: %d h: %d s: %d ret: %d\n",
                drv, htrk, head, sector, ret);
        }
#ifndef NODEBUG
        if (traceflags & trace_bio) hexdump(buffer, 512);
#endif
        psr |= PSR_OPDONE;
        psr &= ~PSR_HALT;
        break;
    case 7:
        trace(trace_hdca, "hdca cmd: write header bytes: %d %d %d %d\n",
            htrk, head, sector, key);
        /*
         * One sector header of a track's format.  The headers collect
         * until the head moves on, then the track is laid down whole.
         */
        if (fmt_active && (htrk != fmt_track || head != fmt_head)) {
            fmt_finish(drv);
        }
        fmt_head = head;
        fmt_track = htrk;
        fmt_nsec++;
        fmt_active = 1;
        if (sector == 1) {
            indextoggle = 1;
        } else {
            indextoggle = 0;
        }
        psr |= PSR_OPDONE;
        break;
    default:
        l("hdca cmd: unknown command\n");
        break;
    }
    if (hdca_fail_op_at > 0 && (psr & PSR_OPDONE) && --hdca_fail_op_at == 0)
        hdca_fail_op = 1;
    if (hdca_fail_op && (psr & PSR_OPDONE)) {
        // the sector was read or written, but op-done never comes
        hdca_fail_op = 0;
        psr &= ~PSR_OPDONE;
    }
    if (psr & PSR_OPDONE) {
        int_state |= INT_A;
    } else {
        int_state &= ~INT_A;
    }
    check_interrupt();
    trace(trace_hdca, "hdca: cmd -> 0x%x\n", v);
}

static char *func_b[] = { "drv0", "drv1", "step", "dir", "hd0", "hd1", "hd2", "hd3" };
static void
wr_hdca_func(portaddr p, byte v)
{
    byte dir_lower;
    byte head;
    byte drive;
    byte step;
    int i;
    int stepped = 0;

    trace(trace_hdca, "hdca: func -> 0x%x %s\n", v, bitdef(v, func_b));
    dir_lower = v & FUNC_DIR ? 1 : 0;
    head = ((v & FUNC_HEAD) >> 4) ^ 0xf;
    drive = (v & FUNC_DRIVE);
    step = (v & FUNC_STEP) ? 1 : 0;
    trace(trace_hdca, "\tdrive: %d head: %d step %s %d\n",
        drive, head, dir_lower ? "lower" : "higher", step);
    if (stepping[drive] && step) {  // did the step line rise
        if (dir_lower) {
            if (track[drive] > 0)
                track[drive]--;
        } else {
            if (track[drive] < TRACKS - 1)
                track[drive]++;
        }
        trace(trace_hdca, "step drive %d to track %d\n", drive, track[drive]);
        indextoggle = 1;
        stepped = 1;
    }

    if (!step) {                    // the step line fell
        stepping[drive] = 1;
        psr &= ~PSR_COMPLT;
    } else {
    	stepping[drive] = 0;
    }
    for (i = 0; i < DRIVES; i++) {  // if any drives are seeking, clear PSR_COMPLT
        if (stepping[i]) break;
    }
    if (i == DRIVES) {              // if all drives done, and we stepped, raise interrupt maybe
        psr |= PSR_COMPLT;
        if (stepped) {
            if (hdca_fail_seek_at > 0 && --hdca_fail_seek_at == 0)
                hdca_fail_seek = 1;
            if (hdca_fail_seek) {
                // the arm moves, but the seek never reports done.  SDONE
                // is cleared (not set) so the seek that carried this step
                // ends with no seek-done interrupt.
                ssr &= ~R1_SDONE;
                int_state &= ~INT_B;
            } else {
                ssr |= R1_SDONE;
                int_state |= INT_B;
            }
            check_interrupt();
        }
    } else {
        psr &= ~PSR_COMPLT;
    }

    psr &= ~PSR_NTRK0;
    if (track[drive] != 0) {
        psr |= PSR_NTRK0;
    }
    func = v;
}

static void
wr_hdca_data(portaddr p, byte v)
{
    // printf("hdca: data (%d) -> 0x%x\n", ramptr, v);
    buffer[rampage + ramptr] = v;
    ramptr = (ramptr + 1) & 0x1ff;
}

static byte
rd_hdca_data(portaddr p)
{
    byte v = buffer[ramptr];
    // printf("hdca: input data (%d) %d\n", ramptr, v);
    ramptr = (ramptr + 1) & 0x1ff;
    return v;
}

char *ssr_b[] = { "sdone", "retry", "r0", "r1", 0, 0, 0, 0 };
static byte
rd_hdca_ssr(portaddr p)
{
    trace(trace_hdca, "hdca: input secondary status %x %s\n", ssr, bitdef(ssr, ssr_b));
    return ssr;
}

static byte
rd_hdca_intclr(portaddr p)
{
    trace(trace_hdca, "hdca: input intclr\n");
    ssr &= ~R1_SDONE;
    int_state &= ~INT_B;
    check_interrupt();
    return 0xff;
}

static int
hdca_init()
{
    int i;

	hdca_base = conf_board_hex("hdca", 0, "base", HDCA_BASE);
	hdca_vi_line = wiring_vi_line("hdca");
	register_output(hdca_base + HDCA_CONTROL, &wr_hdca_control);
	register_output(hdca_base + HDCA_CMD, &wr_hdca_cmd);
	register_output(hdca_base + HDCA_FUNC, &wr_hdca_func);
	register_output(hdca_base + HDCA_DATA, &wr_hdca_data);
	register_input(hdca_base + HDCA_PSR, &rd_hdca_psr);
	register_input(hdca_base + HDCA_SSR, &rd_hdca_ssr);
	register_input(hdca_base + HDCA_INT, &rd_hdca_intclr);
	register_input(hdca_base + HDCA_DATA, &rd_hdca_data);

    psr = PSR_HALT | PSR_NFAULT | PSR_COMPLT | PSR_OPDONE;

    return 0;
}

#ifndef NODEBUG
static int
hdca_fail_cmd(char **sp)
{
    if (**sp == 0) {
        printf("hdca fault: seek=%d op=%d\n", hdca_fail_seek, hdca_fail_op);
        return 0;
    }
    if (**sp == 's') {
        hdca_fail_seek = 1;
        printf("hdca: next seek fails\n");
    } else if (**sp == 'o') {
        hdca_fail_op = 1;
        printf("hdca: next op times out\n");
    } else {
        printf("hdca fault: 'seek' or 'op'\n");
    }
    return 0;
}
#endif

static int
hdca_setup()
{
#ifndef NODEBUG
    char *e;

    trace_hdca = register_trace("hdca");
    register_mon_cmd('f', "seek|op\tarm a seek/op fault", hdca_fail_cmd);
    if ((e = getenv("HDCA_FAIL_OP_AT")) != 0)
        hdca_fail_op_at = atoi(e);
    if ((e = getenv("HDCA_FAIL_SEEK_AT")) != 0)
        hdca_fail_seek_at = atoi(e);
#endif
    return 0;
}

struct driver hdca_driver = {
    "hdca",
    0,
    hdca_setup,
    hdca_init,
    0
};

/*
 * this grammar makes the compiler call this function before main()
 * this means we can add drivers by just adding them to the link
 */
__attribute__((constructor))
void
register_hdca_driver()
{
    register_driver(&hdca_driver);
}

/*
 * vim: tabstop=4 shiftwidth=4 expandtab:
 */
