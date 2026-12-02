/* SUPPORT.C - supporting functions for Mince

The seller of this software hereby disclaim any and all
guarantees and warranties, both express and implied.  No
liability of any form shall be assumed by the seller, nor shall
direct, consequential, or other damages be assumed by the seller.
Any user of this software uses it at his or her own risk.

Due to the ill-defined nature of "fitness for purpose" or similar
types of guarantees for this type of product, no fitness for any
purpose whatsoever is claimed or implied.

The physical medium upon which the software is supplied is
guaranteed for one year against any physical defect.  If it
should fail, return it to the seller, and a new physical medium
with a copy of the purchased software shall be sent.

The seller reserve the right to make changes, additions, and
improvements to the software at any time; no guarantee is made
that future versions of the software will be compatible with any
other version.

The parts of this disclaimer are severable and fault found in any
one part does not invalidate any other parts.

	Copyright (c) 1981 by Mark of the Unicorn
	Created for version two  9/16/80  JTL
	Updated to version three  1/7/80  JTL

	This file contains several useful subroutines that can be
generally used. */

#include "std.h"
#include "flags.h"
#ifndef IDRIS
#define IDRIS 0
#else
#define IDRIS 1
#endif
#ifndef UNIX
#define UNIX 0
#else
#define UNIX 1
#endif
#include	"mince.h"

IMPORT	PF		lfunct, functs[];
IMPORT	MRK		*tmark;
IMPORT	CBUFFER	buffs[];
IMPORT BUFF		*del_buff;
IMPORT	COUNT	arg, cbuff, stat_col, tabincr;

#ifdef BScrnMrk
IMPORT	MRK		scrnmarks[];
#endif

#ifdef Buff
IMPORT	TEXT	*cur_cptr;
#endif

#ifdef BIsStart
IMPORT	PIM		*cur_page;
IMPORT	BUFF	*cur_buff;
IMPORT	COUNT	cur_char, cur_plen;
#endif

ArgEcho(targ)		/* internal routine to display current argument */
	int targ;
{
	FAST int trow, tcol;
#ifdef SUSER
	IMPORT	COUNT	mhz, delaycnt;
	FAST	COUNT	cnt;
#endif

#ifdef SUSER
	if (targ==4)
		for (cnt=delaycnt*mhz; cnt>0; --cnt) if (TKbRdy()) return(FALSE);
#endif
	trow=TGetRow();
	tcol=TGetCol();
	Echo("Arg: ");
	itot(targ);
	TCLEOL();
	TSetPoint(trow,tcol);
	TForce();
	return(TRUE);
	}

int Ask(char *mesg)		/* Ask a yes/no question in the echo line */
{			/* Space or y or Y mean yes, anything else is no */
	char tchar;
	int yes;

	Echo(mesg);
	while (TRUE) {
		if (yes = ((/*TKbWait(),*/tchar=TGetKb())==' ' || ToUpper(tchar)=='Y'))
			break;
		if (tchar == BELL || tchar == DEL || tchar == BS ||
			ToUpper(tchar)=='N') break;
		TBell();
		}
	ClrEcho();
	return (yes);
	}

BlockMove(from,to)		/* move a block of characters between Point and
					   From to before To.  Assume Point is before From */
	FAST int from, to;
{
	FAST int tmp;

	while (BIsBefore(from)) {
		tmp=Buff();
		BSwapPnt(to);
		BInsert(tmp);
		BSwapPnt(to);
		BDelete(1);
		}
	}

change(old,new)		/* change old string into new */
	FAST char *old, *new;
{
	BMove(-strlen(old));
	BDelete(strlen(old));
	while (*new) BInsert(*new++);
	}

CheckMode(tmname)		/* see if there is a mode of this name */
	FAST char *tmname;
{
	/*LowCase(tmname);*/
#ifdef LARGE
	if (cmpstr(tmname, "c"))
		return('c');
	if (cmpstr(tmname,"save"))
		return('s');
#if	(IDRIS || UNIX)
	if (cmpstr(tmname,"wc"))
		return('w');
#endif
#endif
	if (cmpstr(tmname,"fill"))
		return('f');
	if (cmpstr(tmname,"page"))
		return('p');
	return(FALSE);
	}

