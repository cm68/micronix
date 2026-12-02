/* VBUFF1.C	This is the buffer abstraction, part one.

	Copyright (c) 1981 by Mark of the Unicorn
	Updated to version two  5/14/80  JTL
	Updated to virtual buff 8/28/80  JTL
	Updated to version three 1/7/81  JTL

	This supports a general use virtual buffer gap text buffer.
This allows the very rapid insertion and deletion of text in huge
files at a slight expense for moving around in the buffer.
	The buffers are broken up into a series of pages which are
stored on the disk or in memory. Each page has a gap in the
middle. Pages are swapped on an LRU basis with usage being
determined by the active point moving onto the page. The current
page is always in memory. */

#include "std.h"
#include "flags.h"
#include	"mince.h"
#include "trace.h"

IMPORT BUFF			*cur_buff;
IMPORT PAGE_DESC	*cur_page;
IMPORT MRK			marks[], scrnmarks[];
IMPORT TEXT			*cur_cptr, *cpstart, *cgstart, *cgend;
IMPORT BOOL			cur_modf;
IMPORT COUNT		savecol, cur_char, cur_plen;


LOCAL FILE		swapf;
LOCAL COUNT		pim_cnt	= 0;

LOCAL PIM		*firstu = NULL, *lastu = NULL;
LOCAL PIM		pages[PAGEMAX];
LOCAL TEXT		swapmap[SWAPMAX/8];

GLOBAL ARGINT	pagemax	= PAGEMIN;

LOCAL BUFF		buffers[MAXBUFF];

#define	ALLBITS	255

/* Forward declarations for internal functions */
PAGE_DESC *new_page(BUFF *tbuff, PAGE_DESC *ppage, PAGE_DESC *npage);
int make_cur(PAGE_DESC *tpage);
int make_offset(int dist);
int free_page(BUFF *tbuff, PAGE_DESC *tpage);
int page_split(int amount);
int VSetMod(int flag);
int GetGap(void);
void mince_movmem(void *src, void *dst, int len);
int into_mem(PAGE_DESC *tpage);
long BLocation(void);


BInit(swpfd)			/* set up the universe */
	FILE swpfd;
{
	FAST COUNT	cnt;
	FAST PIM	*tpim;

#ifdef DEBUG
	if (TFLAG) putf(TRACE, "BInit(F=>%i)\n", swpfd);
#endif
	swapf = swpfd;
	cur_buff = NULL;
	cur_page = NULL;
	if (pagemax < PAGEMIN)
		pagemax = PAGEMIN;
	else if (pagemax > PAGEMAX)
		pagemax = PAGEMAX;
	for (cnt = MAXBUFF - 1; cnt >= 0; --cnt) buffers[cnt].page_cnt = 0;
	for (cnt = MAXMARK - 1; cnt >= 0; --cnt) marks[cnt].mpage = NULL;
	for (cnt = SWAPMAX/8 - 1; cnt >= 0; --cnt) swapmap[cnt] = 0;
	TKbChk();
	for (pim_cnt = 0, tpim = pages;
			(pim_cnt < pagemax) && (tpim->pdata = nalloc(PSIZE, NULL));
			++pim_cnt, ++tpim) {

		tpim->lfile = MEMORY;
		tpim->pim_modf = FALSE;
		tpim->nextu = tpim+1;
		tpim->prevu = tpim-1;
		}
	firstu = pages;
	firstu->prevu = NULL;
	lastu = tpim - 1;
	lastu->nextu = NULL;
	}

BFini()				/* Delete the swap file */
{
	close(swapf);
	remove(uname());
	}

void *BCreate(void)			/* Create a buffer. Returns a pointer to the
						buffer descriptor. */
{
	FAST COUNT cnt;
	FAST BUFF *bptr;
	FAST PAGE_DESC *tpage;

/*	if (DFLAG) putf(&trace, "BCreate()\n");*/
	
	for (cnt = MAXBUFF - 1; cnt >= 0 && buffers[cnt].page_cnt != 0; --cnt);
	if (cnt < 0)
		return (NULL);
	bptr = &buffers[cnt];
	if (!(tpage = new_page(bptr, NULL, NULL)))
		return (NULL);
	bptr->page_cnt = 1;
	bptr->bmodf = FALSE;
	bptr->pnt_page = tpage;
	bptr->pnt_offset = 0;
	return (bptr);
	}

