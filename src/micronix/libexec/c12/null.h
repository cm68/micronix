/*
 * null.h - NULL, and nothing else.
 *
 * rewrite.c wants a null pointer constant and no system call at all;
 * the rest of its <stdlib.h>/<stdio.h> use is inside DEBUG.
 */
#ifndef _C1_NULL_H
#define _C1_NULL_H

#ifdef __GNUC__
#include <stdlib.h>
#else
#ifndef NULL
#define NULL ((void *)0)
#endif
#endif

#endif
