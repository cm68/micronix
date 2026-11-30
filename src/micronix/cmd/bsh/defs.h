#
/*
 *	UNIX shell
 */

/* error exits from various parts of shell */
#define ERROR	1
#define SYNBAD	2
#define SIGFAIL 3
#define SIGFLG	0200

/* command tree */
#define FPRS	020
#define FINT	040
#define FAMP	0100
#define FPIN	0400
#define FPOU	01000
#define FPCL	02000
#define FCMD	04000
#define COMMSK	017

#define TCOM	0
#define TPAR	1
#define TFIL	2
#define TLST	3
#define TIF	4
#define TWH	5
#define TUN	6
#define TSW	7
#define TAND	8
#define TORF	9
#define TFORK	10
#define TFOR	11

/* execute table */
#define SYSSET	1
#define SYSCD	2
#define SYSEXEC	3
#define SYSLOGIN 4
#define SYSTRAP	5
#define SYSEXIT	6
#define SYSSHFT 7
#define SYSWAIT	8
#define SYSCONT 9
#define SYSBREAK 10
#define SYSEVAL 11
#define SYSDOT	12
#define SYSTIMES 13
#define SYSXPORT 14
#define SYSNULL 15
#define SYSREAD 16
#define SYSTST	17
#define	SYSUMASK	18
#define SYSJOBS	19
#define SYSFG	20
#define SYSBG	21

/*
 * jobctl() operations, from include/sys/sys.h.  JOBSTOP and JOBTTYOUT
 * are also state bits; JOBCONT and JOBTTYIN clear them.
 */
#define JOBSTOP		01
#define JOBCONT		02
#define JOBTTYOUT	04
#define JOBTTYIN	010

/* used for input and output of shell */
#define INIO 10
#define OTIO 11

/*io nodes*/
#define USERIO	10
#define IOUFD	15
#define IODOC	16
#define IOPUT	32
#define IOAPP	64
#define IOMOV	128
#define IORDW	256
#define INPIPE	0
#define OTPIPE	1

/* arg list terminator */
#define ENDARGS	0

#include	<types.h>
#include	"mac.h"
#include	"mode.h"
#include	"name.h"


/* result type declarations */
#define alloc malloc
void *alloc(POS);
VOID		addblok(POS);
STRING		make(STRING);
STRING		movstr(REG STRING, REG STRING);
TREPTR		cmd(REG INT, INT);
TREPTR		makefork(INT, TREPTR);
NAMPTR		lookup(REG STRING);
VOID		setname(STRING, INT);
VOID		setargs(STRING []);
DOLPTR		useargs(void);
REAL		expr();
STRING		catpath(REG STRING, STRING);
STRING		getpath(STRING);
STRING		*scan(INT);
STRING		mactrim(STRING);
STRING		macro(STRING);
STRING		execs(STRING, REG STRING []);
VOID		await(INT);
VOID		post(INT);
VOID		exname(REG NAMPTR);
VOID		printnam(NAMPTR);
VOID		printflg(REG NAMPTR);
VOID		prs(STRING);
VOID		chkpr(char);		/* main.c: the character is byte-wide */
INT		nextc(CHAR);		/* word.c: one character, byte-wide */
INT		any(CHAR, STRING);	/* string.c: c in s */
INT		histread(FILE);		/* history.c: read and expand one line */
INT		histedit(FILE, char *, int);		/* edit.c: edit one terminal line */
INT		histcount(void);		/* history.c: the ring, for the editor */
INT		histfirst(void);
STRING		histevent(int);
extern STRING	histsrc;		/* the line readc is to serve */
VOID		prc(CHAR);
VOID		getenv();
STRING		*setenv(void);
#ifdef	MICRONIX1
VOID		dup2(REG INT, REG INT);
#else
INT		dup2(REG INT, REG INT);
#endif
INT		umask(INT);
char		*sbrk();

#define attrib(n,f)	(n->namflg |= f)
#define round(a,b)	(((int)((ADR(a)+b)-1))&~((b)-1))
#define closepipe(x)	(close(x[INPIPE]), close(x[OTPIPE]))
#define eq(a,b)		(cf(a,b)==0)
#define max(a,b)	((a)>(b)?(a):(b))
#define assert(x)	;

/* temp files and io */
extern UFD		output;
extern INT		ioset;
extern IOPTR		iotemp;		/* files to be deleted sometime */
extern IOPTR		iopend;		/* documents waiting to be read at NL */

/* substitution */
extern INT		dolc;
extern STRING		*dolv;
extern DOLPTR		argfor;
extern ARGPTR		gchain;

/* stack */
#define		BLK(x)	((BLKPTR)(x))
#define		BYT(x)	((BYTPTR)(x))
#define		STK(x)	((STKPTR)(x))
#define		ADR(x)	((char*)(x))

