#
/*
 * UNIX shell
 *
 * S. R. Bourne
 * Bell Telephone Laboratories
 *
 */

#include	"mac.h"
#include	"minmode.h"
#include	"defsmac.h"
#include	"name.h"
#include "brkincr.h"
#include <setjmp.h>

/*
 * Externs used by this file.  They used to live in defs.h;
 * keeping them here leaves pass0's fixed header cost out of the
 * files that do not need them.
 */
extern UFD		output;
extern IOPTR		iopend;		/* documents waiting to be read at NL */
extern INT		dolc;
extern STRING		*dolv;
extern MSG		readmsg;
extern MSG		nullstr;
extern MSG		sptbnl;
extern MSG		stdprompt;
extern MSG		supprompt;
extern MSG		profile;
extern MSG		loginprof;
extern NAMNOD		ifsnod;
extern NAMNOD		mailnod;
extern NAMNOD		pathnod;
extern NAMNOD		ps1nod;
extern NAMNOD		ps2nod;
extern STRING		cmdadr;
extern STRING		dolladr;
extern STRING		pidadr;
extern MSG		defpath;
extern CHAR		tmpout[];
extern STRING		tmpnam;
extern INT		serial;
extern FILE		standin;
extern INT		peekc;
extern STRING		comdiv;
extern INT		flags;
extern jmp_buf		subshell;
extern jmp_buf		errshell;
extern BLKPTR		bloktop;
extern BOOL		trapnote;
extern BOOL		backnote;
extern CHAR		jobline[JOBNM];
extern INT		joblinep;
extern BOOL		jobsnap;
extern CHAR		numbuf[];
extern INT		loopcnt;
extern INT		breakcnt;
extern MSG		mailmsg;
extern BYTPTR	end;
#include	"dup.h"
#include	"sym.h"
#include	"timeout.h"
#include	<sys/fs.h>
#include	<sys/stat.h>

/*
 * Functions and memory externs used by this file.  The
 * headers now carry only macros and constants.
 */
VOID		prs(STRING);
STRING		movstr(REG STRING, REG STRING);
char		*sbrk();
VOID		getenv();
VOID		addblok(POS);
int assnum(STRING *, INT);
TREPTR		cmd(REG INT, INT);
int ignsig(int);
int initf(UFD);
int estabf(REG STRING);
INT		dup2(REG INT, REG INT);
VOID		chkpr(char);		/* main.c: the character is byte-wide */

/* the library header costs c0 heap in a 64K process; name what this file calls */
extern unsigned int alarm(unsigned int);
extern int close(int);
extern int dup(int);
extern int getpid(void);
extern int getuid(void);
extern int gtty(int, char *);
extern char *sbrk(int);
extern int stat(char *, char *);

UFD		output = 2;
LOCAL BOOL	beenhere = FALSE;
CHAR		tmpout[20] = "/tmp/sh-";
FILEBLK		stdfile;
FILE		standin = &stdfile;


PROC VOID	exfile(BOOL);





