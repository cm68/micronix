/* BINDINGS.C - Set up the key bindings for Mince

The seller of this software hereby disclaims any and all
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
	Created for Version 2.3  10/4/80  JTL
	Updated to version three  1/7/81  JTL

	This file contains the function table initializers and mode set up
functions */

#include "std.h"
#include "flags.h"
#ifndef IDRIS
#define IDRIS 0
#endif
#ifndef UNIX
#define UNIX 0
#endif
#include	"mince.h"


IMPORT	PF		functs[];
IMPORT	CBUFFER	buffs[];
IMPORT	TEXT	mode[];
IMPORT	COUNT	cbuff;

COUNT			fillwidth = FILLINIT, indentcol = INDENTINIT,
				tabincr = INITTABS, prefrow = PREFLINE;

finit1()			/* initialize the control and self insert key bindings */
	{
	FAST COUNT cnt;

	int MInsert(), MSetMrk(), MBegLin(), MPrevChar();
	int MNotImpl(), MSNotImpl(), MDelChar(), MEndLin(), MNextChar();
	int MAbort(), MDelLin(), NewDsp(), MNewLin();
	int MNextLin(), MOpenLin(), MPrevLin(), MQuote();
	int MRSearch(), MSearch(), MSwapChar(), MArg();
	int MNextPage(), MDelRgn(), MCtrlX(), MYank();
	int MMeta(), MDelIndent(), MRDelChar(), MIndent();

	for (cnt = 0; cnt < METAOFF; ++cnt)
		functs[cnt] = MInsert;
	TKbChk();
	functs[0] = MSetMrk;		/* C-@ */
	functs[1] = MBegLin;		/* C-A */
	functs[2] = MPrevChar;		/* C-B */
	functs[3] = MNotImpl;		/* C-C */
	functs[4] = MDelChar;		/* C-D */
	functs[5] = MEndLin;		/* C-E */
	functs[6] = MNextChar;		/* C-F */
	functs[7] = MAbort;			/* C-G */
	functs[8] = MRDelChar;		/* C-H */
								/* C-I */
	functs[10] = MIndent;		/* C-J */
	functs[11] = MDelLin;		/* C-K */
	functs[12] = NewDsp;		/* C-L */
	functs[13] = MNewLin;		/* C-M */
	functs[14] = MNextLin;		/* C-N */
	functs[15] = MOpenLin;		/* C-O */
	functs[16] = MPrevLin;		/* C-P */
	functs[17] = MQuote;		/* C-Q */
	functs[18] = MRSearch;		/* C-R */
	functs[19] = MSearch;		/* C-S */
	functs[20] = MSwapChar;		/* C-T */
	functs[21] = MArg;			/* C-U */
	functs[22] = MNextPage;		/* C-V */
	functs[23] = MDelRgn;		/* C-W */
	functs[24] = MCtrlX;		/* C-X */
	functs[25] = MYank;			/* C-Y */
	functs[26] = MNotImpl;		/* C-Z */
	functs[ESC] = MMeta;		/* ESC */
	functs[28] = MDelIndent;	/* C-\ */
	functs[29] = MSetMrk;		/* C-] */
	functs[30] = MNotImpl;		/* C-^ */
	functs[31] = MNotImpl;		/* C-_ */
	functs[DEL] = MRDelChar;	/* DEL */
	}