/* stak stuff */
#include	"stak.h"

/* string constants */
extern MSG		atline;
extern MSG		readmsg;
extern MSG		colon;
extern MSG		minus;
extern MSG		nullstr;
extern MSG		sptbnl;
extern MSG		unexpected;
extern MSG		endoffile;
extern MSG		synmsg;

/* name tree and words */
extern struct sysnod reserved[];
extern INT		wdval;
extern INT		wdnum;
extern ARGPTR		wdarg;
extern INT		wdset;
extern BOOL		reserv;

/* prompting */
extern MSG		stdprompt;
extern MSG		supprompt;
extern MSG		profile;
extern MSG		loginprof;

/* built in names */
extern NAMNOD		fngnod;
extern NAMNOD		ifsnod;
extern NAMNOD		homenod;
extern NAMNOD		mailnod;
extern NAMNOD		pathnod;
extern NAMNOD		ps1nod;
extern NAMNOD		ps2nod;

/* special names */
extern CHAR	flagadr[];
extern STRING		cmdadr;
extern STRING		exitadr;
extern STRING		dolladr;
extern STRING		pcsadr;
extern STRING		pidadr;

extern MSG		defpath;

/* names always present */
extern MSG		mailname;
extern MSG		homename;
extern MSG		pathname;
extern MSG		fngname;
extern MSG		ifsname;
extern MSG		ps1name;
extern MSG		ps2name;

/* transput */
extern CHAR		tmpout[];
extern STRING		tmpnam;
extern INT		serial;
#define		TMPNAM 7
extern FILE		standin;
#define input	(standin->fdes)
#define eof	(standin->feof)
extern INT		peekc;
extern STRING		comdiv;
extern MSG		devnull;

/* flags */
#define		noexec	01
#define		intflg	02
#define		prompt	04
#define		setflg	010
#define		errflg	020
#define		ttyflg	040
#define		forked	0100
#define		oneflg	0200
#define		waiting	01000
#define		stdflg	02000
#define		execpr	04000
#define		readpr	010000
#define		keyflg	020000
extern INT		flags;

/* error exits from various parts of shell */
#include	<setjmp.h>
extern jmp_buf		subshell;
extern jmp_buf		errshell;

/* fault handling */
#include	"brkincr.h"
extern POS		brkincr;
extern BLKPTR		bloktop;

#define MINTRAP	0
#define MAXTRAP	17

#define INTR	2
#define QUIT	3
#define BKGND	6
#define MEMF	11
#define ALARM	14
#define KILL	15
#define TRAPSET	2
#define SIGSET	4
#define SIGMOD	8

VOID		fault(REG INT);
extern BOOL		trapnote;
extern BOOL		backnote;
extern STRING		trapcom[];
extern BOOL		trapflg[];

/*
 * The line that made the command now running, kept for the name a
 * detached job will be listed under.  readc() copies it as it is read,
 * up to the first newline, and jobsnap says whether it is still
 * collecting.
 */
#define JOBNM	64
extern CHAR		jobline[JOBNM];
extern INT		joblinep;
extern BOOL		jobsnap;

extern VOID		joblist(void);
extern VOID		jobfg(INT);
extern VOID		jobbg(INT);
extern INT		kill();

/* name tree and words */
extern STRING		*environ;
extern CHAR		numbuf[];
extern MSG		export;

/* execflgs */
extern INT		exitval;
extern BOOL		execbrk;
extern INT		loopcnt;
extern INT		breakcnt;

/* messages */
extern MSG		mailmsg;
extern MSG		coredump;
extern MSG		badopt;
extern MSG		badparam;
extern MSG		badsub;
extern MSG		nospace;
extern MSG		notfound;
extern MSG		badtrap;
extern MSG		baddir;
extern MSG		badshift;
extern MSG		illegal;
extern MSG		execpmsg;
extern MSG		notid;
extern MSG		badcreate;
extern MSG		piperr;
extern MSG		badopen;
extern MSG		badnum;
extern MSG		arglist;
extern MSG		txtbsy;
extern MSG		toobig;
extern MSG		badexec;
extern MSG		notfound;
extern MSG		badfile;

extern BYTPTR	end;
extern INT	shmask;

#include	"ctype.h"

/* cross-file entry points */
int failed(STRING, STRING);
int error(STRING);
int setlist(REG ARGPTR, INT);
int execexp(STRING, UFD);
int prn(INT);
int prl(L_INT);
int assnum(STRING *, INT);
int namscan(VOID (*)());
int clrsig(INT);
int getsig(int);
int ignsig(int);
int assign(NAMPTR, STRING);
int estabf(REG STRING);
int initf(UFD);
int exitsh(INT);
int jobctl(int, int);
int rename(REG INT, REG INT);
int subst(INT, INT);
