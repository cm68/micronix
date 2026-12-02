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
#include "sig.h"

/*
 * Externs used by this file.  They used to live in defs.h;
 * keeping them here leaves pass0's fixed header cost out of the
 * files that do not need them.
 */
extern STRING	histsrc;		/* the line readc is to serve */
extern IOPTR		iopend;		/* documents waiting to be read at NL */
extern struct sysnod reserved[];
extern INT		wdval;
extern INT		wdnum;
extern ARGPTR		wdarg;
extern INT		wdset;
extern BOOL		reserv;
extern FILE		standin;
extern INT		peekc;
extern INT		flags;
extern BOOL		trapnote;
extern CHAR		jobline[JOBNM];
extern INT		joblinep;
extern BOOL		jobsnap;
#include	"sym.h"

/*
 * Functions and memory externs used by this file.  The
 * headers now carry only macros and constants.
 */
STKPTR		locstak(void);
INT		histread(FILE);		/* history.c: read and expand one line */
VOID		chkpr(char);		/* main.c: the character is byte-wide */
void *endstak(REG STRING);
extern char	_ctype1[];
extern char	_ctype2[];
int estabf(REG STRING);
VOID		prc(CHAR);
INT		nextc(CHAR);		/* word.c: one character, byte-wide */

/* the library header costs c0 heap in a 64K process; name what this file calls */
extern int close(int);
extern int read(int, char *, int);


/* ========	character handling for command lines	========*/



/* prototypes for functions defined below */
int copy(IOPTR);
int estabf(REG STRING);
int syslook(STRING, SYSTAB);
word()
{
	REG CHAR	c, d;
	REG CHAR	*argp=locstak()+BYTESPERWORD;
	REG ARGPTR	ap;
	INT		alpha=1;

	wdnum=0; wdset=0;

	WHILE (c=nextc(0), space(c)) DONE

	IF c=='#' ANDF ((flags&prompt)==0 ORF ((flags&ttyflg) ANDF
	    standin->fstak!=0))
	THEN	WHILE (c=readc()) ANDF c!=NL DONE
	FI

	IF !eofmeta(c)
	THEN	REP	IF c==LITERAL
			THEN	*argp++=(DQUOTE);
				WHILE (c=readc()) ANDF c!=LITERAL
				DO *argp++=(c|QUOTE); chkpr(c) OD
				*argp++=(DQUOTE);
			ELSE	*argp++=(c);
				IF c=='=' THEN wdset |= alpha FI
				IF !alphanum(c) THEN alpha=0 FI
				IF qotchar(c)
				THEN	d=c;
					WHILE (*argp++=(c=nextc(d))) ANDF c!=d
					DO chkpr(c) OD
				FI
			FI
		PER (c=nextc(0), !eofmeta(c)) DONE
		argp=endstak(argp); ap=(ARGPTR)argp;
		IF !letter(ap->argval[0]) THEN wdset=0 FI

		peekc=c|MARK;
		IF ap->argval[1]==0 ANDF (d=ap->argval[0], digit(d)) ANDF (c=='>' ORF c=='<')
		THEN	word(); wdnum=d-'0';
		ELSE	/*check for reserved words*/
			IF reserv==FALSE ORF (wdval=syslook(ap->argval,reserved))==0
			THEN	wdarg=ap; wdval=0;
			FI
		FI

	ELIF dipchar(c)
	THEN	d=nextc(0);
		IF d==c
		THEN	wdval = c|SYMREP;
		ELSE	peekc = d|MARK; wdval = c;
		FI
	ELSE	IF (wdval=c)==EOF
		THEN	wdval=EOFSYM;
		FI
		IF iopend ANDF eolchar(c)
		THEN	copy(iopend); iopend=0;
		FI
	FI
	reserv=FALSE;
	return(wdval);
}

nextc(quote)
	CHAR		quote;
{
	REG CHAR	c, d;
	IF (d=readc())==ESCAPE
	THEN	IF (c=readc())==NL
		THEN	chkpr(NL); d=nextc(quote);
		ELIF quote ANDF c!=quote ANDF !escchar(c)
		THEN	peekc=c|MARK;
		ELSE	d = c|QUOTE;
		FI
	FI
	return(d);
}

readc()
{
	REG CHAR	c;
	REG INT		len;
	REG FILE	f;
	BOOL		peeked;

retry:
	peeked = 0;
	IF peekc
	THEN	c=peekc; peekc=0; peeked=1;
	ELIF (f=standin, f->fnxt!=f->fend)
	THEN	IF (c = *f->fnxt++)==0
		THEN	IF f->feval
			THEN	IF estabf(*f->feval++)
				THEN	c=EOF;
				ELSE	c=SP;
				FI
			ELSE	goto retry; /* = c=readc(); */
			FI
		FI
		IF flags&readpr ANDF standin->fstak==0 THEN prc(c) FI
		IF c==NL THEN f->flin++ FI
	ELIF f->feof ORF f->fdes<0
	THEN	c=EOF; f->feof++;
	ELIF (len=readb())<=0
	THEN	close(f->fdes); f->fdes = -1; c=EOF; f->feof++;
	ELSE	IF histsrc
		THEN	f->fnxt = histsrc; f->fend = histsrc + len; histsrc = 0;
		ELSE	f->fend = (f->fnxt = f->fbuf)+len;
		FI
		goto retry;
	FI
	/*
	 * Keep the line that is being read for the name a detached job
	 * will be listed under.  This is the raw text, before quoting
	 * or expansion; it stops at the first newline, so a here
	 * document or a continuation does not become part of the name.
	 * A character put back with peekc has been recorded once already.
	 */
	IF jobsnap ANDF peeked==0
	THEN	IF c == NL
		THEN	jobsnap = 0;
			jobline[joblinep] = 0;
		ELIF joblinep < JOBNM-1
		THEN	IF (c & STRIP) >= SP ANDF (c & STRIP) != 0177
			THEN	IF (c & STRIP) != SP ORF joblinep
				THEN	jobline[joblinep++] = c & STRIP;
				FI
			FI
		FI
	FI
	return(c);
}

LOCAL	readb()
{
	REG FILE	f=standin;
	REG INT		len;

	/*
	 * A line typed at an interactive shell is read whole, so that
	 * history can be expanded on it before the parser sees a
	 * character.  A here document's body (iopend) and a pushed
	 * source (command substitution) are not command lines.
	 */
	IF (flags&ttyflg) ANDF (flags&prompt) ANDF f->fstak==0
	    ANDF f->fdes>=0 ANDF iopend==0
	THEN	return(histread(f));
	FI

	REP	IF trapnote&SIGSET THEN newline(); sigchk() FI
	PER (len=read(f->fdes,f->fbuf,f->fsiz))<0 ANDF trapnote DONE
	return(len);
}
