#
/*
 *	UNIX shell
 *
 *	S. R. Bourne
 *	Bell Telephone Laboratories
 *
 */

#include	"defs.h"
#include "stak.h"

/*
 * Functions and memory externs used by this file.  The
 * headers now carry only macros and constants.
 */
extern STKPTR		brkend;
char		*sbrk();

/* the library header costs c0 heap in a 64K process; name what this file calls */
extern char *sbrk(int);

setbrk(incr)
{
	REG BYTPTR	a=sbrk(incr);
	brkend=a+incr;
	return(a);
}