ClrEcho()				/* Clear the echo line */
{
	FAST int trow, tcol;

	trow=TGetRow();
	tcol=TGetCol();
	TSetPoint(TMaxRow()-1,0);
	TCLEOL();
	TSetPoint(trow,tcol);
	TForce();
	}

int CopyToMrk(void *tmark, int forwdp)	/* copy point to mark to delete buffer */
{
	FAST MRK *ltmark;

	BSwitchTo(del_buff);
	if (!DelCmnd(lfunct)) {
		BToEnd();
		ltmark=BCreMrk();
		BToStart();
		BDelToMrk(ltmark);
		BKillMrk(ltmark);
		}
	if (forwdp) BToEnd();
	else BToStart();
	BSwitchTo(buffs[cbuff].bbuff);
	BCopyRgn(tmark,del_buff);
	}

#ifdef DEBUG
Debug(message,value)	/* useful for debugging commands */
	char *message;
	int value;
{
	char tchar;

	Echo(message);
	itot(value);
	IncrDsp();
	return((tchar=TGetKb())==DEL || tchar==BS);
	}
#endif

int DelayPrompt(char *mesg)		/* echo mesg if no char is typed within interval */
{				/* return true if mesg printed, else false */
	FAST int trow, tcol;
#ifdef SUSER
	IMPORT	COUNT	mhz, delaycnt;
	FAST	COUNT	cnt;
#endif

#ifdef SUSER
	for (cnt=delaycnt*mhz; cnt; --cnt) if (TKbRdy()) return (FALSE);
#endif
	trow=TGetRow();
	tcol=TGetCol();
	Echo(mesg);
	TSetPoint(trow,tcol);
	TForce();
	return(TRUE);
	}

int DelCmnd(int (*lfunct)())		/* tell if previous command is a delete command */
{
	int MDelLin(), MDelWord(), MRDelWord(), MMakeDel();
	int MDelRgn(), MCopyRgn(), MDelELin();
#ifndef SMALL
	int MDelSent();
#endif

	return(lfunct==MDelLin || lfunct==MDelWord ||
		lfunct==MRDelWord || lfunct==MMakeDel ||
		lfunct==MDelRgn || lfunct==MDelELin ||
#ifndef SMALL
		lfunct==MDelSent || 
#endif
		lfunct==MCopyRgn);
	}

DoReplace(query)		/* do query replace and replace string */
	FAST int query;
	{
	FAST MRK	*tmark;
	FAST TEXT	tchar;
	BOOL		exit;
	TEXT		old[STRMAX], new[STRMAX];

	arg = 0;
	*old = *new = '\0';
	do
#ifdef TEST
		if (!GetArg("Replace <ESC>: ", ESC, old, STRMAX)) return;
#else
		if (!GetArg(query ? "Query Replace <ESC>: " : "Replace <ESC>: ",
				ESC, old, STRMAX)) return;
#endif
		while (*old=='\0');
	if (!GetArg("with <ESC>: ", ESC, new, STRMAX)) return;
	tmark = BCreMrk();
	if (query) tchar=',';
		else tchar=' ';
	exit=FALSE;
	while (!exit && StrSrch(old,FORWARD))
		{
		if (query)
			{
			if (tchar==',') {
				Echo("Replacing '");
				NLPrnt(old);
				TPrntStr("' with '");
				NLPrnt(new);
				TPrntChar('\'');
				}
			IncrDsp();
			tchar=TGetKb();
			switch (tchar) {
			case BELL: 
				ClrEcho();
				BKillMrk(tmark);
				return;
			case ' ':
			case ',':			/* comma's turn comes later... */
			case 'Y':
			case 'y':
				break;
			case '!':
				query=FALSE;
				break;
			case '.':
				exit=TRUE;
				continue;
#ifdef TEST
			case 18:
				ClrEcho();
				edit("[Query Replace]");
				tchar = ',';
				continue;
#endif
			default:
				continue;
				}
			}
		change(old,new);
		if (tchar==',') {
			IncrDsp();
			if (!Ask("Confirm Replace?")) change(new,old);
			}
		}
	ClrEcho();
	BPntToMrk(tmark);
	BKillMrk(tmark);
	}

