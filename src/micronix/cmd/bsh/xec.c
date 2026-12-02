#
/*
 * UNIX shell
 *
 * S. R. Bourne
 * Bell Telephone Laboratories
 *
 */

#include	"defs.h"
/*
 * The ctype test this file uses.  The full ctype.h defines the whole
 * two-table interface; this file references only digit().
 */
#define T_DIG	010
#define digit(c)	(((c)&QUOTE)==0 ANDF _ctype2[c]&(T_DIG))
#include "name.h"

/*
 * Externs used by this file.  They used to live in defs.h;
 * keeping them here leaves pass0's fixed header cost out of the
 * files that do not need them.
 */
extern UFD		output;
extern INT		ioset;
extern IOPTR		iotemp;		/* files to be deleted sometime */
extern INT		dolc;
extern STRING		*dolv;
extern DOLPTR		argfor;
extern ARGPTR		gchain;
extern MSG		colon;
extern NAMNOD		homenod;
extern STRING		dolladr;
extern STRING		pcsadr;
extern MSG		devnull;
extern INT		flags;
extern STRING		trapcom[];
extern VOID		joblist(void);
extern VOID		jobfg(INT);
extern VOID		jobbg(INT);
extern INT		exitval;
extern BOOL		execbrk;
extern INT		loopcnt;
extern INT		breakcnt;
extern MSG		notfound;
extern MSG		badtrap;
extern MSG		baddir;
extern MSG		badshift;
extern MSG		illegal;
extern MSG		execpmsg;
#include	"sym.h"
#include	<sys/times.h>

/*
 * Functions and memory externs used by this file.  The
 * headers now carry only macros and constants.
 */
VOID		printnam(NAMPTR);
int prl(L_INT);
int prn(INT);
VOID		prs(STRING);
VOID		setargs(STRING []);
int namscan(VOID (*)());
STRING		*scan(INT);
int exitsh(INT);
VOID		setname(STRING, INT);
STKPTR		savstak(void);
extern char	_ctype2[];
INT		umask(INT);
VOID		await(INT);
STRING		getpath(STRING);
int clrsig(INT);
int setlist(REG ARGPTR, INT);
DOLPTR		useargs(void);
int rename(REG INT, REG INT);
VOID		post(INT);
int assign(NAMPTR, STRING);
int getsig(int);
STRING		macro(STRING);
NAMPTR		lookup(REG STRING);
int failed(STRING, STRING);
STRING		mactrim(STRING);
int assnum(STRING *, INT);
TREPTR		cmd(REG INT, INT);
int ignsig(int);
INT		any(CHAR, STRING);	/* string.c: c in s */
int initf(UFD);
int error(STRING);
int estabf(REG STRING);
VOID		printflg(REG NAMPTR);
VOID		prc(CHAR);
int execexp(STRING, UFD);

/* the library header costs c0 heap in a 64K process; name what this file calls */
extern unsigned int alarm(unsigned int);
int times(struct tms *);
extern int chdir(char *);
extern int close(int);
extern int dup(int);
extern int pause(void);
extern short signal(int, short);

LOCAL INT	parent;

struct sysnod	commands[];



/* ========	command execution	========*/



