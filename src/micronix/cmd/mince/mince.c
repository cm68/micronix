/* MINCE.C	This is the Mince screen editor

	MINCE - Mince Is Not Complete Emacs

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

	Copyright (C) 1981 by Mark of the Unicorn Inc.
	Updated to version two  5/14/80  JTL
	Updated to version three 1/7/81  JTL

	This is the main body of the screen editor. It contains the
command entry and command decoder.	This editor is a compatible subset
of EMACS a la ITS or MULTICS as much as is possible. There are about
sixty basic commands. */


#include "std.h"
#include "flags.h"
#include	"mince.h"

/*#define		DEBUG*/
#include "trace.h"

#define	VERSION	"Mince V3.21w"

IMPORT MRK		*mark;
GLOBAL MRK		*altpnt = 0, *altstart = 0, *send = 0;
GLOBAL MRK		*sstart = 0, *psstart = 0;

GLOBAL	BOOL	abort = FALSE, argp = FALSE, topp = FALSE;
GLOBAL BUFF		*del_buff = NULL;
GLOBAL	COUNT	arg = 0, cbuff = 0, cmnd = 0,
				divide = 0, level = 0,
				stat_col = 0, savecol = 0,
				sendp = 0;
GLOBAL	CBUFFER	buffs[BUFFSMAX];
GLOBAL	PF		lfunct = NULL, functs[LASTOFF];
GLOBAL	TEXT	strarg[STRMAX], namearg[BUFNAMMAX], mode[MODEMAX];
GLOBAL	COUNT	tlrow = 0;
GLOBAL TEXT		*modln = VERSION;

#ifdef BScrnMrk
IMPORT	MRK		scrnmarks[];
#endif

#ifdef Buff
IMPORT	TEXT	*cur_cptr;
#endif

#ifdef BIsStart
IMPORT PAGE_DESC	*cur_page;
IMPORT	BUFF	*cur_buff;
IMPORT	COUNT	cur_char, cur_plen;
#endif

GLOBAL TEXT *_pname = "mince";

/* Forward declarations for functions defined below */
int setup(int iargc, char *iargv[]);
int edit(char *ml);

BOOL main(ac,av)		/* This is the Mince command line entry point */
	int ac;
	char *av[];
	{
	setup(ac,av);		/* Interpret command line arguments */
	edit(modln);				/* Do the actual editing */
	ClrEcho();
	TSetPoint(TMaxRow()-2,0);
	TFini();
	BFini();
	exit(YES);				/* Exit back to operating system */
	}

int edit(char *ml)					/* This does the actual editing */
	{
	TEXT *prevml = modln;
	if ((modln = ml) != prevml)
		ModeLine();
	level++;
	abort = FALSE;
	while(!abort)
		{
		if (!TKbPoll())
			IncrDsp();			/* Update display */
		cmnd = TGetKb();		/* accept a command character */
		arg = 1;
		argp = FALSE;
		do	{
			(*functs[cmnd])();	/* execute selected function */
			lfunct=functs[cmnd];
			} while(--arg > 0);
		}
	if (ml != (modln = prevml))
		ModeLine();
	abort=FALSE;
	if (--level < 0)
		level = 0;
	}

int setup(int iargc, char *iargv[])	/* Program initialization: interpret the command
						line and init the buffer */
	{
	IMPORT ARGINT	pagemax;
	IMPORT ARGINT	binaryf;
	FAST FILE		swpfd;
	FAST BOOL		newflag;
	FAST COUNT		cnt;
	TEXT			tbname[BUFNAMMAX];
	TEXT			*tswpnam;
	TEXT			*p;

#ifdef DEBUG
	iargv = getflags(iargc, iargv, &pagemax, &iargc);
#else
	iargv = getflags(iargc, iargv, &binaryf, &iargc);
#endif

	TInit(NULL);						/* Set up terminal */
#ifndef UNISOFT
	TPrntStr("Mince Copyright (C) 1981 by Mark of the Unicorn Inc.\n");
	K_Flush();
#endif

	*strarg = *namearg = '\0';
/* adding PAGES */
	if ((p = getenv("MINCEPAGES")) && !btoi(p, lenstr(p), &pagemax, 1))
		error("Illegal MINCEPAGES#", "");
/**/
	if ((tswpnam = getenv("MINCESWAP")) ?
		(swpfd = open(tswpnam, UPDATE, 1)) <= 0 :
		(swpfd = create(uname(), UPDATE, 1)) <= 0 )
		{
		error("Can\'t Open Swap File ", tswpnam ? tswpnam : uname());
		}
	BInit(swpfd);
	del_buff = BCreate();
	newflag = FALSE;
	for (cnt=BUFFSMAX-1; cnt>=0; --cnt) buffs[cnt].bbuff=NULL;
	if (iargc>0) {
		if (strlen(iargv[0])>=FILMAX) iargv[0][FILMAX-1]='\0';
		strip(tbname,iargv[0]);
/*		LowCase(tbname);	*/
		cbuff=CMakeBuff(tbname,iargv[0]);
		newflag=!BReadFile(iargv[0]);
		}
	else cbuff=CMakeBuff("main","DELETE.ME");

	topp=TRUE;				/* one window at the top */
	divide=TMaxRow()-2;
	sstart=BCreMrk();
	psstart=BCreMrk();
	send=BCreMrk();
	CSwitchTo(cbuff);
	if (newflag) Echo ("New File");
	UInit();					/* Call any user initilization */
	}

