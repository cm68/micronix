/*
 * sys.h - the system interface pass2's own sources use.
 *
 * The target side is only the names the linked pass2 sources call.
 * <stdlib.h> + <string.h> + <unistd.h> + <fcntl.h> are charged to
 * every source pass2 compiles, and the self-host is header-bound; the
 * host side keeps the real headers so gcc sees what it knows.
 *
 * This is the same contract as c0's p1sys.h, narrowed to what pass2
 * uses: no calloc, no errno, no signal, and lseek always gets a
 * numeric whence.
 */
#ifndef _C1_SYS_H
#define _C1_SYS_H

#ifdef __GNUC__

#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>

#else

#ifndef _STDDEF
typedef int ptrdiff_t;
typedef unsigned size_t;
#define _STDDEF
#endif
#ifndef NULL
#define NULL ((void *)0)
#endif

/* allocator and exit */
extern void *malloc(size_t);
extern void *realloc(void *, size_t);
extern void free(void *);
extern void exit(int);

/* string and memory */
extern void *memcpy(void *, void *, size_t);
extern void *memset(void *, int, size_t);
extern int memcmp(void *, void *, size_t);
extern char *strcpy(char *, char *);
extern char *strncpy(char *, char *, size_t);
extern int strcmp(char *, char *);
extern char *strchr(char *, int);
extern char *strrchr(char *, int);
extern size_t strlen(char *);
extern char *strdup(char *);

/* files */
#define O_RDONLY 0
extern int open(char *, int, ...);
extern int creat(char *, int);
extern int close(int);
extern int read(int, char *, int);
extern int write(int, char *, int);
extern long lseek(unsigned char, long, int);

#endif

#endif
