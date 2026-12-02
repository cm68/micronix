#
/*
 * UNIX shell
 *
 * S. R. Bourne
 * Bell Telephone Laboratories
 *
 */

#include	"defs.h"
#include "ctype.h"

/*
 * Externs used by this file.  They used to live in defs.h;
 * keeping them here leaves pass0's fixed header cost out of the
 * files that do not need them.
 */
extern UFD		output;
extern MSG		colon;
extern STRING		cmdadr;
extern INT		flags;
extern CHAR		numbuf[];
extern MSG		badnum;

/*
 * Functions and memory externs used by this file.  The
 * headers now carry only macros and constants.
 */
extern char	_ctype2[];
int failed(STRING, STRING);
int prl(L_INT);
int prn(INT);
VOID		prs(STRING);
VOID		prc(CHAR);

/* the library header costs c0 heap in a 64K process; name what this file calls */
extern int write(int, char *, int);

CHAR		numbuf[6];
CHAR		longbuf[12];


/* printing and io conversion */


/* prototypes for functions defined below */
int prn(INT);
int prl(L_INT);
INT length(STRING);
int itos(int);
newline()
{	prc(NL);
}

blank()
{	prc(SP);
}

prp()
{
	IF (flags&prompt)==0 ANDF cmdadr
	THEN	prs(cmdadr); prs(colon);
	FI
}

VOID	prs(as)
	STRING		as;
{
	REG STRING	s;

	IF s=as
	THEN	write(output,s,length(s)-1);
	FI
}

VOID	prc(c)
	CHAR		c;
{
	IF c
	THEN	write(output,&c,1);
	FI
}

/*
 * Print a 32-bit count in decimal.  prn() is 16-bit, and the counters
 * times(2) returns are 32-bit - they are Z80 cycle counts under the
 * simulator, where they do not fit in an INT.
 */
prl(n)
	L_INT		n;
{
	REG CHAR	*p;
	REG L_INT	q;

	p = &longbuf[11];
	*p = 0;
	q = n;
	IF q<0
	THEN	q = -q;
	FI
	REP
		*--p = q%10 + '0';
		q /= 10;
	PER q DONE
	IF n<0
	THEN	*--p = '-';
	FI
	prs(p);
}

prn(n)
	INT		n;
{
	itos(n); prs(numbuf);
}

itos(n)
{
	REG char *abuf; REG POS a, i; INT pr, d;
	abuf=numbuf; pr=FALSE; a=n;
	FOR i=10000; i!=1; i/=10
	DO	IF (pr |= (d=a/i)) THEN *abuf++=d+'0' FI
		a %= i;
	OD
	*abuf++=a+'0';
	*abuf++=0;
}

stoi(icp)
STRING	icp;
{
	REG CHAR	*cp = icp;
	REG INT		r = 0;
	REG CHAR	c;

	WHILE (c = *cp, digit(c)) ANDF c ANDF r>=0
	DO r = r*10 + c - '0'; cp++ OD
	IF r<0 ORF cp==icp
	THEN	failed(icp,badnum);
	ELSE	return(r);
	FI
}

