/*
 * mkdir is a system call now.
 *
 * This file used to create the directory with mknod() and then build
 * its "." and ".." entries with two link() calls.  Each of those calls
 * was safe from a signal, but the sequence between them was not: a
 * signal delivered after the mknod left a directory with no dot
 * entries, and a disk-full failure on the second link did the same.
 *
 * The call itself lives in lib/libunix/mkdir.s, and the kernel does
 * the whole job with its waits at PRIBIO and PRINOD - at or above
 * SIGPRI, so abort() cannot unwind it.  The C is kept here only as the
 * reference for what the call does; it is not in libc's CSRCS.
 */