/* prototypes for functions defined below */
int replace(REG STRING *, STRING);
int execexp(STRING, UFD);
INT cf(REG STRING, REG STRING);
INT getarg(COMPTR);
INT options(INT, STRING *);
INT pathopen(REG STRING, REG STRING);
INT readvar(STRING *);
VOID execa(STRING []);
VOID initio(IOPTR);
VOID tdystak(REG STKPTR);
int builtin(void);
int chkopen(STRING);
int chkpipe(INT *);
int exitsh(INT);
int freeargs(DOLPTR);
int gmatch(REG STRING, REG STRING);
int push(FILE);
int stoi(STRING);
int syslook(STRING, SYSTAB);
int trim(STRING);
execute(argt, execflg, pf1, pf2)
	TREPTR		argt;
	INT		*pf1, *pf2;
{
	/* `stakbot' is preserved by this routine */
	REG TREPTR	t;
	STKPTR		sav=savstak();

	sigchk();

	IF (t=argt) ANDF execbrk==0
	THEN	REG INT		treeflgs;
		INT		oldexit, type;
		REG STRING	*com;

		treeflgs = t->tretyp; type = treeflgs&COMMSK;
		oldexit=exitval; exitval=0;

		SWITCH type IN

		case TCOM:
			BEGIN
			STRING		a1;
			INT		argn, internal;
			ARGPTR		schain=gchain;
			IOPTR		io=t->treio;
			gchain=0;
			argn = getarg(t);
			com=scan(argn);
			a1=com[1]; gchain=schain;

			IF (internal=syslook(com[0],commands)) ORF argn==0
			THEN	setlist(((COMPTR)t)->comset, 0);
			FI

			IF argn ANDF (flags&noexec)==0
			THEN	/* print command if execpr */
				IF flags&execpr
				THEN	argn=0;	prs(execpmsg);
					WHILE com[argn]!=ENDARGS
					DO prs(com[argn++]); blank() OD
					newline();
				FI

				SWITCH internal IN

				case SYSDOT:
					IF a1
					THEN	REG INT		f;
	
						IF (f=pathopen(getpath(a1), a1)) < 0
						THEN failed(a1,notfound);
						ELSE execexp(0,f);
						FI
					FI
					break;
	
				case SYSTIMES:
					{
					struct tms	t;

					times(&t);
					prl(t.tms_cutime); blank();
					prl(t.tms_cstime); newline();
					}
					break;

				case SYSEXIT:
					exitsh(a1?stoi(a1):oldexit);
	
				case SYSNULL:
					io=0;
					break;
	
				case SYSCONT:
					execbrk = -loopcnt; break;
	
				case SYSBREAK:
					IF (execbrk=loopcnt) ANDF a1
					THEN breakcnt=stoi(a1);
					FI
					break;
	
				case SYSTRAP:
					IF a1
					THEN	BOOL	clear;
						IF (clear=digit(*a1))==0
						THEN	++com;
						FI
						WHILE *++com
						DO INT	i;
						   IF (i=stoi(*com))>=MAXTRAP ORF i<MINTRAP
						   THEN	failed(*com,badtrap);
						   ELIF clear
						   THEN	clrsig(i);
						   ELSE	replace(&trapcom[i],a1);
							IF *a1
							THEN	getsig(i);
							ELSE	ignsig(i);
							FI
						   FI
						OD
					ELSE	/* print out current traps */
						INT		i;
	
						FOR i=0; i<MAXTRAP; i++
						DO IF trapcom[i]
						   THEN	prn(i); prs(colon); prs(trapcom[i]); newline();
						   FI
						OD
					FI
					break;
	
				case SYSEXEC:
					com++;
					initio(io); ioset=0; io=0;
					IF a1==0 THEN break FI
	
				case SYSLOGIN:
					flags |= forked;
					oldsigs(); execa(com); done();
	
				case SYSCD:
					IF (a1==0 ANDF (a1=homenod.namval)==0) ORF chdir(a1)<0
					THEN	failed(a1,baddir);
					FI
					break;
	
				case SYSSHFT:
					IF dolc<1
					THEN	error(badshift);
					ELSE	dolv++; dolc--;
					FI
					assnum(&dolladr, dolc);
					break;
	
				case SYSWAIT:
					await(-1);
					break;
	
				case SYSREAD:
					exitval=readvar(&com[1]);
					break;

/*
				case SYSTST:
					exitval=testcmd(com);
					break;
*/

				case SYSSET:
					IF a1
					THEN	INT	argc;
						argc = options(argn,com);
						IF argc>1
						THEN	setargs(com+argn-argc);
						FI
					ELIF ((COMPTR)t)->comset==0
					THEN	/*scan name chain and print*/
						namscan(printnam);
					FI
					break;
	
				case SYSXPORT:
					exitval=N_EXPORT;
	
					IF a1
					THEN	WHILE *++com
						DO IF any('=', *com)
						   THEN setname(*com, exitval);
						   ELSE attrib(lookup(*com), exitval);
						   FI
						OD
					ELSE	namscan(printflg);
					FI
					exitval=0;
					break;
	
				case SYSEVAL:
					IF a1
					THEN	execexp(a1,&com[2]);
					FI
					break;

                                case SYSUMASK:
                                        if (a1) {
                                                int c, i;
                                                i = 0;
                                                while ((c = *a1++) >= '0' &&
                                                        c <= '7')
                                                        i = (i << 3) + c - '0';
                                                umask(i);
                                        } else {
                                                int i, j;
                                                umask(i = umask(0));
                                                prc('0');
                                                for (j = 6; j >= 0; j -= 3)
                                                        prc(((i>>j)&07) + '0');
                                                newline();
                                        }
                                        break;

				case SYSJOBS:
					joblist();
					break;

				case SYSFG:
					IF a1
					THEN	jobfg(stoi(a1));
					ELSE	prs("fg: job id required");
						newline();
						exitval = 1;
					FI
					break;

				case SYSBG:
					IF a1
					THEN	jobbg(stoi(a1));
					ELSE	prs("bg: job id required");
						newline();
						exitval = 1;
					FI
					break;
	
				default:
					internal=builtin(argn,com);
	
				ENDSW

				IF internal
				THEN	IF io THEN error(illegal) FI
					chktrap();
					break;
				FI
			ELIF t->treio==0
			THEN	break;
			FI
			END
	
		case TFORK:
			IF execflg ANDF (treeflgs&(FAMP|FPOU))==0
			THEN	parent=0;
			ELSE	WHILE (parent=fork()) == -1
				DO sigchk(); alarm(10); pause() OD
			FI

			IF parent
			THEN	/* This is the parent branch of fork;    */
				/* it may or may not wait for the child. */
				IF treeflgs&FPRS ANDF flags&ttyflg
				THEN	prn(parent); newline();
				FI
				IF treeflgs&FPCL THEN closepipe(pf1) FI
				IF (treeflgs&(FAMP|FPOU))==0
				THEN	await(parent);
				ELIF (treeflgs&FAMP)==0
				THEN	post(parent);
				ELSE	assnum(&pcsadr, parent);
				FI

				chktrap();
				break;


			ELSE	/* this is the forked branch (child) of execute */
				flags |= forked; iotemp=0;
				postclr();
				settmp();

				/* Turn off INTR and QUIT if `FINT'  */
				/* Reset ramaining signals to parent */
				/* except for those `lost' by trap   */
				oldsigs();
				IF treeflgs&FINT
				THEN	signal(INTR,(void (*)(int))1); signal(QUIT,(void (*)(int))1);
				FI

				/* pipe in or out */
				IF treeflgs&FPIN
				THEN	rename(pf1[INPIPE],0);
					close(pf1[OTPIPE]);
				FI
				IF treeflgs&FPOU
				THEN	rename(pf2[OTPIPE],1);
					close(pf2[INPIPE]);
				FI

				/* default std input for & */
				IF treeflgs&FINT ANDF ioset==0
				THEN	rename(chkopen(devnull),0);
				FI

				/* io redirection */
				initio(t->treio);
				IF type!=TCOM
				THEN	execute(((FORKPTR)t)->forktre,1);
				ELIF com[0]!=ENDARGS
				THEN	setlist(((COMPTR)t)->comset,N_EXPORT);
					execa(com);
				FI
				done();
			FI

		case TPAR:
			rename(dup(2),output);
			execute(((PARPTR)t)->partre,execflg);
			done();

		case TFIL:
			BEGIN
			   INT pv[2]; chkpipe(pv);
			   IF execute(((LSTPTR)t)->lstlef, 0, pf1, pv)==0
			   THEN	execute(((LSTPTR)t)->lstrit, execflg, pv, pf2);
			   ELSE	closepipe(pv);
			   FI
			END
			break;

		case TLST:
			execute(((LSTPTR)t)->lstlef,0);
			execute(((LSTPTR)t)->lstrit,execflg);
			break;

		case TAND:
			IF execute(((LSTPTR)t)->lstlef,0)==0
			THEN	execute(((LSTPTR)t)->lstrit,execflg);
			FI
			break;

		case TORF:
			IF execute(((LSTPTR)t)->lstlef,0)!=0
			THEN	execute(((LSTPTR)t)->lstrit,execflg);
			FI
			break;

		case TFOR:
			BEGIN
			   NAMPTR	n = lookup(((FORPTR)t)->fornam);
			   STRING	*args;
			   DOLPTR	argsav=0;

			   IF ((FORPTR)t)->forlst==0
			   THEN    args=dolv+1;
				   argsav=useargs();
			   ELSE	   ARGPTR	schain=gchain;
				   gchain=0;
				   trim((args=scan(getarg(((FORPTR)t)->forlst)))[0]);
				   gchain=schain;
			   FI
			   loopcnt++;
			   WHILE *args!=ENDARGS ANDF execbrk==0
			   DO	assign(n,*args++);
				execute(((FORPTR)t)->fortre,0);
				IF execbrk<0 THEN execbrk=0 FI
			   OD
			   IF breakcnt THEN breakcnt-- FI
			   execbrk=breakcnt; loopcnt--;
			   argfor=freeargs(argsav);
			END
			break;

		case TWH:
		case TUN:
			BEGIN
			   INT		i=0;

			   loopcnt++;
			   WHILE execbrk==0 ANDF (execute(((WHPTR)t)->whtre,0)==0)==(type==TWH)
			   DO i=execute(((WHPTR)t)->dotre,0);
			      IF execbrk<0 THEN execbrk=0 FI
			   OD
			   IF breakcnt THEN breakcnt-- FI
			   execbrk=breakcnt; loopcnt--; exitval=i;
			END
			break;

		case TIF:
			IF execute(((IFPTR)t)->iftre,0)==0
			THEN	execute(((IFPTR)t)->thtre,execflg);
			ELSE	execute(((IFPTR)t)->eltre,execflg);
			FI
			break;

		case TSW:
			BEGIN
			   REG REGPTR	rp;
			   REG STRING	r = mactrim(((SWPTR)t)->swarg);
			   rp=((SWPTR)t)->swlst;
			   WHILE rp
			   DO	ARGPTR		rex=rp->regptr;
				WHILE rex
				DO	REG STRING	s;
					IF gmatch(r,s=macro(rex->argval)) ORF (trim(s), eq(r,s))
					THEN	execute(rp->regcom,0);
						rp=0; break;
					ELSE	rex=rex->argnxt;
					FI
				OD
				IF rp THEN rp=rp->regnxt FI
			   OD
			END
			break;
		ENDSW
		exitset();
	FI

	sigchk();
	tdystak(sav);
	return(exitval);
}


execexp(s,f)
	STRING		s;
	UFD		f;
{
	FILEBLK		fb;
	push(&fb);
	IF s
	THEN	estabf(s); fb.feval=f;
	ELIF f>=0
	THEN	initf(f);
	FI
	execute(cmd(NL, NLFLG|MTFLG),0);
	pop();
}
