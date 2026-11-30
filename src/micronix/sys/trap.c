/*
 * trap handling, interfacing with monitor lowlevel
 * 
 * sys/trap.c 
 * Changed: <2022-01-04 11:31:53 curt>
 */
#include <types.h>
#include <sys/sys.h>
#include <sys/proc.h>
#include <sys/signal.h>
extern UINT8 next(INT16);
extern void set0(void);
extern void main();
extern void r_system(void);
extern void send(struct proc *, UINT8);
extern void fault(void);

/*
 * Firmware constants, defined in uhdr.s
 */
extern UINT8 status, cmask, ctask, mask, oldstack, rst1[];
extern UINT16 trapvec, trapstack;

extern UINT8 resched;            /* sleep.c defines and initializes it */
#ifdef PROC_ACCT
extern UINT8 utrap;              /* time.c: this trap came from user mode */
#endif

extern INT16 fork(void);
extern void expand_bufs(void), swap();
#ifdef PTRACE
#include <sys/ptrace.h>
extern INT16 ptrace_traced(struct proc *);
extern void ptrace_halt(struct proc *), ptrace_step(struct proc *);
#endif

/*
 * Permission masks.
 * Bit 7        8080 io mode (A0-A7 = A8-A15)
 * Bit 6        io disable
 * Bit 5        special interrupt enable
 * Bit 4        halt disable
 * Bit 3        run enable
 * Bit 2        interrupt disable
 * Bit 1        aux enable
 * Bit 0        stop switch disable
 */
#define KERMASK 0230
#define USRMASK 0135

/*
 * Trap identification bits
 * All but MTRAP are active low
 */
#define MTRAP	0100            /* reference to yet-to-be allocated memory */
#define IOTRAP	0002
#define HALTRAP 0004
#define INTRAP	0010
#ifdef PTRACE
#define STOPTRAP 0020           /* front panel stop or RUN ENBL step */
#endif
#define ILLEGAL (IOTRAP | HALTRAP)

/*
 * System interface instructions
 */
#define HLT	0166
#define EXIT	"\166\317\001"  /* hlt; sys; exit */

/*
 * Control arrives here from the bootstrap (see uhdr.s).
 * We are in task 1, and the memory maps
 * for tasks 1 and 0 are identical.
 * The stack pointer has been set.
 */

/* prototypes for functions defined below */
INT16 copyout(char *, char *, int);
void copy(char *, char *, int);
void setframe(char *, char *);
void zero(char *, int);
void
start()
{
    extern INT16 task0();

    /*
     * Set the trap vector so that the next
     * trap will go to task0() in task 0.
     */
    trapvec = &task0;
    /*
     * Now trap there.
     */
    hlt();
    /*
     * Task0() returns to here.
     * We are now back in task 1,
     * but in a new memoy bank.
     * Set up a system vector
     * and execute init.
     */
    rst1[0] = HLT;
    xinit();
}

/*
 * Control arrives here after the first trap,
 * from the hlt() above. We are now in task 0,
 * but we still are executing from the same
 * physical memory.
 */
void
task0_body()
{
    extern void trap();
    extern INT16 retask();

    /*
     * Set traps appropriately for
     * task 0.
     */
    set0();

    /*
     * Copy the stack from the place where the
     * firmware put it to the user structure,
     * and arrange for the firmware to keep it there.
     *
     * u and curmem are the image's only .bss above ustack, and the
     * loader's stack sits over them, so what is there now is the
     * loader's garbage.  Zero them - the copy below lands inside u - and
     * both start the session as they did when the file carried their
     * zeros.
     *
     * Start at u, not at ustack: this runs on the system stack, which is
     * ustack, and the CALL _zero return address and its count argument
     * are just below u.  &u.stack is the stack's top, so everything from
     * u upward is out of the live stack's way.
     */
    zero(&u, sizeof(struct user));
    zero(&curmem, sizeof curmem);
    copy(&oldstack, &u.stack, (UINT16) & u.save - (UINT16) & u.stack);
    setframe(&u.stack, &u.stack);
    trapstack = &u.save;

    /*
     * Main() initializes the kernel.
     * On return, the kernel code will
     * have been copied into a new bank,
     * and task 1's map will have been
     * re-written to point to that bank.
     */
    main();
    /*
     * Create the init process.  fork() here is a plain call, not the
     * system call mechanism: the parent (the swapper) grows the cache
     * and never returns, while the child (process 1) falls through to
     * become init.
     */
    if (fork()) {
        expand_bufs();          /* grow the cache, then start init */
        swap();                 /* no return */
    }
    /*
     * We are still in task 0, and in
     * the original memory bank.
     * Set the saved task-permissions
     * so that on return to task 1,
     * the appropriate set of user
     * traps will be enabled.
     */
    u.mask = USRMASK;
    /*
     * Set the trap vector so that all
     * Subsequent traps to task 0 will
     * go to trap() below.
     */
    trapvec = &trap;
    /*
     * Since this routine was invoked by
     * a trap, it returns thru the firmware
     * to the parallel code in task 1.
     */
    di();

    /*
     * The firmware's return address is on its own stack, and
     * setframe() moved SP to the kernel stack.  retask() hands the
     * firmware SP back - parked in BC by the _task0 stub - and returns.
     */
    retask();
}

