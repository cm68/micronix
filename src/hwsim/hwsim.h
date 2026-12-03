/*
 * definitions for hardware simulator
 *
 * hwsim/hwsim.h
 *
 * Changed: <2023-06-23 17:22:35 curt>
 */

typedef byte (*inhandler)(portaddr port);
typedef void (*outhandler)(portaddr port, byte val);

extern inhandler input_handler[256];
extern outhandler output_handler[256];

// raw memory and i/o access - defined by bus
extern byte physmem[];          // the 24 bit S100 memory space, in s100.c
extern void s100_output(portaddr p, byte v);
extern byte s100_input(portaddr p);

extern paddr ram_size;          // bytes of ram backed in the 24 bit space

// the 4k level 1 boot rom, wired at the top of the 24 bit space.  it
// answers reads and drops writes, and is reachable by mapping a segment
// to page 0xf0 with the task register's bank nibble at 0xf (0xff0000).
#define BOOTROM_BASE  0xff0000
#define BOOTROM_SIZE  0x1000
extern byte boot_rom[BOOTROM_SIZE];
extern char *bootrom_filename;  // its image, default "l1boot.bin"

/* a driver registers one of these */
struct driver {
    char *name;
    void (*usage_hook)();
    int (*prearg_hook)();               // register trace points and extensions
    int (*startup_hook)();
    int (*poll_hook)();
};

extern void register_driver(struct driver *d);

// call these from the startup hook
extern void register_input(portaddr portnum, inhandler func);
extern void register_output(portaddr portnum, outhandler func);

/*
 * Say which card the registrations that follow belong to, so a port
 * claimed twice can name both owners.  hwsim.c's startup loop sets this
 * from the driver's name around each startup hook.
 */
extern void io_claimant(char *name);

// control port 0xd0: the kernel writes task, device and inode so the
// simulator can load the symbol table of the program being exec'd.  The
// kernel writes these bytes unconditionally on every exec, so the port
// handler stays registered under -DNODEBUG (as a no-op) rather than
// letting the write fall through to the "undefined port" diagnostic.
extern void ctrl_out(portaddr port, byte val);
extern void name_out(portaddr port, byte val);   // 0xd1: program name, NUL-term
#ifndef NODEBUG
extern void set_ctl_image(char *path);   // name the root filesystem image
extern char prog_name[16][32];           // exec'd program name per task
#endif

/*
 * actual control line at the bus
 */
extern unsigned char vi_lines;      // mask: vi0 = 0x1, etc
extern int int_line;
extern int nmi_line;

/*
 * control line at the cpu pin - the cpu card could have a mask
 * this is used by the chip sim
 */
extern int nmi_pin;

// called by driver to assert or clear vectored interrupt line
void set_vi(int signal, int card, int value);

// the interrupt wiring, resolved by -W (see s100.c)
int parse_wiring(char *spec);
int wiring_vi_line(char *name);      // a card name -> its VI line, -1 if none
int wiring_irq(int pin, int *vi, char **name);  // an IR pin -> vi line or onboard source
int wiring_active(char *name);       // is this board the int_line driver?
int wiring_slave(void);              // is the 0x40 slave 8259 present?
int wiring_cascade(void);            // does the master have cascade hardware?
int wiring_wb_master(void);          // is the master a Wunderbus I/O board?

extern void (*vi_change)(unsigned char new);
extern unsigned char (*get_intack)();

/* the cpu registers a hook that gets called when the bus int line changed */
extern void (*int_change)(int value);

// set if symbols are valid
int super();

// called by cpu simulator to get an intack byte
unsigned char int_ack();

// terminal creates an xterm that generates a signal when something is ready to read
extern void open_terminal(char *name, int signum, int *infdp, int *outfdp, int cooked, char *logfile);
// hang up every xterm open_terminal opened, and the poller behind each
extern void close_terminals(void);
extern void multio_restore_terminal(void);

// SIGUSR2: dump the guest kernel's tables (d1/kdump.c)
extern void kdump_init(void);
extern void kdump_poll(void);
extern void multio_ace_dump(void);
extern void multio_pic_dump(void);
extern void ss1_pic_dump(void);
extern void mpz80_map_dump(void);

// generally useful timed callout facility
void time_out(char *name, int usec, void (*func)(int a), int arg);
void recurring_time_out(char *name, int hertz, void (*func)(int a), int arg);
void wall_time_out(char *name, int usec, void (*func)(int a), int arg);
void recurring_wall_time_out(char *name, int hertz, void (*func)(int a), int arg);
void cancel_time_out(void (*func)(), int arg);

