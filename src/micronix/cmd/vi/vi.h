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

/* viex.c: the ex command loop, called from the normal-mode key. */
void vi_cmdline(int first);

/* Helpers vi.c owns and viex.c uses. */
MRK *vi_mark(void);
void vi_unkill(MRK *m);
void vi_line_start(void);
void vi_line_end(void);
int vi_next_line(void);
int vi_prev_line(void);
int vi_search(int dir, char *pat);
void vi_jbegin(void);
void vi_jend(void);
void vi_str(char *d, char *s);
void vi_message(char *s);
void vi_num(char *d, long n);
void vi_load(char *name);
void vi_quit(void);
void vi_scr_reset(void);
extern long vi_jstart;
extern COUNT tabincr;

extern BUFF *filebuf, *yankbuf, *undobuf;

extern char vi_file[64];
extern char vi_msg[80];
extern char vi_lastpat[80];
extern char vi_cmd[80];
extern char vi_lastcmd[80];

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
