/*
 * sys.h - the system interface cpp's own sources use.
 *
 * The target side is only the names the fourteen linked sources call.
 * <stdlib.h> + <string.h> + <unistd.h> + <fcntl.h> are charged to
 * every source cpp compiles, and the self-host is header-bound; the
 * host side keeps the real headers so gcc sees what it knows.
 *
 * This is the same contract as c0's p1sys.h, narrowed to what cpp
 * uses: no calloc, no errno, no signal, and lseek always gets a
 * numeric whence.
 */
#ifndef _PASS0_SYS_H
#define _PASS0_SYS_H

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
extern int open(char *, int, ...);
extern int creat(char *, int);
extern int close(int);
extern int read(int, char *, int);
extern int write(int, char *, int);
extern long lseek(unsigned char, long, int);

#endif

#endif
