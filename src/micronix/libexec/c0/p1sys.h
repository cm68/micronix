/*
 * p1sys.h - the system interface a pass1 source uses.
 *
 * On the host this is the real set of headers, so gcc sees the
 * declarations it knows.  On the target it is only the names the
 * sources actually call: c0 keeps every identifier and macro it has
 * seen for the whole translation unit, and <stdlib.h> + <string.h> +
 * <unistd.h> + <fcntl.h> + <signal.h> together are nearly two hundred
 * names charged to every source that includes them.  The pass has to
 * fit in 64K, so a source includes this instead.
 *
 * This is also the contract the CP/M BDOS shim implements: the file
 * calls, the allocator, exit, and the signal/alarm stubs.
 */
#ifndef _P1SYS_H
#define _P1SYS_H

#ifdef __GNUC__

#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <signal.h>

#else /* target: ccc, or pass0 measuring the source directly */

/*
 * The same _STDDEF guard the library headers use, so a header that
 * still defines size_t is harmless.
 */
#ifndef _STDDEF
typedef int ptrdiff_t;
typedef unsigned size_t;
#define _STDDEF
#endif

#ifndef NULL
#define NULL ((void *)0)
#endif

/* allocator and exit */
extern void *calloc(size_t, size_t);
extern void free(void *);
extern void *realloc(void *, size_t);
extern void exit(int);

/* string */
extern char *strcpy(char *, char *);
extern char *strcat(char *, char *);
extern int strcmp(char *, char *);
extern size_t strlen(char *);
extern char *strrchr(char *, int);

/* files */
#define SEEK_SET 0
#define SEEK_CUR 1
#define SEEK_END 2
#define O_RDONLY 0
extern int open(char *, int, ...);
extern int creat(char *, int);
extern int close(int);
extern int read(int, char *, int);
extern int write(int, char *, int);
extern long lseek(unsigned char, long, int);

/* signal and alarm - the timeout is host-only, but the shim keeps them */
#define SIGALRM 14
extern unsigned int alarm(unsigned int);
extern short signal(int, short);

#endif

#endif /* _P1SYS_H */
