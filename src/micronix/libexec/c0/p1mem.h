/*
 * p1mem.h - the allocator and exit.
 *
 * The target side of p1sys.h, split so a source that only frees what
 * the symbol table allocated does not also pay for the string and
 * file surface.
 */
#ifndef _P1MEM_H
#define _P1MEM_H

#ifdef __GNUC__

#include <stdlib.h>

#else

#ifndef _STDDEF
typedef int ptrdiff_t;
typedef unsigned size_t;
#define _STDDEF
#endif
#ifndef NULL
#define NULL ((void *)0)
#endif

extern void *calloc(size_t, size_t);
extern void free(void *);
extern void *realloc(void *, size_t);
extern void exit(int);

#endif

#endif
