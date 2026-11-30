/*
 * ptrace(2) - process tracing
 *
 * sys/ptrace.h
 *
 * The request numbers are the ones the V7 debuggers use; ATTACH and
 * DETACH are the additions this system needs because a debugger is
 * started with a pid rather than by forking the victim.  GETREGS and
 * SETREGS carry one struct regs in the tracer's address space, named by
 * the addr argument.
 */

#ifndef _PTRACE_
#define _PTRACE_

#define PT_TRACE_ME	0	/* child declares that it is traced */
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
