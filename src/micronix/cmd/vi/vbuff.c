/*	This file contains the global data for the virtual buffers
 */
#include "std.h"
#include "flags.h"
#include	"mince.h"

GLOBAL PAGE_DESC	*cur_page = NULL;
GLOBAL BUFF			*cur_buff = NULL;

GLOBAL TEXT			*cur_cptr = NULL, *cpstart = NULL;
GLOBAL TEXT			*cgstart = NULL, *cgend = NULL;
GLOBAL BOOL			cur_modf = FALSE;
GLOBAL COUNT		cur_char = 0, cur_plen = 0;

/*		BEWARE OF THE ORDER OF THE FOLLOWING ARRAYS
 *		POSITION DEPENDENCY......................
 */
GLOBAL MRK			scrnmarks[ROWMAX-1], marks[MAXMARK];
GLOBAL void (*BUndoNote)(int kind, long pos, char *data, int len);
