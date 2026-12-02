#
/*
 * UNIX shell
 *
 * S. R. Bourne
 * Bell Telephone Laboratories
 *
 */

#include	"defs.h"
#include "sig.h"

/*
 * Externs used by this file.  They used to live in defs.h;
 * keeping them here leaves pass0's fixed header cost out of the
 * files that do not need them.
 */
extern INT		flags;
extern POS		brkincr;
extern BOOL		trapnote;
extern BOOL		backnote;
extern STRING		trapcom[];
extern BOOL		trapflg[];
extern INT		exitval;
extern MSG		nospace;

/*
 * Functions and memory externs used by this file.  The
 * headers now carry only macros and constants.
 */
int execexp(STRING, UFD);
int error(STRING);
VOID		fault(REG INT);
int clrsig(INT);
int getsig(int);
int ignsig(int);

/* the library header costs c0 heap in a 64K process; name what this file calls */
extern short signal(int, short);


STRING		trapcom[MAXTRAP];
BOOL		trapflg[MAXTRAP];

/* ========	fault handling routines	   ======== */



/* prototypes for functions defined below */
int clrsig(INT);
VOID free(BLKPTR);
int execexp(STRING, UFD);
int setbrk(int);
int getsig(int);
int ignsig(int);
VOID	fault(sig)
	REG INT		sig;
{
	REG INT		flag;

	signal(sig,(void (*)(int))fault);
	IF sig==BKGND
	THEN	/* ^Z: the foreground pipeline is ours to stop and record */
		backnote = 1;
	ELIF sig==MEMF
	THEN	IF setbrk(brkincr) == -1
		THEN	error(nospace);
		FI
	ELIF sig==ALARM
	THEN	IF flags&waiting
		THEN	done();
		FI
	ELSE	flag = (trapcom[sig] ? TRAPSET : SIGSET);
		trapnote |= flag;
		trapflg[sig] |= flag;
	FI
}

stdsigs()
{
	ignsig(QUIT);
	getsig(INTR);
	/*
	 * Not getsig(): init ignores SIGBACK, and the ignore is inherited
	 * through login and exec, so getsig() would leave it ignored.
	 * This handler is how the tty driver recognises the shell that
	 * owns a job, so it has to be installed.
	 */
	signal(BKGND,(void (*)(int))fault);
	getsig(MEMF);
	getsig(ALARM);
}

ignsig(n)
{
	REG INT		s, i;

	IF (s=(int)signal(i=n,(void (*)(int))1)&01)==0
	THEN	trapflg[i] |= SIGMOD;
	FI
	return(s);
}

getsig(n)
{
	REG INT		i;

	IF trapflg[i=n]&SIGMOD ORF ignsig(i)==0
	THEN	signal(i,(void (*)(int))fault);
	FI
}

oldsigs()
{
	REG INT		i;
	REG STRING	t;

	i=MAXTRAP;
	WHILE i--
	DO  t=trapcom[i];
	    IF t==0 ORF *t
	    THEN clrsig(i);
	    FI
	    trapflg[i]=0;
	OD
	/*
	 * ^Z belongs to the shell above the fork, not to this child:
	 * the signal is how the terminal names the process that owns a
	 * job, and a child that caught it would both miss its own stop
	 * and answer for the shell.  stdsigs installed it before the
	 * fork, so it has to be put back explicitly here.
	 */
	signal(BKGND,0);
	trapnote=0;
}

clrsig(i)
	INT		i;
{
	free(trapcom[i]); trapcom[i]=0;
	IF trapflg[i]&SIGMOD
	THEN	signal(i,(void (*)(int))fault);
		trapflg[i] &= ~SIGMOD;
	FI
}

chktrap()
{
	/* check for traps */
	REG INT		i=MAXTRAP;
	REG STRING	t;

	trapnote &= ~TRAPSET;
	WHILE --i
	DO IF trapflg[i]&TRAPSET
	   THEN trapflg[i] &= ~TRAPSET;
		IF t=trapcom[i]
		THEN	INT	savxit=exitval;
			execexp(t,0);
			exitval=savxit; exitset();
		FI
	   FI
	OD
}
