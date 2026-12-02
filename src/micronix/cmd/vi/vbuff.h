/*	This file contains the descriptions of the types
 *	that is used with the virtual buffer technic
 */

/*	Here comes some global constants for vbuff
 */
#define	PSIZE		1024
#define	MEMORY		0
#define	SWAP		1

#ifdef LARGE
#define SWAPMAX		512
#define	PAGEMIN		10
#define	PAGEMAX		30
#else
/*
 * The swap file is on disk, not in the 64K address space: 2048 pages
 * of 1K is a 2M file, which is what the v6 filesystem can carry
 * comfortably.  The original CP/M SMALL build stopped at 256 because
 * of its own disk and BDOS limits; those do not apply here.
 */
#define SWAPMAX		2048
#define	PAGEMIN		5
#define	PAGEMAX		15
#endif

#define	LOCKED		(-1)
#define	SWAPBASE	0

/*	Here comes the types
 */
extern void (*BUndoNote)(int kind, long pos, char *data, int len);

TYPEDEF struct page_desc
	{
	struct page_desc *nextp, *prevp;		/* list of pages in buffer */
	COUNT			afile, apage;			/* actual location of the page */
	COUNT			gstart, plen;			/* current length of the page */
	}	PAGE_DESC;

TYPEDEF	struct buff
	{
	BOOL			bmodf;					/* buffer modified */
	PAGE_DESC		*firstp, *lastp;		/* describe the pages */
	COUNT			page_cnt;				/* number of pages currently */
	PAGE_DESC		*pnt_page;				/* the position of the point */
	COUNT			pnt_offset;				/* ------------------------- */
	}	BUFF;

TYPEDEF	struct pim
	{
	TEXT			*pdata;					/* address of page in memory */
	struct pim		*nextu, *prevu;			/* LRU chain */
	COUNT			lfile, lpage;			/* logical location of page */
	BOOL			pim_modf;				/* modified */
	PAGE_DESC		*ldesc;					/* page descript for this page */
	}	PIM;

TYPEDEF struct mrk
	{
	PAGE_DESC		*mpage;					/* page in the buffer */
	BUFF			*mbuff;					/* buffer the mark is in */
	COUNT			moffset;				/* offset in the page */
	BOOL			modf;					/* screen mark modified flags */
	}	MRK;

#ifdef INLINE
#define _make_cur(xxx) if (cur_page != (xxx)) make_cur(xxx)
#define _make_offset(xxx) \
	{\
	cur_char = (xxx);\
	if ((cur_cptr = cpstart + cur_char) >= cgstart) \
		cur_cptr += cgend - cgstart;\
	}
#define _BIsAtMrk(tm) \
	((tm)->mpage == cur_page && (tm)->moffset == cur_char)
#else
#define _make_cur(xxx) make_cur(xxx)
#define _make_offset(xxx) make_offset(xxx)
#define _BIsAtMrk(tm) BIsAtMrk(tm)
#endif
