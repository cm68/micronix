/*
 * Read-only kernel tables, parked in the u page (see ../user.c).
 *
 * These are identical across processes and never written, so fork's
 * segcopy cloning them per process is harmless.  They are linked into
 * upage.o after the leaf code.
 *
 * sys/consts.c
 */

#include <types.h>

struct syscall
{
    UINT8 nbytes;                /* no. of bytes in arguments */
    void (*call)(UINT16, UINT16, UINT16); /* address of system call */
};

extern void indir(), exit(), r_fork(), read(), write(), open(), r_close(), wait(), link(), unlink(), exec(), execve(), chdir(), r_time(), mknod(), chmod(), chown(), brake(), stat(), r_seek(), getpid(), mount(), umount(), setuid(), getuid(), stime(), times(), unimp(), alarm(), fstat(), r_ftruncate(), pause(), badcall(), s_stty(), s_gtty(), r_ioctl(), permission(), nice(), snooze(), sync(), reboot(), kill(), dup(), dup2(), r_pipe(), signal(), jobctl(), select();
#ifdef PTRACE
extern void ptrace();
#endif
extern void creat();

/*
 * System call branch table.  Arguments from registers, and returns to
 * registers, are handled by the workers themselves; the r_ entries left
 * here are the ones with real register or carry convention work (fork,
 * seek, ftruncate, ioctl, pipe, time) or a shared worker (close).
 */
struct syscall syssw[] = {
    2, &indir,                  /* 0 */
    0, &exit,                   /* 1 */
    0, &r_fork,                 /* 2 */
    4, &read,                   /* 3 */
    4, &write,                  /* 4 */
    4, &open,                   /* 5 */
    0, &r_close,                /* 6 */
    0, &wait,                   /* 7 */
    4, &creat,                  /* 8 */
    4, &link,                   /* 9 */
    2, &unlink,                 /* 10 */
    4, &exec,                   /* 11 */
    2, &chdir,                  /* 12 */
    0, &r_time,                 /* 13 */
    6, &mknod,                  /* 14 */
    4, &chmod,                  /* 15 */
    4, &chown,                  /* 16 */
    2, &brake,                  /* 17 */
    4, &stat,                   /* 18 */
    4, &r_seek,                 /* 19 */
    0, &getpid,                 /* 20 */
    6, &mount,                  /* 21 */
    2, &umount,                 /* 22 */
    0, &setuid,                 /* 23 */
    0, &getuid,                 /* 24 */
    0, &stime,                  /* 25 */
#ifdef PTRACE
    8, &ptrace,                 /* 26 ptrace(request, pid, addr, data) */
#else
    6, &unimp,                  /* 26 ptrace */
#endif
    0, &alarm,                  /* 27 */
    2, &fstat,                  /* 28 */
    0, &pause,                  /* 29 */
    0, &badcall,                /* */
    2, &s_stty,                 /* 31 */
    2, &s_gtty,                 /* 32 */
    4, &permission,             /* 33 */
    0, &nice,                   /* 34 */
    0, &snooze,                 /* 35 */
    0, &sync,                   /* 36 */
    2, &kill,                   /* 37 */
    0, &badcall,                /* */
    0, &badcall,                /* */
    0, &badcall,                /* */
    0, &dup,                    /* 41 */
    0, &r_pipe,                 /* 42 */
    2, &times,                  /* 43 times */
    8, &unimp,                  /* 44 &profil */
    2, &dup2,                   /* 45 dup2(fd, fd2) */
    4, &r_ftruncate,            /* 46 ftruncate */
    0, &badcall,                /* */
    4, &signal,                 /* 48 */
    0, &badcall,                /* 49 lock (reserved) */
    0, &badcall,                /* 50 unlock (reserved) */
    0, &badcall,                /* 51 */
    0, &badcall,                /* 52 */
    0, &badcall,                /* 53 */
    4, &r_ioctl,                /* 54 ioctl */
    2, &reboot,                 /* 55 */
    6, &execve,                 /* 56 execve(name, argv, envp) */
    2, &jobctl,                 /* 57 jobctl(pid in hl, op) */
    0, &select,                 /* 58 select(mask in hl) */
};

INT16 ncalls = sizeof(syssw) / sizeof(struct syscall);

/*
 * Device switch tables, from con.c.  struct biovec/ciovec and the
 * array declarations come from sys/con.h.
 */