/* prototypes for functions defined below */
VOID tdystak(REG STKPTR);
int dfault(NAMPTR, STRING);
int Ldup(REG INT, REG INT);
INT options(INT, STRING *);
INT pathopen(REG STRING, REG STRING);
int assnum(STRING *, INT);
int chkopen(STRING);
int execute(TREPTR, int, INT *, INT *);
int ignsig(int);
int initf(UFD);
int itos(int);
int setbrk(int);
main(c, v)
	INT		c;
	STRING		v[];
{
	/* initialise storage allocation */
	stdsigs();
	end=sbrk(0);
	/* the arena keeps its busy bit in the low address bit */
	IF (UINT)end&1 THEN end=(STRING)sbrk(1)+1 FI
	bloktop=BLK(end);
	setbrk(BRKINCR);
	addblok((POS)0);

	/* set names from userenv */
	getenv();

	/* look for options */
	dolc=options(c,v);
	IF dolc<2 THEN flags |= stdflg FI
	IF (flags&stdflg)==0
	THEN	dolc--;
	FI
	dolv=v+c-dolc; dolc--;

	/* return here for shell file execution */
	setjmp(subshell);

	/* number of positional parameters */
	assnum(&dolladr,dolc);
	cmdadr=dolv[0];

	/* set pidname */
	assnum(&pidadr, getpid());

	/* set up temp file names */
	settmp();

	/* default ifs */
	dfault(&ifsnod, sptbnl);

	/*
	 * PATH starts at the shell's default and is exported, so a
	 * program the shell runs sees the same search path it does.
	 * Without this the shell used defpath internally but handed its
	 * children no PATH at all.
	 */
	dfault(&pathnod, defpath);
	pathnod.namflg |= N_EXPORT;

	IF (beenhere++)==FALSE
	THEN	/*
		 * A login shell reads the system's .login, which is where
		 * the micronix login setup has always lived, and then the
		 * Bourne .profile.  The old shell also read .sh; that one
		 * is csh in style and is not read here.
		 */
		IF *cmdadr=='-'
		THEN	IF (input=pathopen(nullstr, loginprof))>=0
			THEN	exfile(0); flags &= ~ttyflg;
			FI
			IF (input=pathopen(nullstr, profile))>=0
			THEN	exfile(0); flags &= ~ttyflg;
			FI
		FI

		/* open input file if specified */
		IF comdiv
		THEN	estabf(comdiv); input = -1;
		ELSE	input=((flags&stdflg) ? 0 : chkopen(cmdadr));
			comdiv--;
		FI
	ELSE
	FI

	exfile(0);
	done();
}

LOCAL VOID	exfile(prof)
BOOL		prof;
{
	REG L_INT	mailtime = 0;
	REG INT		userid;
	struct stat	statb;

	/* move input */
	IF input>0
	THEN	Ldup(input,INIO);
		input=INIO;
	FI

	/* move output to safe place */
	IF output==2
	THEN	Ldup(dup(2),OTIO);
		output=OTIO;
	FI

	userid=getuid();

	/* decide whether interactive */
	IF (flags&intflg) ORF ((flags&oneflg)==0 ANDF gtty(output,&statb)==0 ANDF gtty(input,&statb)==0)
	THEN	dfault(&ps1nod, (userid?stdprompt:supprompt));
		dfault(&ps2nod, readmsg);
		flags |= ttyflg|prompt; ignsig(KILL);
	ELSE	flags |= prof; flags &= ~prompt;
	FI

	IF setjmp(errshell) ANDF prof
	THEN	close(input); return;
	FI

	/* error return here */
	loopcnt=breakcnt=peekc=0; iopend=0;
	IF input>=0 THEN initf(input) FI

	/* command loop */
	LOOP	tdystak(0);
		stakchk(); /* may reduce sbrk */
		exitset();
		IF (flags&prompt) ANDF standin->fstak==0 ANDF !eof
		THEN	IF mailnod.namval
			    ANDF stat(mailnod.namval,&statb)>=0 ANDF (statb.st_size0|statb.st_size1)
			    ANDF (statb.st_mtime != mailtime)
			    ANDF mailtime
			THEN	prs(mailmsg)
			FI
			mailtime=statb.st_mtime;
			prs(ps1nod.namval); alarm(TIMEOUT); flags |= waiting;
		FI

		/*
		 * A ^Z typed at the prompt must not look like one that
		 * interrupted a command, and the line about to be read is
		 * the name a detached job will be given.  The snapshot
		 * starts before the first character is fetched: readc()
		 * below takes it, and the parser then sees it again
		 * through peekc.
		 */
		backnote=0;
		joblinep=0; jobline[0]=0; jobsnap=1;
		trapnote=0; peekc=readc();
		IF eof
		THEN	return;
		FI
		alarm(0); flags &= ~waiting;
		execute(cmd(NL,MTFLG),0);
		jobsnap=0;
		eof |= (flags&oneflg);
	POOL
}

chkpr(eor)
char eor;
{
	IF (flags&prompt) ANDF standin->fstak==0 ANDF eor==NL
	THEN	prs(ps2nod.namval);
	FI
}

settmp()
{
	itos(getpid()); serial=0;
	tmpnam=movstr(numbuf,&tmpout[TMPNAM]);
}

Ldup(fa, fb)
	REG INT		fa, fb;
{
	dup2(fa, fb);
	close(fa);
}