NewDsp()				/* Put a new display on the screen */
	{
	FAST	COUNT	cnt;
	ScrnRange();
	TClrWind();		/* Clear the window */
	ModeLine();
	for (cnt=0; cnt<TMaxRow()-2; ++cnt) BSetMod(BScrnMrk(cnt));
	tlrow = -1;
	}

ModeLine()			/* Display the mode line */
	{
	IMPORT BOOL		modl;
	FAST COUNT		cnt;

	TSetPoint(TMaxRow()-2,0);
	TPrntStr(modln);
	TPrntStr(" (");
	TPrntStr(mode);
	TPrntStr(") ");
	TPrntStr(buffs[cbuff].bname);
	if (buffs[cbuff].fname[0])
		{
		TPrntStr(": ");
		TPrntStr(buffs[cbuff].fname);
		}
	TCLEOL();
	modl = YES;
	stat_col = TGetCol();
	if (divide<TMaxRow()-2) {
		TSetPoint(divide,0);
		for (cnt=TMaxCol()-1; cnt; --cnt) TPrntChar('-');
		}
	}

#ifndef IncrDsp
IncrDsp()				/* Update the display from the buffer */
	{
	DoIncrDsp(FALSE);
	}
#endif

DoIncrDsp(deep)		/* Actually update the display from the buffer */
	int deep;
	{
	FAST int pnt_row, colhack;
	FAST MRK	*pmark;

/*if (TFLAG) putf(TRACE, "DoIncrDsp(deep=>%i)\n", deep);*/
	colhack=savecol;		/* !!!!! This is cheating */
	if (BIsBeforeMrk(sstart) || (sendp && !BIsBeforeMrk(send))) ScrnRange();
	pmark=BCreMrk();
	BPntToMrk(sstart);
	if (_BIsAtMrk(psstart) && !BIsStart()) {
		BPntToMrk(pmark);
		ScrnRange();
		BPntToMrk(sstart);
		}
	pnt_row=InnerDsp(topp? 0 : divide+1, topp? divide : TMaxRow()-2, pmark);
	if (BIsBeforeMrk(pmark) && !TKbRdy()) {
		BPntToMrk(pmark);
		BKillMrk(pmark);
		DoScrnRange(deep);
		savecol=colhack;		/*!!!!! this is cheating */
		DoIncrDsp(TRUE);
		}
	else {
		if (!TKbRdy() && divide < TMaxRow()-2) {
			BPntToMrk(altstart);
			InnerDsp(topp? divide+1 : 0, topp? TMaxRow()-2 : divide, NULL);
			BPntToMrk(altpnt);
			}
		BPntToMrk(pmark);
		BKillMrk(pmark);
		savecol=colhack;		/*!!!!! this is cheating */
		ModeFlags();
		TSetPoint(pnt_row, BGetCol() % TMaxCol());
		TForce();
		}
	}