int Echo(char *mesg)		/* Say something useful in the echo line */
	{
	TSetPoint(TMaxRow()-1,0);
	TCLEOL();					/* clear whatever was there */
	TPrntStr(mesg);			/* display the message */
	TForce();
	}

int Error(char *mesg)		/* Display an error message */
{
	FAST int trow, tcol;

	trow=TGetRow();
	tcol=TGetCol();
	TDisStr(TMaxRow()-1,TMaxCol()-25,mesg);	/* Display the message */
	TBell();							/* Ring the terminal bell */
	TForce();
	TKbWait();
	TSetPoint(TMaxRow()-1,TMaxCol()-25);
	TCLEOL();
	TSetPoint(trow,tcol);
	TForce();
	}

ForceCol(col,forwardp)		/* force the column to be col */
	FAST int col, forwardp;
{
	BMakeCol(col);
	if (col<=0) return;
	if (BGetCol()>col && (BMove(-1), Buff()!=TAB)) BMove(1);
	SIndent(col-BGetCol());
	if (BGetCol()>col && !forwardp) BMove(-1);
	}

/* Defined below; c0 does not take a prototype inside a block. */
char *RubOut(char *ostr, char *str, int tcol);

int GetArg(char *mesg, int term, char *str, int len)	/* input a string argument */
{
	char stemp[80], inpt, *nstr;
	int tcol, used;

	TDisStr(TMaxRow()-1,0,mesg);
	TCLEOL();
	tcol=TGetCol();
	TForce();
	nstr=stemp;
	used=0;
	while ((inpt=TGetKb())!=term) {
		if (inpt==BELL) {
			ClrEcho();
			return(FALSE);
			}
		/*
		 * Keep the length beside the pointer.  nstr-stemp is a
		 * word subtraction of an 80-byte local's address, and
		 * the rule set has no shape for comparing that address
		 * with len-1; the counter says the same thing without
		 * asking the code generator to form the address.
		 */
		if (used>=len-1 && inpt!=DEL && inpt!=BS) {
			nstr=RubOut(stemp,nstr,tcol);
			used--;
			TBell();
			}
		switch (inpt) {
			case CR:
			case NL:
				TPrntStr("<NL>");
				*nstr++ = NL;
				used++;
				break;
			case BS:
			case DEL:
				if (used>0) {
					nstr=RubOut(stemp,nstr,tcol);
					used--;
					}
				break;
			case ESC:
				inpt = TGetKb() | 0x80;
				goto defalut;
			case '\21':			/* ^Q */
				inpt=TGetKb();
			default:
			defalut:
				TPrntChar(inpt);
				*nstr++=inpt;
				used++;
				break;
			}
		TForce();
		}
	if (used) {
		*nstr='\0';
		cpystr(str, stemp, NULL);
		}
	else NLPrnt(str);
	TSetPoint(TMaxRow()-1,0);
	TForce();
	return(TRUE);
	}

int GetModeId(char *msg)	/* read in and check a mode id */
{
	char *tmname[STRMAX];
	int id;

	*tmname='\0';
	if (!GetArg(msg,CR,tmname,STRMAX)) return(FALSE);
	if (id=CheckMode(tmname)) return(id);
	Error("Unknown Mode");
	return(FALSE);
	}

SIndent(arg)			/* put in the right number of spaces */
	int arg;
	{
	FAST	COUNT	cnt;

	for (cnt=arg; cnt>0; --cnt) {
		BInsert(' ');
		TKbChk();
		}
	}

index(tstr,tchar)			/* locate character in string */
	FAST char *tstr, tchar;
	{
	FAST	COUNT	cntr;

	for (cntr=0; *tstr; ++cntr) if (*tstr++==tchar) return(cntr);
	return(-1);
	}


IsClose()				/* do we have a closing character */
	{
	FAST TEXT c = Buff();
	return (c == ')' || c == ']' || c == '}' || c == '"' || c == '\'');
	}

IsGray()				/* tell if current char is white space */
	{
	return(IsWhite() || Buff()==NL);
	}

IsNL()				/* check for Newline */
	{
	return(Buff()==NL);
	}

