/*
 * process tracing requests
 *
 * sys/ptrace.h
 *
 * There is no ptrace system call.  /dev/proc is the interface: an open
 * file is a handle, PIOC* names the operation, and lseek/read/write move
 * process memory.  The PT_* numbers below are the internal request codes
 * the resident core hands to the ptrace service module; they remain
 * here because the cdev and the register structure share them.
 */

#ifndef _PTRACE_
#define _PTRACE_

#define PT_READ_I	1	/* read a word in the child's text */
#define PT_READ_D	2	/* read a word in the child's data */
#define PT_READ_U	3	/* read a word in the child's user area */
#define PT_WRITE_I	4	/* write a word in the child's text */
#define PT_WRITE_D	5	/* write a word in the child's data */
#define PT_WRITE_U	6	/* write a word in the child's user area */
#define PT_CONTINUE	7	/* continue the child */
#define PT_KILL		8	/* terminate the child */
#define PT_STEP		9	/* execute one instruction */
#define PT_ATTACH	10	/* stop an existing process */
#define PT_DETACH	11	/* release it and continue */
#define PT_GETREGS	12	/* read all the Z80 registers */
#define PT_SETREGS	13	/* write all the Z80 registers */
#define PT_RUN		14	/* continue without waiting */
#define PT_WAIT		15	/* wait for any tracee; pid and stop reason */

/*
 * /dev/proc
 *
 * The process-handle device.  A file opened on it is one process handle;
 * PIOCATTACH names the process, and the other requests operate on that
 * handle.  Memory is reached through lseek/read/write, not these codes.
 *
 * The driver is a service module, so the major is a char major in the
 * normal ciosw[] space.  Minor 0 is the node; the open file's forwarded
 * minor is the handle, exactly as a clone device forwards its own.
 */
#define PROC_MAJOR	7
#define PIOCATTACH	0x5001	/* ioctl(fd, ..., &pid) */
#define PIOCDETACH	0x5002
#define PIOCGETREGS	0x5003	/* ioctl(fd, ..., &struct regs) */
#define PIOCSETREGS	0x5004
#define PIOCSTEP	0x5005
#define PIOCCONT	0x5006
#define PIOCKILL	0x5007
#define PIOCEXEC	0x5008	/* stop after the next exec */
#define PIOCSYSCALL	0x5009	/* ioctl(fd, ..., &int): stop at syscalls */
#define PIOCSYSSTOP	0x500a	/* ioctl(fd, ..., &int): why the last stop */
#define PIOCFORK	0x500b	/* ioctl(fd, ..., &int): children inherit */
#define PIOCRUN		0x500c	/* continue this handle's target, do not wait */
#define PIOCWAIT	0x500d	/* ioctl(fd, ..., &int pid): wait for any */

/*
 * What PIOCSYSSTOP answers, and what PIOCWAIT puts beside the pid.  A
 * syscall trace stop is PSYS_ENTRY; any other live stop (an attach, an
 * exec entry, a breakpoint) leaves tracestop clear.  PSYS_EXIT is only
 * a wait event: the process left, so there is no state to read.
 */
#define PSYS_NONE	0
#define PSYS_ENTRY	1	/* stopped before the syscall runs */
#define PSYS_EXIT	2	/* left the trace; close the handle */

/*
 * The register save area is the MPZ80 task frame: the primary bank,
 * the alternate bank, the interrupt register and the stack and pc.
 * pc and sp are unsigned shorts here; the kernel stores them in the
 * u page as pointers.
 */
struct regs {
    unsigned short af;
    unsigned short bc;
    unsigned short de;
    unsigned short hl;
    unsigned short ix;
    unsigned short iy;
    unsigned short sp;
    unsigned short pc;
    unsigned short af2;
    unsigned short bc2;
    unsigned short de2;
    unsigned short hl2;
    unsigned short ir;
};

#endif

/* vim: tabstop=4 shiftwidth=4 expandtab: */