int BSwitchTo(void *vtbuff)	/* Make tbuff the current buffer */
{
	BUFF *tbuff = (BUFF *)vtbuff;
/*	if (DFLAG) putf(&trace, "BSwitchTo(BF=>%o)\n", tbuff);*/

	if (!tbuff || !tbuff->page_cnt) {
		Error("Invalid Buffer");
		return 0;
		}
	if (cur_buff) {
		cur_buff->pnt_page=cur_page;
		cur_buff->pnt_offset=cur_char;
		}
	make_cur(tbuff->pnt_page);
	make_offset(tbuff->pnt_offset);
	cur_buff=tbuff;
	savecol = -1;
	return 0;
	}

int BDelBuff(void *vtbuff)	/* Delete the buffer and its pages */
{
	BUFF *tbuff = (BUFF *)vtbuff;
/*	if (DFLAG) putf(&trace, "BDelBuff(BF=>%o)\n", tbuff);*/

	if (tbuff==cur_buff || tbuff==NULL) {
		Error("Del cur buff");
		return;
		}
	while (tbuff->firstp) free_page(tbuff,tbuff->firstp);
	tbuff->page_cnt=0;
	}

BMove(dist)			/* Move the point relative to its current pos */
	FAST int dist;				/* Distance to move the point */
{
	FAST int toff;

	if (dist==1) {
		if (cur_char>=cur_plen) return;
		if (savecol>=0) savecol += TWidth(savecol,*cur_cptr);
		if (++cur_char<cur_plen) {
			if (++cur_cptr==cgstart) cur_cptr=cgend;
			return;
			}
		--cur_char;
		}
	else savecol = -1;
	toff = cur_char+dist;
	if (toff>=0 && toff<cur_plen) {
		make_offset(toff);
		return;
		}
	if (toff>=cur_plen && cur_buff->lastp==cur_page) {
		make_offset(cur_plen);
		return;
		}
	TKbChk();
	if (toff<0) {
		if (cur_page==cur_buff->firstp) {
			make_offset(0);
			return;
			}
		make_cur(cur_page->prevp);
		make_offset(cur_plen);
		}
	else {
		toff -= cur_plen;			/* must use this cur_plen */
		make_cur(cur_page->nextp);
		make_offset(0);
		}
	if (toff) BMove(toff);
	}

int BDelToMrk(void *vtmark)	/* delete from the point to the mark */
{
	MRK *tmark = (MRK *)vtmark;
	if (BIsAfter(tmark)) BSwapPnt(tmark);
	if (BIsBefore(tmark))
		if (cur_page==tmark->mpage) BDelete(tmark->moffset-cur_char);
		else {
 			BDelete(cur_plen-cur_char);
			BDelToMrk(tmark);
			}
	}

