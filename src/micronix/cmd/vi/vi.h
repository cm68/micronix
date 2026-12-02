/*
 * vi.h - the vi command layer over the MINCE virtual buffer.
 *
 * The buffer, terminal and system code beside this file come from
 * MINCE: a page table, a swap file and marks that stay valid as text
 * moves.  The command layer is vi's, not MINCE's Emacs bindings.
 */
#ifndef _VI_H
#define _VI_H

#include "std.h"
#include "mince.h"

#define CTRL(c)		((c) & 037)
#define ESCAPE		033

#define VI_NORMAL	0
#define VI_INSERT	1

#define YANK_CHAR	0
#define YANK_LINE	1

extern BUFF *filebuf, *yankbuf, *undobuf;

extern char vi_file[];
extern char vi_msg[];
extern char vi_lastpat[];
extern char vi_cmd[];
extern char vi_lastcmd[];

extern int vi_modified;
extern int vi_state;
extern int vi_rows, vi_cols;
extern int vi_prenum;
extern int vi_yankline;
extern int vi_undovalid;
extern int vi_recenter;

extern MRK *vi_topmark;
extern MRK *vi_insmark;
extern long vi_insstart;

int vi_line(int, char *);

#endif