#include <sys/con.h>
#include <sys/ovl.h>
extern void exit();
extern void indir();
extern void open();
extern void r_fork();
extern void read();
extern void write();
extern void chdir();
extern void exec();
extern void execve();
extern void link();
extern void r_close();
extern void unlink();
extern void wait();
extern void brake();
extern void chmod();
extern void chown();
extern void mknod();
extern void r_seek();
extern void r_time();
extern void stat();
extern void getpid();
extern void getuid();
extern void mount();
extern void setuid();
extern void stime();
extern void umount();
extern void alarm();
extern void badcall();
extern void fstat();
extern void pause();
extern void r_ftruncate();
extern void unimp();
extern void r_ioctl();
extern void kill();
extern void nice();
extern void permission();
extern void reboot();
extern void snooze();
extern void sync();
extern void dup();
extern void dup2();
extern void jobctl();
extern void r_pipe();
extern void select();
extern void signal();

extern INT16 nodev(), nulldev(), nullwrite();
extern void memread(), memwrite();
extern INT16 ovlopen(), ovlclose(), ovlstrat(), ovlioctl();
extern INT16 ovlcopen(), ovlcclose(), ovlcread(), ovlcwrite(), ovlcioctl();

/* Device 0 must be nodev.  The disk rows point at the module trampolines
 * (sys/ovl.c), not at drivers: the kernel has no djopen, mwstrat or
 * idestrat to name, because the drivers are modules and are not in it.
 * Which module answers for a major is decided when that module's init()
 * registers - see sys/ovl.h.
 *
 * Every row here is a major some module claims, and the claim is made at
 * boot: a module whose card is not in the machine is never placed, and
 * its major then answers as nodev does.  A row that no module claims
 * shows up in the signon "disks:" list under whatever module was mapped
 * last, because the print maps the major and reads devname - major 5
 * reads "ide" on a machine with no SCSI card for exactly that reason. */
struct biovec biosw[] = {
    &nodev, &nulldev, &nulldev, 0,              /* 0 = no device */
    &ovlopen, &ovlclose, &ovlstrat, &ovlioctl,  /* 1 = HDCA, a module */
    &ovlopen, &ovlclose, &ovlstrat, &ovlioctl,  /* 2 = DJ-DMA, a module */
    &ovlopen, &ovlclose, &ovlstrat, &ovlioctl,  /* 3 = HD-DMA, a module */
    &ovlopen, &ovlclose, &ovlstrat, &ovlioctl,  /* 4 = IDE (ATA), a module */
    &ovlopen, &ovlclose, &ovlstrat, &ovlioctl,  /* 5 = NCR 5380 SCSI, a module */
    &ovlopen, &ovlclose, &ovlstrat, &ovlioctl,  /* 6 = ND, a module */
    &ovlopen, &ovlclose, &ovlstrat, &ovlioctl,  /* 7 = DISK 2, a module */
    &ovlopen, &ovlclose, &ovlstrat, &ovlioctl,  /* 8 = DISK 3, a module */
    &ovlopen, &ovlclose, &ovlstrat, &ovlioctl,  /* 9 = DISK 1A, a module */
};

/*
 * The character space is its own namespace.  Its major numbers have
 * nothing to do with the block table above: char 2 and block 2 are
 * unrelated, and the seg map behind this table (cdevseg, sys/ovl.c) is
 * separate from bdevseg.  The module rows point at the char overlay
 * trampolines; the null device is the only direct row.  The tty is a
 * module too: the console's line discipline and its board front ends
 * live in tty.mod, with the state they need left resident.
 */
struct ciovec ciosw[] = {
    &nulldev, &nulldev, &nulldev, &nullwrite, &nodev,   /* 0 = null */
    &ovlcopen, &ovlcclose, &ovlcread, &ovlcwrite, &ovlcioctl,   /* 1 = tty (root) */
    &ovlcopen, &ovlcclose, &ovlcread, &ovlcwrite, &ovlcioctl,   /* 2 = mem */
    &ovlcopen, &ovlcclose, &ovlcread, &ovlcwrite, &ovlcioctl,   /* 3 = io */
    &nodev, &nodev, &nodev, &nodev, &nodev,             /* 4 */
    &ovlcopen, &ovlcclose, &ovlcread, &ovlcwrite, &ovlcioctl,   /* 5 = pty */
    &ovlcopen, &ovlcclose, &ovlcread, &ovlcwrite, &ovlcioctl,   /* 6 = net */
    &ovlcopen, &ovlcclose, &ovlcread, &ovlcwrite, &ovlcioctl,   /* 7 = proc */
    &nodev, &nodev, &nodev, &nodev, &nodev,             /* 8 */
    &nodev, &nodev, &nodev, &nodev, &nodev,             /* 9 */
    &nodev, &nodev, &nodev, &nodev, &nodev,             /* 10 */
    &nodev, &nodev, &nodev, &nodev, &nodev,             /* 11 */
    &nodev, &nodev, &nodev, &nodev, &nodev,             /* 12 */
};

UINT16 nbdev = sizeof(biosw) / sizeof(struct biovec);
UINT16 ncdev = sizeof(ciosw) / sizeof(struct ciovec);
