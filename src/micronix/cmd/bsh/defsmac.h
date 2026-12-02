#ifndef BSH_DEFSMAC_H
#define BSH_DEFSMAC_H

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



/* result type declarations */
#define alloc malloc
#ifdef	MICRONIX1
#else
#endif

#define attrib(n,f)	(n->namflg |= f)
#define round(a,b)	(((int)((ADR(a)+b)-1))&~((b)-1))
#define closepipe(x)	(close(x[INPIPE]), close(x[OTPIPE]))
#define eq(a,b)		(cf(a,b)==0)
#define max(a,b)	((a)>(b)?(a):(b))
#define assert(x)	;

/* temp files and io */

/* substitution */

/* stack */
#define		BLK(x)	((BLKPTR)(x))
#define		BYT(x)	((BYTPTR)(x))
#define		STK(x)	((STKPTR)(x))
#define		ADR(x)	((char*)(x))

/* stak stuff */

/* string constants */

/* name tree and words */

/* prompting */

/* built in names */

/* special names */


/* names always present */

/* transput */
#define		TMPNAM 7
#define input	(standin->fdes)
#define eof	(standin->feof)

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

/* error exits from various parts of shell */

/* fault handling */

#define MINTRAP	0
#define MAXTRAP	17

#define INTR	2
#define QUIT	3
#define BKGND	6
#define MEMF	11
#define ALARM	14
#define KILL	15


/*
 * The line that made the command now running, kept for the name a
 * detached job will be listed under.  readc() copies it as it is read,
 * up to the first newline, and jobsnap says whether it is still
 * collecting.
 */
#define JOBNM	64


/* name tree and words */

/* execflgs */

/* messages */



/* cross-file entry points */

#endif
