#
/*
 * UNIX shell
 *
 * S. R. Bourne
 * Bell Telephone Laboratories
 *
 */

#include	"defs.h"
#include "brkincr.h"
#include "stak.h"

/*
 * Externs used by this file.  They used to live in defs.h;
 * keeping them here leaves pass0's fixed header cost out of the
 * files that do not need them.
 */
extern MSG		nullstr;
extern POS		brkincr;

/*
 * Functions and memory externs used by this file.  The
 * headers now carry only macros and constants.
 */
STRING		movstr(REG STRING, REG STRING);
extern STKPTR		stakbot;
extern BLKPTR		stakbsy;
STKPTR		locstak(void);
extern STKPTR		staktop;
extern STKPTR		brkend;
void *endstak(REG STRING);
STKPTR		savstak(void);
STKPTR		cpystak(STKPTR);
void *getstak(INT);
extern STKPTR		stakbas;

STKPTR		stakbot=nullstr;
BLKPTR		stakbsy;
STKPTR		stakbas;
STKPTR		brkend;
STKPTR		staktop;



/* ========	storage allocation	======== */


/* prototypes for functions defined below */
VOID free(BLKPTR);
int setbrk(int);
int rmtemp(IOPTR);
STKPTR	getstak(asize)
	INT		asize;
{	/* allocate requested stack */
	REG STKPTR	oldstak;
	REG INT		size;

	size=round(asize,BYTESPERWORD);
	oldstak=stakbot;
	staktop = stakbot += size;
	return(oldstak);
}

STKPTR	locstak()
{	/* set up stack for local use
	 * should be followed by `endstak'
	 */
	IF brkend-stakbot<BRKINCR
	THEN	setbrk(brkincr);
		IF brkincr < BRKMAX
		THEN	brkincr += 256;
		FI
	FI
	return(stakbot);
}

STKPTR	savstak()
{
	assert(staktop==stakbot);
	return(stakbot);
}

STKPTR	endstak(argp)
	REG STRING	argp;
{	/* tidy up after `locstak' */
	REG STKPTR	oldstak;
	*argp++=0;
	oldstak=stakbot; stakbot=staktop=round(argp,BYTESPERWORD);
	return(oldstak);
}

VOID	tdystak(x)
	REG STKPTR 	x;
{
	/* try to bring stack back to x */
	WHILE ADR(stakbsy)>ADR(x)
	DO free(stakbsy);
	   stakbsy = stakbsy->word;
	OD
	staktop=stakbot=max(ADR(x),ADR(stakbas));
	rmtemp(x);
}

stakchk()
{
	IF (brkend-stakbas)>BRKINCR+BRKINCR
	THEN	setbrk(-BRKINCR);
	FI
}

STKPTR	cpystak(x)
	STKPTR		x;
{
	return(endstak(movstr(x,locstak())));
}