BDelete(quantity)		/* Delete quantity characters */
	unsigned quantity;			/* Amount to delete to the left or right */
{
	FAST int quan, noffset;
	FAST MRK *btmark;
	FAST PAGE_DESC *tpage;

	if (quantity==0) return;
	GetGap();
	quan=quantity;
	if (cur_char+quantity>cur_plen) quan=cur_plen-cur_char;
	if (quan<0) quan=0;
	if (BUndoNote && quan > 0)
		BUndoNote(2, BLocation(), cur_cptr, quan);
	cgend += quan;
	cur_plen -= quan;
	if (cur_page==cur_buff->lastp) quantity=quan;

	quantity-=quan;
	cur_buff->bmodf=TRUE;
	cur_modf=TRUE;
	if (cur_plen==0 && (cur_page->nextp || cur_page->prevp)) {
		tpage=cur_page->nextp;
		noffset=0;
		if (tpage==NULL) {
			tpage=cur_page->prevp;
			noffset=tpage->plen;
			}
		TKbChk();
		for (btmark = &marks[MAXMARK-1]; btmark>=scrnmarks; --btmark) /*BAD*/
			if (btmark->mpage==cur_page) {
				btmark->mpage=tpage;
				btmark->moffset=noffset;
				}
		free_page(cur_buff,cur_page);
		cur_page=NULL;
		}
	else {
		tpage=cur_page;
		noffset=cur_char;
		if (noffset>=cur_plen && cur_page->nextp) {
			tpage=cur_page->nextp;
			noffset=0;
			}
		TKbChk();
		for (btmark = &marks[MAXMARK-1]; btmark>=scrnmarks; --btmark) /*BAD*/
			if (btmark->mpage==cur_page && btmark->moffset>=cur_char)
				if (btmark->moffset >= cur_char+quan)
					btmark->moffset-=quan;
				else {
					btmark->mpage=tpage;
					btmark->moffset=noffset;
					}
		}
	make_cur(tpage);
	make_offset(noffset);
	if (quantity) BDelete(quantity);
	else VSetMod(TRUE);
	}

BInsert(new)			/* Insert new in the buffer */
	int new;
{
	FAST MRK *btmark, *enmark;

	if (cgstart==cgend && !page_split(PSIZE/2)) return;
	if (BUndoNote) {
		TEXT ch = new;

		BUndoNote(1, BLocation(), &ch, 1);
	}
	if (cur_cptr != cgend)
		GetGap();
	*cgstart++ = new;
	++cur_plen;
	make_offset(cur_char+1);
	if (savecol>=0) savecol += TWidth(savecol,new);
	cur_buff->bmodf=TRUE;
	cur_modf=TRUE;
	TKbChk();
	enmark = scrnmarks;
	for (btmark = &marks[MAXMARK-1]; btmark >= enmark; --btmark) /*BAD*/
		if (btmark->mpage == cur_page && btmark->moffset >= cur_char)
			++(btmark->moffset);
	VSetMod(FALSE);
	}

int BCopyRgn(void *vtmark, void *vtbuff)	/* copy from point to tmark to tbuff */
{
	MRK *tmark = (MRK *)vtmark;
	BUFF *tbuff = (BUFF *)vtbuff;
	BUFF		*sbuff;
	MRK			*ltmark;
	int			flip, src, dst;
	TEXT		*spnt;
	FAST MRK	*btmark;
	IMPORT MRK	*BCreMrk();

	if (tbuff==cur_buff) {
		Error("Can't copy to self");
		return;
		}
	if (flip=BIsAfter(tmark)) BSwapPnt(tmark);
	ltmark=BCreMrk();
	sbuff=cur_buff;
	while (BIsBeforeMrk(tmark)) {
		if (cur_page==tmark->mpage) src=tmark->moffset-cur_char;
		else src=cur_plen-cur_char;
		GetGap();
		cur_modf=TRUE;
		spnt=cgend;

		TKbChk();
		BSwitchTo(tbuff);
		dst=PSIZE-cur_plen;
		if (dst==0)
			if (page_split(cur_char+((cur_char<PSIZE/2)?1:-1)))
				dst=PSIZE-cur_plen;
			else {
				BSwitchTo(sbuff);
				break;
				}
		GetGap();
		if (src<dst) dst=src;
		if (BUndoNote && dst > 0)
			BUndoNote(1, BLocation(), spnt, dst);
		mince_movmem(spnt,cgstart,dst);
		cur_plen+=dst;
		cgstart+=dst;
		TKbChk();
		for (btmark = &marks[MAXMARK-1]; btmark>=scrnmarks; --btmark) /*BAD*/
			if (btmark->mpage==cur_page && btmark->moffset>cur_char)
				btmark->moffset+=dst;
		make_offset(cur_char+dst);
		VSetMod(FALSE);
		cur_modf=TRUE;
		cur_buff->bmodf=TRUE;
		BSwitchTo(sbuff);
		BMove(dst);
		}
	BPntToMrk(ltmark);
	BKillMrk(ltmark);
	if (flip) BSwapPnt(tmark);
	}