IsNLPunct()			/* check for Newline or punctuation */
	{
	return(Buff()==NL || Buff()=='.' || Buff()=='?' || Buff()=='!');
	}


IsParaEnd()			/* check for end of paragraph*/
	{
	return(BIsEnd() || Buff()==TAB || IsNL() || Buff()=='@' ||
		Buff()=='.');
	}

IsSentEnd()			/* check for end of sentence.  you begin
			at, for example, a '.'.  it skips over as many of
			')}]"' or "'" as it finds, and tells you whether you
			wind up at a whitespace character */
	{
	int IsClose();

	BMove(1);
	MovePast(IsClose,FORWARD);
	return(BIsEnd() || IsGray());
	}		

IsToken()				/* tell if current char is part of a token */
	{
	return(isalpha(Buff()) || isdigit(Buff()));
	}

IsWhite()			/* tell if current char is limited white space */
	{
	return(Buff()==' ' || Buff()==TAB);
	}

itot(n)					/* print a number on the terminal */
	unsigned n;
	{
	if (n>9) itot(n/10);
	TPrntChar(n%10+'0');
	}

int KillToMrk(void *tmark, int forwdp)	/* delete region directioned */
{
	CopyToMrk(tmark,forwdp);
	BDelToMrk(tmark);
	}

/* convert a string to all lower case */

/*LowCase(str)
	TEXT *str;
	{
	while (*str=ToLower(*str)) ++str;
	}*/

int ltot(long n)		/* print a number on the terminal */
{
	if (n>9) ltot(n/10);
	TPrntChar((char)(n%10)+'0');
	}


GLOBAL BOOL		modl = YES;

int ModeFlags(void)		/* Display the mode flags */
{
	INTERN BOOL		omod = YES, odel = YES;
	INTERN COUNT	oi = -1;
	TEXT			bygg[12];
	LONG			loc, len;
	FAST TEXT		*p;
	FAST BOOL		m, d;
	FAST COUNT		i;
	void			*curbuff;
	int				n, cnt;

	if (TKbRdy()) return 0;
	loc=BLocation();
	curbuff = buffs[cbuff].bbuff;
	len=BLength(curbuff);
	if (len==0) len=1;
	d = DelCmnd(lfunct);
	m = BModp(curbuff);
	i = (int)((loc*100)/len);

	if (modl || d != odel || m != omod || i != oi)
		{
		odel = d; omod = m; oi = i;
		p = bygg;
		*p++ = ' ';
		*p++ = '-';
		/* itob equivalent - convert i to decimal */
		n = i;
		cnt = 0;
		do { p[cnt++] = '0' + (n % 10); n /= 10; } while (n > 0);
		/* reverse the digits */
		{ int j; for (j = 0; j < cnt/2; j++) { char t = p[j]; p[j] = p[cnt-1-j]; p[cnt-1-j] = t; } }
		p += cnt;
		*p++ = '%';
		*p++ = '-';
		*p++ = ' ';
		if (m)
			*p++ = '*';
		if (d)
			*p++ = '+';
		*p = '\0';
		TDisStr(TMaxRow()-2,stat_col, bygg);
		TCLEOL();
		modl = NO;
		}
	}

int MovePast(int (*pred)(), int forwdp)	/* go forward or back past a thingy */
{
	if (!forwdp) BMove(-1);
	while (!(forwdp? BIsEnd() : BIsStart()) && (*pred)()) {
		BMove(forwdp? 1 : -1);
		TKbChk();
		}
	if (!forwdp && !BIsStart()) BMove(1);
	}

int MoveTo(int (*pred)(), int forwdp)	/* go forward or back to a thingy */
{
	if (!forwdp) BMove(-1);
	while (!(forwdp?BIsEnd():BIsStart()) && !(*pred)()) {
		BMove(forwdp?1:-1);
		TKbChk();
		}
	if (!forwdp && !BIsStart()) BMove(1);
	}

int NLPrnt(char *str)		/* print a string with "<NL>"'s */
{
	while (*str)
		if (*str!=NL)
			TPrntChar(*str++);
		else
			{
			TPrntStr("<NL>");
			++str;
			}
	TForce();
	}

/* Search for the next new line combination
 */
NLSrch()
	{
	return(BCSearch(NL));
	}

