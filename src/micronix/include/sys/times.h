/*
 * process times
 *
 * sys/times.h
 *
 * The four CPU-time counters.  On the simulator they are Z80 cycle
 * counts: tms_utime is the calling process's own cycles and tms_cutime
 * the shared running total, so a caller that takes the difference
 * around a fork/wait sees the child's cycles.  The kernel charges clock
 * ticks to the process and to its waited-for children; without PROC_ACCT
 * it answers with four zero counters.
 */

struct tms {
    INT32 tms_utime;     /* user time */
    INT32 tms_stime;     /* system time */
    INT32 tms_cutime;    /* user time of children */
    INT32 tms_cstime;    /* system time of children */
};