BFlush()				/* write out a modified page */
{
	FAST PIM	*tpim;
#ifdef	NOTYPE
	COUNT		trow, tcol;
#endif

	for (tpim=lastu; tpim->prevu && (tpim->lfile != SWAP || !tpim->pim_modf);
		tpim=tpim->prevu);
	TKbChk();
	if (!tpim->prevu) return;	/* couldn't find any */
	if (tpim->ldesc->plen!=0) {
#ifdef NOTYPE
		trow=TGetRow();
		tcol=TGetCol();
		DskWarn();
#endif
		if (lseek(swapf,(long)(tpim->lpage)*PSIZE+SWAPBASE,0)<0 ||
			 write(swapf,tpim->pdata,PSIZE)<0) {
			Error("Swap Write Error");
			return;
			}
#ifdef NOTYPE
		DskUnWarn(trow,tcol);
#endif
		}
	tpim->pim_modf = FALSE;
	}

	/* local routines: not callable from outside right now */
int make_cur(PAGE_DESC *tpage)	/* make tpage the current page */
{
	FAST PIM		*tpim;

/*	if (DFLAG) putf(&trace, "make_cur(PD=>%o)\n", tpage);*/
	
	if (cur_page==tpage) return;
	if (cur_page) {
		cur_page->plen=cur_plen;
		cur_page->gstart=cgstart-cpstart;
		pages[cur_page->apage].pim_modf=cur_modf;
		}
	into_mem(tpage);
	cur_page=tpage;
	tpim = &pages[cur_page->apage];
	cpstart=tpim->pdata;
	cur_modf=tpim->pim_modf;
	cur_plen=cur_page->plen;
	cgstart=cpstart+cur_page->gstart;
	cgend=cgstart-cur_plen+PSIZE;

	/*maintain LRU*/
	if (tpim==firstu) return;
	if (tpim->nextu==NULL) lastu=tpim->prevu;
	else tpim->nextu->prevu=tpim->prevu;
	tpim->prevu->nextu=tpim->nextu;
	tpim->prevu=NULL;
	tpim->nextu=firstu;
	firstu->prevu=tpim;
	firstu=tpim;
	}

int into_mem(PAGE_DESC *tpage)	/* get the page into memory */
{
	FAST PIM		*tpim;
#ifdef	NOTYPE
	COUNT			trow, tcol;
#endif

/*	if (DFLAG) putf(&trace, "into_mem(PD=>%o)\n", tpage);*/
	
	if (tpage->afile==MEMORY) return;
	tpim=get_memp();
	tpim->lfile=SWAP;
	tpim->lpage=tpage->apage;
	tpim->pim_modf=FALSE;
	tpim->ldesc=tpage;
	if (tpage->plen!=0) {
#ifdef NOTYPE
		trow=TGetRow();
		tcol=TGetCol();
		DskWarn();
#endif
		if (lseek(swapf,(long)(tpim->lpage)*PSIZE+SWAPBASE,0)<0 ||
			 read(swapf,tpim->pdata,PSIZE)!=PSIZE)
			Error("Swap Read Error");
#ifdef NOTYPE
		DskUnWarn(trow,tcol);
#endif
		}
	tpage->afile=MEMORY;
	tpage->apage=tpim-pages;
	}

PIM *
get_memp()			/* find a free memory page */
{
	FAST PIM	*tpim;
	FAST COUNT	cnt;

/*	if (DFLAG) putf(&trace, "get_memp()\n");*/

	cnt=pim_cnt/3+1;
	for (tpim=lastu; --cnt>0 && (tpim->lfile == LOCKED || tpim->pim_modf);
		tpim=tpim->prevu);
	TKbChk();
	if (cnt<=0) {
		BFlush();
		for (tpim=lastu; tpim && (tpim->lfile == LOCKED || tpim->pim_modf);
			tpim=tpim->prevu);
		if (tpim==NULL) {
			Error("Fatal Paging Fault");
			return(NULL);
			}
		TKbChk();
		}
	if (tpim->lfile == SWAP) {
		tpim->ldesc->afile=SWAP;
		tpim->ldesc->apage=tpim->lpage;
		}
	return(tpim);
	}

