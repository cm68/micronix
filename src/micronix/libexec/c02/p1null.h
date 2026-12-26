/*
 * p1null.h - NULL, and nothing else.
 *
 * Several parser sources want a null pointer constant and no system
 * call at all.  <stdlib.h> charges them for the whole allocator and
 * string surface for that one macro.
 */
#ifndef _P1NULL_H
#define _P1NULL_H

#ifdef __GNUC__
#include <stddef.h>
#else
#ifndef NULL
#define NULL ((void *)0)
#endif
#endif

#endif