// linux freaking signal madness
typedef void (*sighandler_t)(int);
sighandler_t mysignal(int signum, sighandler_t handler);

// hard disk abstraction
void drive_setdir(char *dir);   // where drive_open looks for unit files
char *drive_getdir(void);       // where that is, or NULL
int drive_setunit(char *unit, char *path); // name one unit's file outright
void *drive_open(char *name);
char *drive_resolve(char *name); // the file a unit name opens
int drive_present(char *name);   // does the unit have a drive behind it?
int drive_sectorsize(void *dhandle, int secsize);
int drive_write(void *dhandle, int cyl, int head, int sec, char *buf);
int drive_read(void *dhandle, int cyl, int head, int sec, char *buf);
void drive_format(void *dhandle, int firstsec, int seccode, int spt,
    int gap3, int fill, int cyl, int head); // record what a format laid down
// no sector: read header returns whichever one comes round next
int drive_header(void *dhandle, int cyl, int head, char *buf);
int drive_geometry(void *dhandle, int *cyls, int *heads, int *spt);

/*
 * global simulator variables
 */
extern int traceflags;		// bitmask of subsystems to trace
extern int rom_size;		// set this nonzero to read
extern char *rom_image;		// binary from
extern char *rom_filename;	// here
extern char *medias_file;	// media set manifest (-e)
extern char *nd_image;		// network-card ND backing image (-N)

extern int trace_bio;		// multiple drivers trace block i/o
extern int running;

#define	CONF_SET	0x80000000	// config specified
extern int config_sw;
extern int halt_exit;		// exit the simulation on a task-0 halt

/*
 * Console arbitration.  Any device with a character path can be the
 * console - the serial board, the CompuPro SS1's 2651, the floppy
 * controller's own bit banged port - and they read the same file
 * descriptor, so exactly one of them may consume a keystroke.  Which one
 * is not configured anywhere and cannot be seen by looking at a disk: it
 * is however the bios on it was assembled.  So it is discovered instead.
 * A device claims the console by using it, and input follows the most
 * recent claim.  See CONSOLE.
 */
#define	CONS_MULTIO	0		// the serial board, and the default
#define	CONS_DJDMA	1		// the floppy controller's serial port
#define	CONS_SS1	2		// the SS1's 2651 uart

extern int console_owner;
void console_claim(int who);

/*
 * vim: tabstop=4 shiftwidth=4 expandtab:
 */
/*
 * Watchpoints are checked on every physical write (and the virtual one on
 * every cpu store), so a hardware build drops them to no-ops under
 * -DNODEBUG rather than paying the range test in the hot path.
 *
 * A floor (-K/-G) is the same hook with a different answer: it keeps the
 * lowest address written in a range instead of printing each one, which
 * is how a stack gets measured.
 */
#ifdef NODEBUG
#define add_write_watch(lo, hi)         ((void)0)
#define add_phys_watch(lo, hi)          ((void)0)
#define phys_watch_check(p, v)          ((void)0)
#define add_floor(name, lo, hi, sup, pclo, pchi)    ((void)0)
#define add_boot_floor(name, lo, hi)                ((void)0)
#define floor_report()                  ((void)0)
#else
extern void add_write_watch(unsigned short lo, unsigned short hi);
extern void add_phys_watch(unsigned int lo, unsigned int hi);
extern void phys_watch_check(unsigned int p, unsigned char v);
extern void add_floor(char *name, unsigned short lo, unsigned short hi,
    int superonly, unsigned short pclo, unsigned short pchi);
extern void add_boot_floor(char *name, unsigned short lo, unsigned short hi);
extern void floor_report(void);
#endif
/*
 * Physical memory access, inline so the emulation's hot path does not
 * pay a call on every memory cycle.  physmem and ram_size live in s100.c.
 */
static inline byte
physread(paddr p)
{
    p &= 0xffffff;
    if (p - BOOTROM_BASE < BOOTROM_SIZE)
        return boot_rom[p - BOOTROM_BASE];
    if (p >= ram_size)
        return 0xff;            /* open bus */
    return physmem[p];
}

static inline void
physwrite(paddr p, byte v)
{
    p &= 0xffffff;
    if (p - BOOTROM_BASE < BOOTROM_SIZE)
        return;                 /* read-only rom */
    if (p >= ram_size)
        return;                 /* no ram there */
    phys_watch_check(p, v);
    physmem[p] = v;
}
extern unsigned long long simnow64();
extern void take_pending_trap();