PAGE_DESC *new_page(BUFF *tbuff, PAGE_DESC *ppage, PAGE_DESC *npage)
{	/* make a new page and link it into the chain */
	FAST COUNT cnt;
	FAST PAGE_DESC *tpage;

	for (cnt=0; cnt<SWAPMAX/8 && (swapmap[cnt] & BYTMASK) == ALLBITS; ++cnt);
	if (cnt==SWAPMAX/8) {
		Error("Swap file full!");
		return(NULL);
		}
	for (cnt <<= 3; swapmap[cnt>>3] & (1<<(cnt&7)); ++cnt);
	swapmap[cnt>>3] |= (1<<(cnt&7));
	tpage = nalloc(sizeof(*tpage),NULL);
	if (tpage==NULL)
		{
		FAST PIM	*tpim;
													Echo("Stealing page");
		tpim=get_memp();
		free(tpim->pdata);
		tpim->lfile = LOCKED;
		if (tpim->nextu) tpim->nextu->prevu=tpim->prevu;
		else lastu=tpim->prevu;
		if (tpim->prevu) tpim->prevu->nextu=tpim->nextu;
		else firstu=tpim->nextu;	/* link out of LRU chain */
		tpage=nalloc(sizeof(*tpage),NULL);				ClrEcho();
		}
	TKbChk();
	tpage->nextp=npage;
	tpage->prevp=ppage;
	if (npage) npage->prevp=tpage;
	else tbuff->lastp=tpage;
	if (ppage) ppage->nextp=tpage;
	else tbuff->firstp=tpage;
	tpage->gstart=tpage->plen=0;
	tpage->afile=SWAP;
	tpage->apage=cnt;
	++(tbuff->page_cnt);
	return(tpage);
	}

int free_page(BUFF *tbuff, PAGE_DESC *tpage)	/* free the page */
{
/*	if (DFLAG) putf(&trace, "free_page(BF=>%o, PD=>%o)\n", tbuff, tpage);*/
	if (tpage->nextp) tpage->nextp->prevp=tpage->prevp;
	else tbuff->lastp=tpage->prevp;
	if (tpage->prevp) tpage->prevp->nextp=tpage->nextp;
	else tbuff->firstp=tpage->nextp;
	--(tbuff->page_cnt);
	if (tpage->afile==MEMORY) {
		FAST PIM	*tpim;
		tpim = &pages[tpage->apage];
		swapmap[tpim->lpage>>3] &= ~(1<<(tpim->lpage&7));
		pages[tpage->apage].lfile=MEMORY;
		pages[tpage->apage].pim_modf=FALSE;
		}
	else swapmap[tpage->apage>>3] &= ~(1<<(tpage->apage&7));
	free(tpage);
	}

int page_split(int amount)	/* split the curent (full) page */
{
	FAST MRK		*btmark;
	FAST PAGE_DESC	*tpage;
	FAST PIM		*tpim;

/*	if (DFLAG) putf(&trace, "page_split(I=>%i)\n", amount);*/

	if ((tpage=new_page(cur_buff,cur_page,cur_page->nextp))==NULL)
		return(FALSE);
	into_mem(tpage);
	tpim = &pages[tpage->apage];
	mince_movmem(cpstart+amount,tpim->pdata,PSIZE-amount);
	tpim->pim_modf=TRUE;
	cur_modf=TRUE;
	cgstart=cpstart+amount;
	cgend=cpstart+PSIZE;
	cur_plen=amount;
	tpage->plen=tpage->gstart=PSIZE-amount;
	TKbChk();
	for (btmark = &marks[MAXMARK-1]; btmark>=scrnmarks; --btmark) /*BAD*/
		if (btmark->mpage==cur_page && btmark->moffset>=amount) {
			btmark->mpage=tpage;
			btmark->moffset-=amount;
			}
	if (cur_char>=amount) {
		make_cur(tpage);
		make_offset(cur_char-amount);
		}
	return(TRUE);
	}

/* END OF VBUFF1.C - virtual buffer abstraction */
