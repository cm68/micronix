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
#include "stak.h"
#include "name.h"
extern FILE		standin;

/*
 * Externs used by this file.  They used to live in defs.h;
 * keeping them here leaves pass0's fixed header cost out of the
 * files that do not need them.
 */
extern MSG		nullstr;
extern NAMNOD		fngnod;
extern NAMNOD		ifsnod;
extern NAMNOD		homenod;
extern NAMNOD		mailnod;
extern NAMNOD		pathnod;
extern NAMNOD		ps1nod;
extern NAMNOD		ps2nod;
extern INT		flags;
extern STRING		*environ;
extern CHAR		numbuf[];
extern MSG		export;
extern MSG		notid;

/*
 * Functions and memory externs used by this file.  The
 * headers now carry only macros and constants.
 */
extern STKPTR		stakbot;
VOID		prs(STRING);
INT		nextc(CHAR);		/* word.c: one character, byte-wide */
STRING		movstr(REG STRING, REG STRING);
extern STKPTR		staktop;
extern char	_ctype1[];
extern char	_ctype2[];
void *getstak(INT);
int failed(STRING, STRING);
STRING		mactrim(STRING);
void *alloc(POS);
INT		any(CHAR, STRING);	/* string.c: c in s */
int initf(UFD);
VOID		prc(CHAR);
VOID		printnam(NAMPTR);
VOID		exname(REG NAMPTR);
STRING		make(STRING);
int namscan(VOID (*)());
VOID		setname(STRING, INT);
VOID		getenv();
int setlist(REG ARGPTR, INT);
int assign(NAMPTR, STRING);
NAMPTR		lookup(REG STRING);
int assnum(STRING *, INT);
STRING		*setenv(void);
VOID		printflg(REG NAMPTR);

/* the library header costs c0 heap in a 64K process; name what this file calls */
extern long lseek(unsigned char, long, int);
extern int dup(int);
VOID free(BLKPTR);

/* the library header costs c0 heap in a 64K process; name what this file calls */
VOID free(BLKPTR);


PROC BOOL	chkid(STRING);


/* literals, not the MSG variables: an initializer naming a global's
   value needs an indirect relocation this compiler does not emit, and
   a null namid leaves the node unreachable by lookup() */
NAMNOD	ps2nod	= {	NIL,		NIL,		"PS2"},
	fngnod	= {	NIL,		NIL,		"FILEMATCH"},
	pathnod = {	NIL,		NIL,		"PATH"},
	ifsnod	= {	NIL,		NIL,		"IFS"},
	ps1nod	= {	&pathnod,	&ps2nod,	"PS1"},
	homenod = {	&fngnod,	&ifsnod,	"HOME"},
	mailnod = {	&homenod,	&ps1nod,	"MAIL"};

NAMPTR		namep = &mailnod;


/* ========	variable and string handling	======== */


/* prototypes for functions defined below */
int assign(NAMPTR, STRING);
LOCAL VOID namwalk(REG NAMPTR);
INT cf(REG STRING, REG STRING);
INT length(STRING);
int initf(UFD);
int itos(int);
int push(FILE);
NAMPTR lookup(REG STRING);
STRING make(STRING);
VOID setname(STRING, INT);
syslook(w,syswds)
	STRING		w;
	SYSTAB		syswds;
{
	REG CHAR	first;
	REG STRING	s;
	REG SYSPTR	syscan;

	syscan=syswds; first = *w;

	WHILE s=syscan->sysnam
	DO  IF first == *s
		ANDF eq(w,s)
	    THEN return(syscan->sysval);
	    FI
	    syscan++;
	OD
	return(0);
}

setlist(arg,xp)
	REG ARGPTR	arg;
	INT		xp;
{
	WHILE arg
	DO REG STRING	s=mactrim(arg->argval);
	   setname(s, xp);
	   arg=arg->argnxt;
	   IF flags&execpr
	   THEN prs(s);
		IF arg THEN blank(); ELSE newline(); FI
	   FI
	OD
}

VOID	setname(argi, xp)
	STRING		argi;
	INT		xp;
{
	REG STRING	argscan=argi;
	REG NAMPTR	n;

	IF letter(*argscan)
	THEN	WHILE alphanum(*argscan) DO argscan++ OD
		IF *argscan=='='
		THEN	*argscan = 0;
			n=lookup(argi);
			*argscan++ = '=';
			attrib(n, xp);
			IF xp&N_ENVNAM
			THEN	n->namenv = n->namval = argscan;
			ELSE	assign(n, argscan);
			FI
			return;
		FI
	FI
	failed(argi,notid);
}

replace(a, v)
	REG STRING	*a;
	STRING		v;
{
	free(*a); *a=make(v);
}

dfault(n,v)
	NAMPTR		n;
	STRING		v;
{
	IF n->namval==0
	THEN	assign(n,v)
	FI
}