int InnerDsp(int from, int to, int pmark)	/* Do the inner loop of the redisplay */
	{
	register int trow;
	register char *lindex;

	static char tline[COLMAX+1] = {0};
	static int pnt_row;
	int need_pnt;

/*if(TFLAG)putf(TRACE,"InnerDsp(fr=>%i,to=>%i,pm=>%hi)\n",from,to,pmark);*/
	need_pnt=TRUE;
	for (trow=from; trow<to && !TKbRdy(); ++trow)
		{
		if (BTstMrk(BScrnMrk(trow)) || !_BIsAtMrk(BScrnMrk(trow)))
			{
			BMrkToPnt(BScrnMrk(trow));
			TSetPoint(trow,0);
			lindex = tline;
			if (trow==tlrow)
				{
				while (!BIsEnd() && Buff() == *lindex++)
					{
					TSetPoint(trow,TGetCol()+TWidth(TGetCol(),Buff()));
					BMove(1);
					}
				if (!BIsEnd()) --lindex;
				}
			while (!BIsEnd() && Buff()!=NL &&
					TGetCol()+TWidth(TGetCol(),Buff())<=TMaxCol())
				{
				TPrntChar(Buff());
				*lindex++ = Buff();
				TKbChk();
				BMove(1);
				}
			*lindex = -1;
			TCLEOL();
			tlrow=trow;
			if (TGetCol()<TMaxCol())
				if (BIsEnd()) BShoveIt();
				else if (Buff()==NL) BMove(1);
			}
		else {
			BPntToMrk(BScrnMrk(trow+1));
			TKbChk();
			}
		if (pmark)
			if (BIsAfter(pmark) && need_pnt) {
				pnt_row=trow;
				need_pnt=FALSE;
				}
		}
	if (TKbRdy() && !_BIsAtMrk(BScrnMrk(trow))) BSetMod(BScrnMrk(trow));
	BMrkToPnt(BScrnMrk(trow));
	if (pmark && !TKbRdy()) {
		BMrkToPnt(send);
		sendp=TRUE;
		if (need_pnt) pnt_row=to;
		}
	return(pnt_row);
	}

WHeight()				/* return the height of the current window */
	{
/*if (TFLAG) putf(TRACE, "WHeight()\n");*/
	return(topp? divide : TMaxRow()-divide-3);
	}

PrefLine()			/* return the current preferred line */
	{
	IMPORT COUNT prefrow;
/*if (TFLAG) putf(TRACE, "PrefLine()\n");*/
	return((prefrow*WHeight())/(TMaxRow()-2));
	}

#ifndef ScrnRange
ScrnRange()			/* Center redisplay */
	{
	DoScrnRange(FALSE);
	}
#endif

DoScrnRange(deep)		/* Work for centering redisplay */
	int deep;
	{
	FAST MRK	*pmark;			/* Position of the point */
	FAST COUNT	cnt;

/*if (TFLAG) putf(TRACE, "DoScrnRange(deep=>%i)\n", deep);*/
	pmark=BCreMrk();		/* save the point position */
	if (deep) 
		{
		cnt=PrefLine()+1;
		do	{
			cnt -= BGetCol()/TMaxCol()+1;
			} while (cnt>0 && RNLSrch());
		if (cnt<0) BMakeCol((-cnt)*TMaxCol());
		else ToBegLine();
		}
	else
		{
		for (cnt=PrefLine(); cnt>0; --cnt) RNLSrch();
		if (RNLSrch()) BMove(1);
		}
	BMrkToPnt(sstart);
	BMove(-1);
	BMrkToPnt(psstart);
	sendp=FALSE;
	BPntToMrk(pmark);
	BKillMrk(pmark);
	}

int CMakeBuff(char *tbname, char *tfname)	/* create a buffer */
	{
	FAST COUNT		cntr, cnt1;
	FAST CBUFFER	*tcbuff;

/*if(TFLAG)putf(TRACE,"CMakeBuff(tbname=>%p,tfname=>%p)\n",tbname,tfname);*/

	for (cntr = BUFFSMAX - 1; cntr >= 0 && buffs[cntr].bbuff; --cntr)
		;
	TKbChk();
	if (cntr < 0) Error("Too many buffers");
	else {
		tcbuff = &buffs[cntr];
		tcbuff->bbuff = BCreate();
		if (tcbuff->bbuff == NULL)
			return(-1);		/* failure */
		BSwitchTo(tcbuff->bbuff);
		tcbuff->bmark = BCreMrk();
		cpystr(tcbuff->bname, tbname, NULL);
		for (cnt1 = MAXMODES - 1; cnt1 >= 0; --cnt1)
			tcbuff->bmodes[cnt1] = '\0';
		cpystr(tcbuff->fname, tfname, NULL);
		}
	return(cntr);
	}

int CSwitchTo(int cntr)			/* switch to buffer cnt */
	{
/*if (TFLAG) putf(TRACE, "CSwitchTo(cntr=>%i)\n", cntr);*/
	cpystr(namearg, buffs[cbuff].bname, NULL);
	cbuff=cntr;
	BSwitchTo(buffs[cbuff].bbuff);
	mark=buffs[cbuff].bmark;
	SetModes();
	}

int CFindBuff(char *tbname)		/* locate buffer */
	{
	FAST COUNT cnt;

/*if (TFLAG) putf(TRACE, "CFindBuff(tbname=>%p)\n", tbname);*/
	for (cnt = BUFFSMAX - 1; cnt >= 0 &&
			(buffs[cnt].bbuff == NULL || !cmpstr(tbname, buffs[cnt].bname));
			--cnt)
		;
	return(cnt);
	}

/* END OF MINCE.C - editor top level */
