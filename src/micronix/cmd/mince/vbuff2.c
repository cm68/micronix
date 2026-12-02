/* VBUFF2.C	This is the buffer abstraction, part two.

	Copyright (c) 1981 by Mark of the Unicorn
	Updated to version two  5/14/80  JTL
	Updated to virtual buff 8/28/80  JTL
	Updated to version three 1/7/81  JTL

	This supports a general use virtual buffer gap text buffer.
This allows the very rapid insertion and deletion of text in huge
files at a slight expense for moving around in the buffer. */

#include "std.h"
#include "flags.h"
#include	"mince.h"

IMPORT BUFF			*cur_buff;
IMPORT MRK			marks[], scrnmarks[];
IMPORT TEXT			*cur_cptr, *cpstart, *cgstart, *cgend;
IMPORT PAGE_DESC	*cur_page;
IMPORT BOOL			cur_modf;
IMPORT COUNT		savecol, cur_char, cur_plen;
IMPORT COUNT		divide;

/* Forward declarations from vbuff1.c */
int make_cur(PAGE_DESC *tpage);
int make_offset(int dist);
int free_page(BUFF *tbuff, PAGE_DESC *tpage);
PAGE_DESC *new_page(BUFF *tbuff, PAGE_DESC *ppage, PAGE_DESC *npage);
void mince_movmem(void *src, void *dst, int len);
int SubSet(int from, int to, int flag);

GLOBAL ARGINT	binaryf	=	0;
/*
IMPORT	BOOL	DFLAG;
IMPORT	FIO		trace;
*/

long
BLocation()			/* Returns the current position of the point. */
{
	long len;
	FAST PAGE_DESC *tpage;

	len = 0;
	for (tpage = cur_buff->firstp; tpage != cur_page; tpage = tpage->nextp)
		len += tpage->plen;
	return(len + cur_char);
	}

BToStart()			/* Set the point to the start of the buffer */
{
	make_cur(cur_buff->firstp);
	make_offset(0);
	savecol = 0;
	}

BToEnd()				/* Set the point to the end of the buffer */
{
	make_cur(cur_buff->lastp);
	make_offset(cur_plen);
	savecol = -1;
	}

BShoveIt()			/* Point to off the end of the buffer */
{
	make_cur(cur_buff->lastp);
	make_offset(cur_plen + 1);
	savecol = -1;
	}

#ifndef BIsStart
BIsStart()			/* Is the point at the beginning of the buffer? */
{
	return(cur_char == 0 && cur_page == cur_buff->firstp);
	}
#endif

#ifndef BIsEnd
BIsEnd()				/* Is the point at the end of the buffer? */
{
	return(cur_char >= cur_plen && cur_page == cur_buff->lastp);
	}
#endif

BGetCol()				/* return current screen column of point */
{
	IMPORT MRK *BCreMrk();
	FAST MRK *tpnt;

	if (savecol >= 0) return(savecol);
	tpnt = BCreMrk();
	if (BCRSearch(NL)) BMove(1);
	savecol = 0;
	while (BIsBeforeMrk(tpnt)) {
		BMove(1);
		TKbChk();
		}
	BKillMrk(tpnt);
	return(savecol);
	}

BMakeCol(colposs)		/* put cursor in specific column */
	int colposs;
{
	if (BCRSearch(NL)) BMove(1);
	savecol = 0;
	while (savecol<colposs && Buff() != NL && !BIsEnd()) {
		BMove(1);
		TKbChk();
		}
	}

long BLength(void *vtbuff)	/* Returns the length of the buffer */
{
	BUFF *tbuff = (BUFF *)vtbuff;
	long len;
	FAST PAGE_DESC *tpage;

	len = 0;
	for (tpage = tbuff->firstp; tpage; tpage = tpage->nextp)
		if (tpage == cur_page) len += cur_plen;
		else len += tpage->plen;
	return(len);
	}

BCSearch(what)			/* Search for what forward */
	int what;
{
	while (!BIsEnd() && Buff() != what && ToLower(Buff()) != what) {
		make_offset(cur_char + 1);
		if (cur_char >= cur_plen && cur_page->nextp) {
			make_cur(cur_page->nextp);
			make_offset(0);
			}
		TKbChk();
		}
	savecol = -1;
	if (!BIsEnd()) {
		BMove(1);
		return(TRUE);
		}
	else return(FALSE);
	}

BCRSearch(what)		/* search for what backwards*/
	int what;
{
	do {
		if (BIsStart()) return(FALSE);
		BMove(-1);
		TKbChk();
		} while (Buff() != what && ToLower(Buff()) != what);
	return(TRUE);
	}