finit2()			/* set up the Meta key bindings */
{
	FAST int cnt;
	int MNotImpl(), MSNotImpl(), MAbort(), MDelELin(), MQryRplc();
	int MMakeDel(), MToStart(), MToEnd(), MBSent();
	int BWord(), MDelWord(), MFSent();
	int FWord(), MMrkPara();
	int MFillPara(), MReplace(), MDelWhite();
	int MPrevPage(), MCopyRgn(), MBPara();
	int MFPara(), MRDelWord(), MSetMrk();
	int MMQuote(), MPar();
#ifndef SMALL
	int  MCapWord(), MCntrLine(), MDelSent(), MLowWord(), MSwapWord(), MUpWord();
#endif

	for (cnt = METAOFF; cnt < CTLXOFF; ++cnt)
		functs[cnt] = MNotImpl;
	TKbChk();
	functs[METAOFF + 7] = MAbort;								/* M-C-G */
	functs[METAOFF + 8] = MRDelWord;							/* M-C-H */
	functs[METAOFF + 11] = MDelELin;							/* M-C-K */
	functs[METAOFF + 17] = MMQuote;								/* M-C-Q */
	functs[METAOFF + 18] = MQryRplc;							/* M-C-R */
	functs[METAOFF + 23] = MMakeDel;							/* M-C-W */
	functs[METAOFF + '('] = MPar;								/* M-( */
	functs[METAOFF + '<'] = MToStart;							/* M-< */
	functs[METAOFF + '>'] = MToEnd;								/* M-> */
	functs[METAOFF + ' '] = MSetMrk;							/* M-  */
	functs[METAOFF + 'A'] = functs[METAOFF + 'a'] = MBSent;		/* M-A */
	functs[METAOFF + 'B'] = functs[METAOFF + 'b'] = BWord;		/* M-B */
#ifdef SMALL
	functs[METAOFF + 'C'] = functs[METAOFF + 'c'] = MSNotImpl;	/* M-C */
#else
	functs[METAOFF + 'C'] = functs[METAOFF + 'c'] = MCapWord;	/* M-C */
#endif
	functs[METAOFF + 'D'] = functs[METAOFF + 'd'] = MDelWord;	/* M-D */
	functs[METAOFF + 'E'] = functs[METAOFF + 'e'] = MFSent;		/* M-E */
	functs[METAOFF + 'F'] = functs[METAOFF + 'f'] = FWord;		/* M-F */
	functs[METAOFF + 'H'] = functs[METAOFF + 'h'] = MMrkPara;	/* M-H */
#ifdef SMALL
	functs[METAOFF + 'S'] = functs[METAOFF + 's'] = MSNotImpl;	/* M-K */
#else
	functs[METAOFF + 'S'] = functs[METAOFF + 's'] = MDelSent;	/* M-K */
#endif
#ifdef SMALL
	functs[METAOFF + 'L'] = functs[METAOFF + 'l'] = MSNotImpl;	/* M-L */
#else
	functs[METAOFF + 'L'] = functs[METAOFF + 'l'] = MLowWord;	/* M-L */
#endif
	functs[METAOFF + 'Q'] = functs[METAOFF + 'q'] = MFillPara;	/* M-Q */
	functs[METAOFF + 'R'] = functs[METAOFF + 'r'] = MReplace;	/* M-R */
#ifdef SMALL
	functs[METAOFF + 'S'] = functs[METAOFF + 's'] = MSNotImpl;	/* M-S */
#else
	functs[METAOFF + 'S'] = functs[METAOFF + 's'] = MCntrLine;	/* M-S */
#endif
#ifdef SMALL
	functs[METAOFF + 'T'] = functs[METAOFF + 't'] = MSNotImpl;	/* M-T */
#else
	functs[METAOFF + 'T'] = functs[METAOFF + 't'] = MSwapWord;	/* M-T */
#endif
#ifdef SMALL
	functs[METAOFF + 'U'] = functs[METAOFF + 'u'] = MSNotImpl;	/* M-U */
#else
	functs[METAOFF + 'U'] = functs[METAOFF + 'u'] = MUpWord;	/* M-U */
#endif
	functs[METAOFF + 'V'] = functs[METAOFF + 'v'] = MPrevPage;	/* M-V */
	functs[METAOFF + 'W'] = functs[METAOFF + 'w'] = MCopyRgn;	/* M-W */
	functs[METAOFF + '['] = MBPara;								/* M-[ */
	functs[METAOFF + '\\'] = MDelWhite;							/* M-\ */
	functs[METAOFF + ']'] = MFPara;								/* M-] */
	functs[METAOFF + DEL] = MRDelWord;							/* M-DEL */
	}

finit3()			/* set up the Control-X key bindings */
	{
	FAST int cnt;
	int MNotImpl(), MSNotImpl(), MLstBuffs(), MExit(), MFindFile();
	int MAbort(), MSetTabs(), MDelMode(), MFileRead();
	int MFileSave(), MFileWrite(), MSwapMrk(), MSetIndent();
	int MPrintPos(), MSwitchTo(), MKillBuff(), MSetFill();
	int MAddMode(), MOneWind(), MTwoWind(), MSwpWind();
	int MNxtOthrWind(), MPrvOthrWind(), MGrowWind();

	for (cnt = CTLXOFF; cnt < LASTOFF; ++cnt)
		functs[cnt] = MNotImpl;
	TKbChk();
	functs[CTLXOFF + 2] = MLstBuffs;							/* C-X C-B */
	functs[CTLXOFF + 3] = MExit;								/* C-X C-C */
	functs[CTLXOFF + 6] = MFindFile;							/* C-X C-F */
	functs[CTLXOFF + 7] = MAbort;								/* C-X C-G */
	functs[CTLXOFF + 9] = MSetTabs;								/* C-X Tab */
	functs[CTLXOFF + 13] = MDelMode;							/* C-X C-M */
	functs[CTLXOFF + 18] = MFileRead;							/* C-X C-R */
	functs[CTLXOFF + 19] = MFileSave;							/* C-X C-S */
	functs[CTLXOFF + 22] = MNxtOthrWind;						/* C-X C-V */
	functs[CTLXOFF + 23] = MFileWrite;							/* C-X C-W */
	functs[CTLXOFF + 24] = MSwapMrk;							/* C-X C-X */
	functs[CTLXOFF + 26] = MPrvOthrWind;						/* C-X C-Z */
	functs[CTLXOFF + '.'] = MSetIndent;							/* C-X . */
	functs[CTLXOFF + '='] = MPrintPos;							/* C-X = */
	functs[CTLXOFF + '1'] = MOneWind;							/* C-X 1 */
	functs[CTLXOFF + '2'] = MTwoWind;							/* C-X 2 */
	functs[CTLXOFF + 'B'] = functs[CTLXOFF + 'b'] = MSwitchTo;	/* C-X B */
	functs[CTLXOFF + 'K'] = functs[CTLXOFF + 'k'] = MKillBuff;	/* C-X K */
	functs[CTLXOFF + 'F'] = functs[CTLXOFF + 'f'] = MSetFill;	/* C-X F */
	functs[CTLXOFF + 'M'] = functs[CTLXOFF + 'm'] = MAddMode;	/* C-X M */
	functs[CTLXOFF + 'O'] = functs[CTLXOFF + 'o'] = MSwpWind;	/* C-X O */
	functs[CTLXOFF + '^'] = MGrowWind;							/* C-X ^ */
	}