assign(n,v)
	NAMPTR		n;
	STRING		v;
{
	replace(&n->namval,v);
}

INT	readvar(names)
	STRING		*names;
{
	FILEBLK		fb;
	REG FILE	f = &fb;
	REG CHAR	c;
	REG INT		rc=0;
	NAMPTR		n=lookup(*names++); /* done now to avoid storage mess */
	STKPTR		rel=relstak();

	push(f); initf(dup(0));
	IF lseek(0,0L,1)==-1
	THEN	f->fsiz=1;
	FI

	LOOP	c=nextc(0);
		IF (*names ANDF any(c, ifsnod.namval)) ORF eolchar(c)
		THEN	zerostak();
			assign(n,absstak(rel)); setstak(rel);
			IF *names
			THEN	n=lookup(*names++);
			ELSE	n=0;
			FI
			IF eolchar(c)
			THEN	break;
			FI
		ELSE	pushstak(c);
		FI
	POOL
	WHILE n
	DO assign(n, nullstr);
	   IF *names THEN n=lookup(*names++); ELSE n=0; FI
	OD

	IF eof THEN rc=1 FI
	lseek(0, (long)(f->fnxt-f->fend), 1);
	pop();
	return(rc);
}

assnum(p, i)
	STRING		*p;
	INT		i;
{
	itos(i); replace(p,numbuf);
}

STRING	make(v)
	STRING		v;
{
	REG STRING	p;

	IF v
	THEN	movstr(v,p=alloc(length(v)));
		return(p);
	ELSE	return(0);
	FI
}


NAMPTR		lookup(nam)
	REG STRING	nam;
{
	REG NAMPTR	nscan=namep;
	REG NAMPTR	*prev;
	INT		LR;

	IF !chkid(nam)
	THEN	failed(nam,notid);
	FI
	WHILE nscan
	DO	IF (LR=cf(nam,nscan->namid))==0
		THEN	return(nscan);
		ELIF LR<0
		THEN	prev = &(nscan->namlft);
		ELSE	prev = &(nscan->namrgt);
		FI
		nscan = *prev;
	OD

	/* add name node */
	nscan=alloc(sizeof *nscan);
	nscan->namlft=nscan->namrgt=NIL;
	nscan->namid=make(nam);
	nscan->namval=0; nscan->namflg=N_DEFAULT; nscan->namenv=0;
	return(*prev = nscan);
}

LOCAL BOOL	chkid(nam)
	STRING		nam;
{
	REG CHAR *	cp=nam;

	IF !letter(*cp)
	THEN	return(FALSE);
	ELSE	WHILE *++cp
		DO IF !alphanum(*cp)
		   THEN	return(FALSE);
		   FI
		OD
	FI
	return(TRUE);
}

LOCAL VOID (*namfn)(NAMPTR);
namscan(fn)
	VOID		(*fn)();
{
	namfn=fn;
	namwalk(namep);
}

LOCAL VOID	namwalk(np)
	REG NAMPTR	np;
{
	IF np
	THEN	namwalk(np->namlft);
		(*namfn)(np);
		namwalk(np->namrgt);
	FI
}

VOID	printnam(n)
	NAMPTR		n;
{
	REG STRING	s;

	sigchk();
	IF s=n->namval
	THEN	prs(n->namid);
		prc('='); prs(s);
		newline();
	FI
}

LOCAL STRING	staknam(n)
	REG NAMPTR	n;
{
	REG STRING	p;

	p=movstr(n->namid,staktop);
	p=movstr("=",p);
	p=movstr(n->namval,p);
	return(getstak(p+1-ADR(stakbot)));
}

VOID	exname(n)
	REG NAMPTR	n;
{
	IF n->namflg&N_EXPORT
	THEN	free(n->namenv);
		n->namenv = make(n->namval);
	ELSE	free(n->namval);
		n->namval = make(n->namenv);
	FI
}

VOID	printflg(n)
	REG NAMPTR		n;
{
	IF n->namflg&N_EXPORT
	THEN	prs(export); blank();
		prs(n->namid); newline();
	FI
}

VOID	getenv()
{
	REG STRING	*e=environ;

	WHILE *e
	DO setname(*e++, N_ENVNAM) OD
}

LOCAL INT	namec;

VOID	countnam(n)
	NAMPTR		n;
{
	namec++;
}

LOCAL STRING 	*argnam;

VOID	pushnam(n)
	NAMPTR		n;
{
	IF n->namval
	THEN	*argnam++ = staknam(n);
	FI
}

STRING	*setenv()
{
	REG STRING	*er;

	namec=0;
	namscan(countnam);
	argnam = er = getstak(namec*BYTESPERWORD+BYTESPERWORD);
	namscan(pushnam);
	*argnam++ = 0;
	return(er);
}