void *BCreMrk(void)			/* Create a mark at the current point */
{
	FAST MRK *mptr;

	for (mptr = &marks[MAXMARK-1]; mptr >= marks && mptr->mpage; --mptr);
	if (mptr<marks) {
		Error("No more marks");
		mptr = marks;
		}
	mptr->mbuff = cur_buff;
	mptr->mpage = cur_page;
	mptr->moffset = cur_char;
	return(mptr);
	}

#ifndef BScrnMrk
void *BScrnMrk(int indx)	/* get the mark for this screen row */
{
	return(&scrnmarks[indx]);
	}
#endif

int BTstMrk(void *vtmark)	/* Test modified flag on screen mark */
{
	MRK *tmark = (MRK *)vtmark;
	BOOL temp;

	temp = tmark->modf;
	tmark->modf = FALSE;
	return(temp);
	}

int BSetMod(void *vtmark)	/* Set the modified flag on screen mark */
{
	MRK *tmark = (MRK *)vtmark;
	tmark->modf = TRUE;
	}

int BMrkToPnt(void *vtmark)	/* Put the mark where the point is */
{
	MRK *tmark = (MRK *)vtmark;
	tmark->mbuff = cur_buff;
	tmark->mpage = cur_page;
	tmark->moffset = cur_char;
	}

int BPntToMrk(void *vtmark)	/* Put the point to the mark */
{
	MRK *tmark = (MRK *)vtmark;
	if (tmark->mpage == NULL) {
		Error("Invalid mark");
		return;
		}
	if (tmark->mbuff != cur_buff) BSwitchTo(tmark->mbuff);
	_make_cur(tmark->mpage);
	_make_offset(tmark->moffset);
	savecol = -1;
	}

int BSwapPnt(void *vtmark)	/* swap the point and the mark */
{
	MRK *tmark = (MRK *)vtmark;
	MRK		tmp;

	tmp.mbuff = cur_buff;
	tmp.mpage = tmark->mpage;
	tmp.moffset = tmark->moffset;
	BMrkToPnt(tmark);
	BPntToMrk(&tmp);
	}

int BIsAtMrk(void *vtmark)	/* Is the point at the mark? */
{
	MRK *tmark = (MRK *)vtmark;
	return(tmark->mpage == cur_page && tmark->moffset == cur_char);
	}

int BIsBeforeMrk(void *vtmark)	/* Is the point before the mark? */
{
	MRK *tmark = (MRK *)vtmark;
	FAST PAGE_DESC *tpage;

	if (tmark->mpage == NULL || tmark->mbuff !=  cur_buff)
		Error("Mark in wrong buff!");
	if (tmark->mpage == cur_page) return(cur_char<tmark->moffset);
	for (tpage = cur_page; tpage && tpage != tmark->mpage;
		tpage = tpage->nextp);
	return(tpage != NULL);
	}

int BIsAfterMrk(void *vtmark)	/* Is the point after the mark? */
{
	MRK *tmark = (MRK *)vtmark;
	FAST PAGE_DESC *tpage;

	if (tmark->mpage == NULL || tmark->mbuff != cur_buff)
		Error("Mark in wrong buff!");
	if (tmark->mpage == cur_page) return(cur_char>tmark->moffset);
	for (tpage = cur_page; tpage && tpage != tmark->mpage;
		tpage = tpage->prevp);
	return(tpage != NULL);
	}

int BKillMrk(void *vtmark)	/* Free up the mark */
{
	MRK *tmark = (MRK *)vtmark;
	tmark->mpage = NULL;
	}

int BReadFile(char *tfname)	/* Load the buffer with the file tfname */
{

	FAST MRK	*btmark;
	FAST FILE	fd;
	FAST COUNT	len;
/*	TEXT		*tptr;*/

	make_cur(cur_buff->firstp);
	while (cur_page->nextp)
		free_page(cur_buff, cur_page->nextp);
	for (btmark = &marks[MAXMARK-1]; btmark >= scrnmarks; --btmark)	/*BAD*/
		if (btmark->mpage != NULL && btmark->mbuff == cur_buff)
			{
			btmark->mpage = cur_page;
			btmark->moffset = 0;
			btmark->modf = TRUE;
			}
	if ((fd = open(tfname, READ, binaryf)) < 0)
		{
		make_offset(0);
		cgstart = cpstart;
		cgend = cpstart + PSIZE;
		cur_plen = 0;
		cur_modf = cur_buff->bmodf = FALSE;
		close(fd);
		return(FALSE);
		}
	while ((len = read(fd, cpstart, PSIZE)) > 0)
		{
		cgstart = cpstart + len;
		cgend = cpstart + PSIZE;
		cur_plen = len;
		make_offset(0);
		cur_modf = TRUE;
		if (new_page(cur_buff, cur_page, NULL) == NULL)
			break;
		make_cur(cur_page->nextp);
		}
	if (len < 0)
		Error("Bad file read");	
	close(fd);
	make_cur(cur_buff->firstp);
	make_offset(0);
	savecol = 0;
	cur_buff->bmodf = FALSE;
	return(TRUE);
	}