SetModes()			/* Set the modes according to the bmodes array */
{
	FAST COUNT cnt;
	FAST TEXT *p = mode;
	int MFillChk(), MInsert(), MOverwrite(), MPBegLine();
	int MPBChar(), MPEndLine(), MPFChar(), MPBackSpace();
	int MPNextLine(), MPPrevLine(), MTrimWhite(), MPTab();
#ifdef LARGE
	int MNewLin(), MCIndent(), MSInsert();
	VOID krullF(), krullB(), MIndent();
#endif

	
	finit1();					/* Set up the key bindings */
	finit2();
	finit3();
#ifdef LARGE
	finitu();
#endif
	for (cnt=MAXMODES-1; cnt>=0; --cnt)
		{
		switch (buffs[cbuff].bmodes[cnt])
			{
#ifdef LARGE
		case 'w':
			functs['{'] = krullF;
			functs['}'] = krullB;
			functs[13] = MIndent;
			*p++ = 'W';
			*p++ = 'C';
			*p++ = ' ';
			break;
		case 'c':
			functs[13] = MCIndent;
			*p++ = 'C';
			*p++ = ' ';
			break;
		case 's':
			Rebind(MInsert,MSInsert);
			*p++ = 'S';
			*p++ = 'a';
			*p++ = 'v';
			*p++ = 'e';
			*p++ = ' ';
			break;
#endif
		case 'f':
			functs[' '] = MFillChk;
			*p++ = 'F';
			*p++ = 'i';
			*p++ = 'l';
			*p++ = 'l';
			*p++ = ' ';
			break;
		case 'p':
			Rebind(MInsert,MOverwrite);
			functs[1] = MPBegLine;
			functs[2] = MPBChar;
			functs[5] = MPEndLine;
			functs[6] = MPFChar;
			functs[8] = MPBackSpace;
			functs[9] = MPTab;
			functs[14] = MPNextLine;
			functs[16] = MPPrevLine;
			functs[CTLXOFF + '\\'] = MTrimWhite;
			*p++ = 'P';
			*p++ = 'a';
			*p++ = 'g';
			*p++ = 'e';
			*p++ = ' ';
			break;
			}
		}
	if (p == mode)
		cpystr(mode, "Normal", NULL);
	else
		*--p = '\0';
	ModeLine();
	}

UInit()				/* Do user code initilization */
	/* This function is called once at the very begining. It may be used
	to do any initilization required for user code */
	{
	FAST TEXT *p, *q, *z;
	
	fillwidth=FILLINIT;
	indentcol=INDENTINIT;
	tabincr=INITTABS;
	prefrow=PREFLINE;
#ifdef LARGE
	q = "MINCETABS";
	z = "Illegal #";
	if ((p = getenv(q)) && !btos(p, lenstr(p), &tabincr,1))
		error(z, q);
	q = "MINCEFILL";
	if ((p = getenv(q)) && !btos(p, lenstr(p), &fillwidth,1))
		error(z, q);
	q = "MINCEINDENT";
	if ((p = getenv(q)) && !btos(p, lenstr(p), &indentcol,1))
		error(z, q);
	q = "MINCELINE";
	if ((p = getenv(q)) && !btos(p, lenstr(p), &prefrow,1))
		error(z, q);
#endif
	}

#ifdef LARGE
finitu()
	{
	int MCommand(), MLs(), MCmnd(), Mhelp(), MMake(), Msh();

	functs[26] = Msh;								/* C-Z */
	functs[METAOFF+'M'] = functs[METAOFF+'m'] = MMake ;		/* M-M */
	functs[CTLXOFF+'!'] = MCommand;						/* C-X ! */
	functs[CTLXOFF+'D'] = functs[CTLXOFF+'d'] = MLs ;		/* C-X D */
	functs[CTLXOFF+'h'] = Mhelp;						/* C-X h */
	functs[METAOFF+'!'] = MCmnd ;						/* M-! */
	}
#endif

/* END OF BINDINGS.C - set up key bindings */
