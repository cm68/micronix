/* term.c	This is the low level terminal support package.

	Copyright 1980 by Jason T. Linhart
	Updated to version two 5/15/80 JTL
	Modified for TERMDATA 821201 UNISOFT of Sweden

	This is the terminal support package.  It deals with where the
	cursor is and how to get it somewhere new, and with clearing.
	The Micronix console is ANSI/VT100; the size is asked with an
	ANSI cursor-position report and falls back to 80 by 24.  There
	is no termcap lookup and no terminal database. */

#include "std.h"
#include "flags.h"
#include "mince.h"
#include "trace.h"

IMPORT COUNT	tabincr;

LOCAL UTINY	clrcol[ROWMAX] = {0}, dircol[ROWMAX] = {0};

LOCAL COUNT	prow = 0, pcol = 0, ncols = 80, nrows = 24;
LOCAL COUNT	srow = 0, scol = 0;

IMPORT BOOL	flag8;

#define	ANSI_CLEOL	"\033[K"
#define	ANSI_CLEOW	"\033[J"
#define	ANSI_CLRWIND	"\033[H\033[2J"

LOCAL VOID
TPutStr(char *s)
{
	while (*s)
		TPutChar(*s++);
}

LOCAL VOID
TPutNum(int n)
{
	/*
	 * The console is 80 by 24, so every number here is one or two
	 * digits.  Print them in the order they are read, not reversed
	 * through a buffer.
	 */
	if (n >= 100) {
		TPutChar('0' + n / 100);
		n %= 100;
	}
	if (n >= 10) {
		TPutChar('0' + n / 10);
		n %= 10;
	}
	TPutChar('0' + n);
}

/*
 * The size the terminal reports, clamped to the screen arrays.  A
 * terminal that cannot be asked, or answers with nonsense, keeps the
 * 24 by 80 default.
 */
int
TSizeSet(int rows, int cols)
{
	if (rows < 3 || cols < 16) {
		rows = 24;
		cols = 80;
	}
	if (rows > ROWMAX)
		rows = ROWMAX;
	if (cols > COLMAX)
		cols = COLMAX;
	nrows = rows;
	ncols = cols;
	return 0;
}

int
TInit(char *term)
{
	TKbInit();
	TSize();			/* ask the terminal, else 24 by 80 */
	srow = scol = 255;		/* impossible, so the first T_Force moves */
	TClrWind();
	return 0;
}

TFini()					/* set terminal back to defaults */
{
	TSetPoint(nrows-1, 0);
	T_Force();
	TCLEOL();
	K_Flush();
	TKbFinit();
}

VOID
TForce()
{
	T_Force();
	K_Flush();
}

TSetPoint(irow, icol)			/* Set the position of the active point */
	int irow, icol;
{
	prow = irow;
	pcol = icol;
}

TGetRow()				/* Return the row the terminal is on */
{
	return(prow);
}

TGetCol()				/* Return the column the terminal is on */
{
	return(pcol);
}

TMaxRow()				/* Return the max # of rows on the terminal */
{
	return(nrows);
}

TMaxCol()				/* Return the max # of columns on the terminal */
{
	return(ncols);
}

TBell()					/* Ring the terminal bell */
{
	TPutChar('\007');
}

TPrntChar(ichar)			/* Print a character */
	register int ichar;
{
	register int tcol, i;

	ichar &= BYTMASK;
	if ((ichar > ' ' && ichar <= '~') ||
		flag8 && !(ichar == 0 || (7 <= ichar && ichar <= 13)
				 || (27 <= ichar && ichar <=31)))
		{
fult:	T_Force();
		TPutChar(ichar);
		if (pcol < dircol[prow])
			dircol[prow] = pcol;
		++pcol;
		if (clrcol[prow] < pcol)
			clrcol[prow] = pcol;
fult2:	++scol;
		}
	else if (ichar == ' ')
		{
		tcol = pcol;
		if (tcol < dircol[prow])
			++pcol;
		else
			{
			if (tcol == dircol[prow])
				dircol[prow]++;
				{
				T_Force();
				TPutChar(ichar);
				++pcol;
				goto fult2;
				}
			}
		}
	else if (ichar == '\t')
		{
		tcol = tabincr - (pcol % tabincr);
		if ((dircol[prow] <= pcol + tcol) && (pcol < clrcol[prow])
			|| tcol == 1 && scol == pcol)
			{
			T_Force();
			for (i = tcol; i--; )
				TPutChar(' ');
			scol += tcol;
			}
		if (pcol <= dircol[prow])
			dircol[prow] = tcol + pcol;
		pcol += tcol;
		}
	else if (ichar == NL)			/* BUG! */ /* ? */
		{
		prow++;
		pcol = 0;
		TCLEOL();
		}
	else
		{
		if (ichar & ~127)
			{
			TPrntChar('~');
			ichar &= 127;
			}
		if (ichar < ' ' || ichar == 127)
			{
			TPrntChar('^');
			TPrntChar(ichar^'@');
			}
		else
			goto fult;
		}
}

TWidth(colcnt,tchar)			/* determine width of tchar */
	int colcnt;
	register int tchar;
{
	int wid, delta;

	tchar &= BYTMASK;
	if ((' ' <= tchar && tchar <= '~') ||
		flag8 && !(tchar == 0 || (7 <= tchar && tchar <= 13)
			 	|| (27 <= tchar && tchar <=31)))
		return (1);
	else if (tchar == NL)
		return (-colcnt);
	else if (tchar == TAB)
		{
		colcnt %= ncols;
		wid = tabincr - (colcnt % tabincr);
		delta = ncols-colcnt;
		if (delta<wid) wid = delta+tabincr;
		}
	else
		{
		wid = 1;
		if (tchar &~127) wid++, tchar &= 127;
		if (tchar < ' ' || tchar == 127) wid++;
		delta = ncols - (colcnt % ncols);
		if (delta < wid) wid += delta;
		}
	return (wid);
}

TCLEOL()				/* Clear to end of line */
{
	if (pcol < clrcol[prow])
		{
		T_Force();
		TPutStr(ANSI_CLEOL);
		clrcol[prow] = pcol;
		}
}

TClrLine()				/* Goto the beginning of the line and clear it */
{
	pcol = 0;
	TCLEOL();
}

TCLEOW()				/* Clear to end of window */
{
	T_Force();
	TPutStr(ANSI_CLEOW);
}

TClrWind()				/* Home and clear window */
{
	FAST COUNT	i, n;

	TPutStr(ANSI_CLRWIND);
	n = nrows;
	for (i = 0; i < n; ++i)
		clrcol[i] = 0;
	for (i = 0; i < n; ++i)
		dircol[i] = 0;
	prow = 0;
	pcol = 0;
	srow = 0;
	scol = 0;
}

int TPrntStr(char *string)		/* Print a string */
{
	while (*string)
		TPrntChar(*string++);
}

int TDisStr(int row, int col, char *string)	/* Display a string at row,col */
{
	TSetPoint(row,col);
	while (*string)
		TPrntChar(*string++);
}

VOID T_Force()				/* Position the cursor to the point */
{
	if (pcol >= ncols)
		{
		pcol = 0;
		Error("Off Screen");
		}
	if (srow == prow && scol == pcol)
		return;
	TPutChar('\033');
	TPutChar('[');
	TPutNum(prow + 1);
	TPutChar(';');
	TPutNum(pcol + 1);
	TPutChar('H');
	srow = prow;
	scol = pcol;
}

/* END OF TERM.C - terminal support code */