int BWriteFile(char *tfname)	/* Write the buffer onto the file on fd */
{
	FILE	fd;
	COUNT	plen;
	MRK		*btmark;
	FAST PAGE_DESC *tpage;

/*	if (DFLAG) putf(&trace, "BWriteFile(%p)\n", tfname);*/

	if (!*tfname || (fd = create(tfname, WRITE, binaryf)) < 0)
		return(FALSE);
	btmark = BCreMrk();
	tpage = cur_buff->firstp;
	while (tpage) {
		make_cur(tpage);
		make_offset(0);
		tpage = cur_page->nextp;
		plen = cgstart-cpstart;
		if (plen>0) if (plen != write(fd, cpstart, plen)) {
			plen = -1;
			break;
			}
		plen = cpstart-cgend + PSIZE;
		if (plen>0) if (plen != write(fd, cgend, plen)) {
			plen  = -1;
			break;
			}
		}
	if (plen<0) Error("Write error");
	else cur_buff->bmodf = FALSE;
	close(fd);
	BPntToMrk(btmark);
	BKillMrk(btmark);
	return(TRUE);
	}

int BModp(void *vtbuff)		/* has the buffer been modified? */
{
	BUFF *tbuff = (BUFF *)vtbuff;
	return(tbuff->bmodf);
	}

#ifndef Buff
Buff()				/* Return the character at the point */
{
	return(*cur_cptr);
	}
#endif

	/* local routines: not callable from outside right now */
#ifdef NOTYPE
DskWarn()				/* print going to disk warning */
	{
	TKbChk();
	TDisStr(TMaxRow()-1, TMaxCol()-25, "Swapping...");
	}

DskUnWarn(trow, tcol)	/* clear disk warning */
	int trow, tcol;
{
	TKbChk();
	TSetPoint(TMaxRow()-1, TMaxCol()-25);
	TCLEOL();
	TSetPoint(trow, tcol);
	TForce();
	}
#endif

GetGap()				/* Get the gap at the point */
{
	if (cur_cptr == cgend) return;
	if (cur_cptr<cgstart) {
		cgend -= cgstart-cur_cptr;
		mince_movmem(cur_cptr, cgend, cgstart-cur_cptr);
		cgstart = cur_cptr;
		cur_cptr = cgend;
		}
	else {
		mince_movmem(cgend, cgstart, cur_cptr-cgend);
		cgstart += cur_cptr-cgend;
		cgend = cur_cptr;
		}
	}

VSetMod(flag)				/* insert the correct modified flags */
	FAST int flag;
{
	if (divide>0) SubSet(0, divide, flag);
	if (divide<TMaxRow()-2) SubSet(divide + 1, TMaxRow()-2, flag);
	}

SubSet(from, to, flag)		/* set one windows modified flags */
	int from, to, flag;
{
	FAST MRK	*btmark, *ltmark;

	if (scrnmarks[from].mbuff != cur_buff) return;
	ltmark = &scrnmarks[to];
	for (btmark = &scrnmarks[from]; btmark <= ltmark &&
		btmark->mpage != cur_page; ++btmark);
	TKbChk();
	if (btmark>ltmark) {
		for (btmark = &scrnmarks[from]; btmark <= ltmark &&
			(btmark->mbuff != cur_buff || BIsAfter(btmark)); ++btmark);
		if (btmark > &scrnmarks[from]) {
			while ((--btmark)->mbuff != cur_buff);
			btmark->modf = TRUE;
			}
		}
	else {
		while (btmark->mpage == cur_page && btmark->moffset <= cur_char &&
			btmark <= ltmark) ++btmark;
		if (--btmark >=  &scrnmarks[from]) btmark->modf = TRUE;
		if (flag) while (btmark > &scrnmarks[from] &&
			 btmark->mpage == cur_page && btmark->moffset == cur_char)
			(--btmark)->modf = TRUE;
		}
	TKbChk();
	}

make_offset(dist)		/* make the point be dist chars into the page */
	FAST int dist;
	{
	/*	if (DFLAG) putf(&trace, "make_offset(I=>%i)\n", dist);*/

	cur_char = dist;
	if ((cur_cptr = cpstart + dist) >= cgstart) cur_cptr += cgend-cgstart;
	}

void mince_movmem(void *vfrom, void *vto, int len)	/* move len bytes, don't bash */
{
	register char *from = (char *)vfrom;
	register char *to = (char *)vto;
	if (from>to)
		while (len--) *to++ = *from++;
	else {
		from += len;
		to += len;
		while (len--) *--to = *--from;
		}
	}

/* END OF VBUFF2.C - buffer abstraction, part two */
