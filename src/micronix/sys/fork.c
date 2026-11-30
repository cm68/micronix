/*
 * make a child process
 *
 * sys/fork.c 
 * Changed: <2021-12-24 05:57:39 curt>
 */
#include <types.h>
#include <sys/sys.h>
#include <sys/fs.h>
#include <sys/stat.h>
#include <sys/inode.h>
#include <sys/proc.h>
#include <sys/file.h>
#include <sys/con.h>
#include <errno.h>
extern UINT8 next(INT16);
extern void pr(UINT8 *, INT16);
extern void bankcopy(struct proc *);
extern void run(struct proc *);
extern void wakeup(INT16);
extern void mfree(struct proc *);
extern void sleep(INT16, UINT8);
extern UINT8 swapout(struct proc *);
extern UINT8 mget(struct proc *);
extern UINT8 procopy(struct proc *);

extern void close(UINT8);    /* open.c */

#ifdef PTRACE
extern void ptrace_fork(struct proc *, struct proc *);
extern void ptrace_exit(struct proc *);
#endif

extern struct proc *initproc, *swapproc;

/*
 * Fork system call.
 */

/* prototypes for functions defined below */
void copy(char *, char *, int);
void saveframe(char *, char *);
void zero(char *, int);
INT16 procid(struct proc *);
#ifdef PROC_ACCT
void acct_child(struct proc *);
#endif
INT16
fork()
{
    register struct proc *child;
    register struct file **o;

    /*
     * Allocate a process slot.
     */

    for (child = plist; child < plist + NPROC; child++)
        if (!(child->mode & ALLOC))
            goto found;

    pr("fork: process table full\n");

    u.error = EAGAIN;
    return;

  found:

    /*
     * Bump the reference count on the current directory
     * and all the open files.
     */

    u.cdir->count++;

    for (o = u.olist; o < u.olist + NOPEN; o++)
        if (*o != 0)
            (*o)->count++;

    if (procopy(child))
        return (procid(child)); /* in parent */
    else
        return (0);             /* in child */
}

/*
 * Copy the current proc structure to child, update
 * the proc structures as necessary, and copy the
 * current core image to another bank or to disk.
 * Then return 1. Later, the copy will be activated
 * by next() and will return from this level with 0.
 */
UINT8
procopy(child)
    register struct proc *child;    /* see comments to next (sleep.c) */
{
    register INT16 s;
    register UINT8 mode;

    saveframe(&u.p->frmptr, &u.p->stkptr);
    copy(u.p, child, sizeof(struct proc));
    child->time = 0;
#ifdef PROC_ACCT
    zero((char *) &child->utime, 16);   /* the four counters are the tail */
#endif
    child->task = 0;            /* its own slot, not its parent's */
    jctl[child - plist] = 0;    /* a new process is nobody's stopped job */
#ifdef PTRACE
    ptrace_fork(u.p, child);    /* and is not traced */
#endif

    child->parent = u.p;
    child->pid = newpid();

    if (mget(child)) {          /* try to get primary memory */
        bankcopy(child);        /* malloc.c */
    }

    else {
        mode = u.p->mode;
        u.p->mode |= LOCKED;    /* prevent swap */

        if (swapdev && swapout(child)) {
            run(swapproc);
        } else {
            zero(child, sizeof(struct proc));
            u.error = EAGAIN;
        }

        u.p->mode = mode;
    }

    return 1;
}

/*
 * Turn a process pointer into a process id
 */
INT16
procid(p)
    struct proc *p;
{
    return p->pid;
}

/*
 * Turn a process id into a process pointer
 */
struct proc *
procptr(id)
    INT16 id;
{
    struct proc *p;

    for (p = plist; p < plist + NPROC; p++)
        if ((p->pid == id) && (p->mode & ALLOC))
            return p;

    return 0;                /* No such process ID */
}

/*
 * Generate a new process ID number 
 */

INT16
newpid(a)
    INT16 a;
{
    UINT16 new;
    static INT16 pid = 1;

    for (;;) {
        new = pid;              /* Pick a new number. */

        if (++pid > 30000) {    /* Bump the serial number. */
            pid = 1;
        }

        if (!procptr(new)) {    /* Return it if not in use */
            return new;
        }
    }
}

/*
 * Exit from a process. Save the status for the parent,
 * close all open files, decrement the current directory,
 * and give any children to the initialization process.
 * For uniformity, this is called only as a user system
 * call. When setsig (sig.c) wants to force an exit, it
 * writes an exit system call on the user's stack and
 * forces a return to it.
 * If the exit was caused by a core-dump signal,
 * then core is dumped.
 */
void
exit()
{
    register UINT8 fd;
    register struct proc *p;

    u.p->status |= (u.hl << 8);
#ifdef PTRACE
    ptrace_exit(u.p);
#endif

    /*
     * if (u.p->status & 0200) core(); 
     */
    for (fd = 0; fd < NOPEN; fd++) {
        close(fd);
        u.error = 0;
    }
    for (p = plist; p < plist + NPROC; p++) {
        if (p->parent == u.p)
            if (!(p->mode & ALIVE)) {
                zero(p, sizeof(*p));
            } else
                p->parent = initproc;
    }
    u.cdir->count--;
    u.p->mode &= ~(ALIVE | AWAKE);
    wakeup(u.p->parent);
    mfree(u.p);
    next(0);
}

/*
 * Wait system call
 */
void
wait()
{
    UINT8 child;                 /* children detection flag */
    UINT16 pid;               /* process id */
    struct proc *p;

    for (;;) {
        child = 0;             /* no child found yet */

        /*
         * Search for child.
         */

        for (p = plist; p < plist + NPROC; p++) {
            if (p->parent == u.p) {
                child = 1;

                /*
                 * If the child is a zombie,
                 * return immediately.
                 */

                if (!(p->mode & ALIVE)) {       /* dead */
#ifdef PROC_ACCT
                    acct_child(p);
#endif
                    u.de = p->status;   /* set r1 */
                    pid = procid(p);
                    zero(p, sizeof(*p));        /* free it */
                    u.hl = pid;
                    return;
                }
            }
        }

        if (child == 0) {
            u.error = ECHILD;   /* No kids. */
            return;
        }

        sleep(u.p, PRIWAIT);    /* wait for kids to die */
    }

    u.error = ECHILD;
}

/*
 * vim: tabstop=4 shiftwidth=4 expandtab:
 */