/*
 * Control arrives here after the Decision cpu firmware
 * has done the preliminary trap processing.
 * All the registers from the trapped process have
 * been saved on the trap stack.
 * The firmware picks up this stack pointer
 * from ram, so that the system can set it.
 * There are two features that simplify this situation:
 * further traps are disabled until explicitly
 * re-enabled below, and traps will never be nested
 * more than two deep. The only level-2 trap occurs
 * when the kernel (which can only be entered via a trap
 * from a user task) itself encounters a debugging
 * trap. This invokes the monitor, which does not
 * allow further traps.
 *
 * The firmware pushes the registers onto the beginning
 * of the trap stack, which coincides with the r structure
 * of saved registers.
 */

UINT8 cause = 0;                 /* saved trap status */

void
trap()
{
    cause = status;             /* save status for debugging */
#ifdef PROC_ACCT
    /*
     * An interrupt trap is the only trap the firmware takes from user
     * mode; a tick serviced during the enable() below is that user's.
     * The pending interrupt is taken after enable() returns and before
     * the clear below, so the handler sees this set.
     */
    if ((cause & INTRAP) == 0)
        utrap = 1;
#endif
    set0();

    /*
     * Process any waiting interrupts
     * (This is the most likely cause of the trap)
     */
    enable();
#ifdef PROC_ACCT
    utrap = 0;
#endif

    /*
     * Check the trap type and proceed accordingly
     */

    if ((cause & HALTRAP) == 0) {
#ifdef PTRACE
        if (ptrace_traced(u.p)) {
            /*
             * A halt is the system entry only at the RST 1 vector.
             * "SYS n" is a one-byte RST 1 at X: it pushes X+1 and
             * jumps to 0x0008, where the image has a HALT (exec writes
             * it there).  The firmware has already saved the return
             * address on the user stack and left pc at 9, one past
             * that HALT, so the address of the saved pc - not the word
             * on the stack - is the reliable test.  A HALT at any
             * other address is a breakpoint: its pc is that address
             * plus one, and nothing may be popped from the stack.
             * Whatever the stack happens to hold - even a word that
             * points at the HALT opcode, or at a byte pair that looks
             * like a syscall descriptor - is not read to decide.  Only
             * a HALT at the vector reaches the decoder, and that is a
             * system entry by definition.
             *
             * A plain trace runs the call and stops on the far side,
             * so the tracer sees a completed call.  A system-call
             * trace stops first, at the entry, with the descriptor
             * still in the image and the registers still the caller's;
             * the post-next block below then runs the call and lets
             * the process run on.
             */
            if ((UINT16)u.pc == 9) {
                if (u.p->trace & TRACESYS) {
                    u.p->tracestop = PSYS_ENTRY;
                    ptrace_halt(u.p);
                } else {
                    r_system();
                    ptrace_halt(u.p);
                }
            } else
                ptrace_halt(u.p);
        } else
#endif
            /*
             * Not traced: any halt is the system entry.  This is what
             * lets upm work.  It cannot use RST 1 because CP/M owns
             * page zero, so its stubs CALL its own HALT and put the
             * call number in the byte after the CALL; the address that
             * CALL pushed is the descriptor, and r_system pops and
             * decodes exactly that.  The kernel needs no separate upm
             * case here because it is not deciding between a call and
             * a breakpoint at all.
             */
            r_system();
    } else if ((cause & IOTRAP) == 0)
        send(u.p, SIGILL);
#ifdef PTRACE
    else if ((cause & STOPTRAP) == 0)
        ptrace_step(u.p);
#endif
    else if ((cause & MTRAP) == MTRAP)
        fault();

    /*
     * If the rescheduling flag has been set,
     * switch processes
     */
    if (resched)
        next(0);

#ifdef PTRACE
    /*
     * A system-call trace stopped at the entry above, before running
     * the call.  We are back here because the tracer continued the
     * process, so run the call now and let the process run on.  The
     * stop reason is cleared first: exec and exit never return to this
     * point, and a call that blocks gives the scheduler other reasons
     * to switch away and back.  Nothing here decodes the call; the
     * tracer read the descriptor and the registers at the stop.
     */
    if (u.p->tracestop == PSYS_ENTRY) {
        u.p->tracestop = PSYS_NONE;
        r_system();
    }
#endif

    /*
     * Process any waiting signal
     */
    if (u.p->slist[0])
        sig();
    /*
     * Return to the firmware,
     * which will restore the
     * registers and the permission mask
     * and continue the trapped task.
     */
    di();
}

/*
 * Set traps and firmware registers
 * appropriately for task 0
 */
void
set0()
{
    disable();
    cmask = KERMASK;
    mask = KERMASK;
    ctask = 0;
    wtask();
}

/*
 * Put an exit system call into the user's
 * address space, and return its address.
 * Used by sig() in sig.c to kill
 * the current process.
 */
INT16
setexit()
{
    copyout(EXIT, &rst1[0], 3);
    return (&rst1[1]);
}

/*
 * vim: tabstop=4 shiftwidth=4 expandtab:
 */
