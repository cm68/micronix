/*
 * arena.c - pass0's permanent-object allocator (target only).
 *
 * pass0 allocates two kinds of objects.  Buffers that are freed or
 * realloc'd - token arrays, textbuf storage, string literals - go
 * through the libc malloc, whose free list and coalescing are what
 * make reuse possible.  Names, macro bodies, typedefs and the numeric
 * define slabs live until the process exits; freeing them would be
 * pointless, and a per-block header plus a chunk chain would cost
 * several bytes on every one of them.
 *
 * So the permanent objects are carved straight out of the break with
 * sbrk.  There is no chunk, no header and no chain: each object costs
 * exactly its size rounded to a word, and the last object can use the
 * last grantable byte.  libc's allocator is untouched; it grows the
 * break above whatever this has taken, and its own sbrk calls already
 * re-read the break rather than assuming it has not moved.
 */
#ifdef CCC

#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static void
pnomem(void)
{
	write(2, "out of memory\n", 14);
	exit(1);
}

char *
permalloc(unsigned int n)
{
	char *p;

	if (n == 0)
		n = 2;
	n = (n + 1) & ~1;
	p = (char *) sbrk((int) n);
	if (p == 0 || p == (char *) -1) {
		/*
		 * The break cannot reach another object.  There may still
		 * be a freed transient buffer on libc's free list, so take
		 * the object from there rather than stopping the compile.
		 */
		p = malloc(n);
		if (p == 0)
			pnomem();
	}
	memset(p, 0, n);
	return p;
}

char *
permdup(char *s)
{
	char *p;

	p = permalloc(strlen(s) + 1);
	strcpy(p, s);
	return p;
}

#endif