/* change all references to From to To
 */
int Rebind(int (*from)(), int (*to)())
{
	FAST	COUNT	cnt;

	for (cnt=383; cnt>=0; --cnt)
		if (functs[cnt]==from)
			functs[cnt]=to;
	}

/* Reverse search for the next new line
 */
RNLSrch()
	{
	return(BCRSearch(NL));
	}

char *RubOut(char *ostr, char *str, int tcol)	/* delete a character for getarg */
{
	*--str = '\0';
	TSetPoint(TGetRow(), tcol);
	NLPrnt(ostr);
	TCLEOL();
	TForce();
	return(str);
	}

int strip(char *to, char *from)	/* get main part of file name */
{
	int left, right;
	char *tptr;

#if (IDRIS || UNIX)
	left = 0;
	while (index(from + left, '/') >= 0)
		left += index(from + left, '/') + 1;
	right = index(from + left, '.');
	if (right < 0)
		right = strlen(from);
	else
		right += left;
#else
	left = index(from, ':') + 1;
	right = index(from, '.');
	if (right < 0)
		right = strlen(from);
	TKbChk();
	if (left >= right)
		{
		left = 0;
		right = strlen(from);
		}
#endif
	if (right - left > (BUFNAMMAX - 1))
		right = left + (BUFNAMMAX - 1);
	for (tptr = from + left; tptr < from + right; ++tptr)
		*to++ = *tptr;
	*to = '\0';
	}

int StrSrch(char *str, int forwardp)	/* directioned string search */
{
	FAST COUNT cnt;

	cnt = 0;
	while (str[cnt] != '\0')
		{
		if (!(forwardp ? BCSearch(*str) : BCRSearch(*str)))
			break;
		if (!forwardp)
			BMove(1);
		for (cnt=1; !BIsEnd() && str[cnt]; ++cnt)
			{
			if (Buff() != str[cnt] && ToLower(Buff()) != str[cnt])
				break;
			BMove(1);
			TKbChk();
			}
		if (!forwardp || str[cnt] != '\0')
			BMove((forwardp ? 1 : 0) - cnt);
		TKbChk();
		}
	return (str[cnt] == '\0');
	}

/* move to the beginning of the line
 */
ToBegLine()
	{
	if (BCRSearch(NL))
		BMove(1);
	}

/* move to the end of the line
 */
ToEndLine()
	{
	if (BCSearch(NL))
		BMove(-1);
	}

/* put in the right number of tabs and spaces
 */
TIndent(arg)
	int arg;
	{
	FAST COUNT cnt, t;

	for (cnt = arg, t = tabincr; cnt >= t; cnt -= t)
		BInsert(TAB);
	SIndent(cnt);
	}

/* move to non whitespace
 */
ToNotWhite(forwardp)
	int forwardp;
	{
	int IsGray();

	MovePast(IsGray, forwardp);
	}

/* move to a sentence end
 */
ToSentEnd(forwardp)
	int forwardp;
	{
	FAST BOOL tmp;
	FAST MRK *tmark;
	BOOL IsNLPunct();

	while (TRUE)
		{
		MoveTo(IsNLPunct, forwardp);
		if (!forwardp)
			BMove(-1);
		if (BIsEnd() || BIsStart())
			return;
		if (IsNL())
			{
			BMove(1);
			tmp = IsParaEnd();
			if (forwardp)
				BMove(-1);
			}
		else {
			tmark = BCreMrk();
			tmp = IsSentEnd();
			BPntToMrk(tmark);
			BKillMrk(tmark);
			}
		if (tmp)
			return;
		BMove(forwardp ? 1 : -1);
		}
	}

/* Move to whitespace
 */
ToWhite(forwardp)
	int forwardp;
	{
	int IsGray();

	MoveTo(IsGray, forwardp);
	}

/* move to the beginning of a word
 */
ToWord()
	{
	int IsToken();

	MoveTo(IsToken,FORWARD);
	}


int VMovCmnd(int (*lfunct)())	/* tell if previous command was a vertical move */
{
	int MNextLin(), MPrevLin();
	return(lfunct==MNextLin || lfunct==MPrevLin);
	}

/* END OF SUPPORT.C - supporting routines for Mince */
