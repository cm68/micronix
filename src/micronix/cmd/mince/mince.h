/*	MINCE.h	- This is the global types for mince,
 *	to be include in every file.
 */
#define	TYPEDEF typedef

/*	Universal definitions
 */
#define	TRUE		(-1)
#define	FALSE		(0)
#define	HOME		0,0
#define	FORWARD		(-1)
#define	BACKWARD	(0)

/*	MINCE	globals
 */
#define	MODEMAX		20
#define	STRMAX		40
#define	MAXMODES	4
#ifdef LARGE
#define	BUFFSMAX	15
#define	BUFNAMMAX	11
#define	FILMAX		64
#else
#define	BUFFSMAX	9
#define	BUFNAMMAX	9
#define	FILMAX		16
#endif

/*********************************************************************/
/*	DUE TO TYPE MATCH */
#include "vbuff.h"
/*********************************************************************/

TYPEDEF struct cbuffer {
	BUFF	*bbuff;
	MRK		*bmark;
	TEXT	bname[BUFNAMMAX], fname[FILMAX], bmodes[MAXMODES];
	} CBUFFER;

#define	FILLINIT	65
#define	INDENTINIT	4
#define	INITTABS	4
#define	PREFLINE	10

/*	TTY globals
 */
#define	BELL	'\7'
#define	BS		'\10'
#define	TAB		'\11'
#define	LF		'\12'
#define	CR		'\15'
#define	ESC		'\33'
#define	DEL		'\177'


#define	MAXBUFF (BUFFSMAX+1)

#ifdef LARGE
#define	MAXMARK	24
#define	COLMAX	132
#define	ROWMAX	80		/* Previously 24, but what about AAA */
#else
#define	MAXMARK	24
#define	COLMAX	132
#define	ROWMAX	32		/* Still 24, for non IDRIS systems */
#endif

#define	NL		'\12'


/*	Special types
 */
TYPEDEF	VOID	(*PF)();


/*	Special Functions
 */
#ifdef LARGE
#define	TKbChk(x)	/*x*/

#define ScrnRange() DoScrnRange(FALSE)
#define IncrDsp()	DoIncrDsp(FALSE)
#endif

#ifdef INLINE
#define BScrnMrk(indx) (&scrnmarks[indx])
#define Buff()	(*cur_cptr)
#define BIsStart() (cur_page==cur_buff->firstp && cur_char==0)
#define BIsEnd() (cur_page==cur_buff->lastp && cur_char>=cur_plen)
#endif


#define ToLower(tchar)	tolower(tchar)
#define ToUpper(tchar)	toupper(tchar)
#define strlen(a)		lenstr(a)

#define strcmp(a,b)		(!cmpstr(a,b))

#ifdef INLINE
IMPORT COUNT prow, pcol, nrows, ncols;

#define TGetRow() (prow)
#define TGetCol() (pcol)
#define TMaxRow() (nrows)
#define TMaxCol() (ncols)
#endif

#define METAOFF	256
#define CTLXOFF	512
#define LASTOFF	768

