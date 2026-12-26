/*
 * p1str.h - the string functions pass1 calls.
 *
 * The target side of p1sys.h: five functions, nothing from stdlib and
 * no file interface.
 */
#ifndef _P1STR_H
#define _P1STR_H

#ifdef __GNUC__

#include <string.h>

#else

#ifndef _STDDEF
typedef int ptrdiff_t;
typedef unsigned size_t;
#define _STDDEF
#endif
#ifndef NULL
#define NULL ((void *)0)
#endif

extern char *strcpy(char *, char *);
extern char *strcat(char *, char *);
extern int strcmp(char *, char *);
extern size_t strlen(char *);
extern char *strrchr(char *, int);

#endif

#endif
