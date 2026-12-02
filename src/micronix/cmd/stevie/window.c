/*
 * this file contains all the terminal specific things needed to render
 * and manage the screen
 *
 * cmd/stevie/window.c
 * Changed: <2022-01-06 16:41:10 curt>
 */

#include "stevie.h"

#ifdef linux
#include <termios.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
struct termios save_term;
#else
#ifdef CPM
#else
#include <types.h>
#include <sys/sgtty.h>
struct sgtty save_sbuf INIT;
#endif
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

char controlbuf[30] INIT;

extern int Columns;
extern int Rows;

windinit()
{
    int i;
    int j;

    /*
     * Initialise tty 
     * Here we want no echo, disable line buffering / erase kill and no
     * newline - curses noecho(), cbreak(), nonl() 
     */
#ifdef linux
    struct termios new_term;
    tcgetattr(0, &save_term);
    tcgetattr(0, &new_term);
    cfmakeraw(&new_term);
    tcsetattr(0, TCSANOW, &new_term);
#else
    struct sgtty sbuf;

    gtty(0, &save_sbuf);
    gtty(0, &sbuf);

    sbuf.mode |= RAW;
	sbuf.mode &= ~ECHO;

    stty(0, &sbuf);
#endif


	/*
	 * Get the terminal size.  Reset origin mode and the scrolling
	 * region first: a previous full-screen program may have left
	 * either set, and then the cursor cannot reach the real bottom
	 * right.  Position at absurd coordinates (the terminal clamps
	 * them to its last row and column), then ask where the cursor
	 * landed.  The answer is ESC [ row ; column R.
	 */
	write(1, "\033[?6l", 5);             /* absolute addressing */
	write(1, "\033[r", 3);                /* scrolling region = screen */
	write(1, "\033[999;999H", 10);        /* send to extreme corner */
	write(1, "\033[6n", 4);               /* ask where it landed */

	for (i = 0; i < (int) sizeof(controlbuf) - 1; i++) {
		if (read(0, &controlbuf[i], 1) != 1)
			break;
		if (controlbuf[i] == 'R')
			break;
	}
	controlbuf[i] = '\0';

	Rows = Columns = 0;
	if (i > 3 && controlbuf[0] == '\033' && controlbuf[1] == '[') {
		Rows = atoi(&controlbuf[2]);
		for (j = 2; controlbuf[j] && controlbuf[j] != ';'; j++)
			;
		if (controlbuf[j] == ';')
			Columns = atoi(&controlbuf[j + 1]);
	}

	/*
	 * A terminal that did not answer, or answered with something
	 * that is not a cursor position, falls back to 24 by 80.  The
	 * real minimum a vi screen can use is three rows by sixteen
	 * columns; do not turn a genuine 24 by 40 into 24 by 80.
	 */
	if (Rows < 3 || Columns < 16) {
		Rows = 24;
		Columns = 80;
	}
	if (Rows > MAXROWS)
		Rows = MAXROWS;
	if (Columns > MAXCOLS)
		Columns = MAXCOLS;
}

/*
 * absolute cursor position
 */
windgoto(r, c)
    int r, c;
{
    sprintf(controlbuf, "\033[%d;%dH", r+1, c+1);
	write(1, controlbuf, strlen(controlbuf));
}

windexit(r)
    int r;
{
    write(1, "\033[r", 3);              /* scrolling region = screen */
    write(1, "\033[?6l", 5);            /* absolute addressing */
    write(1, "\033[?25h", 6);           /* cursor visible */
#ifdef linux
    tcsetattr(0, TCSANOW, &save_term);
#else
    stty(0, &save_sbuf);
#endif
    exit(r);
}

/*
 * Clear the screen, also:
 *  set the origin mode
 *  go home
 *  the scrolling region
 */
windclear()
{
    sprintf(controlbuf, "\033[?6l\033[2J\033[H\033[1;%dr", Rows);
    write(1, controlbuf, strlen(controlbuf));
}

windgetc()
{
    read(0, controlbuf, 1);
    return controlbuf[0];
}

windstr(s)
    char *s;
{
	write(1, s, strlen(s));
}

windputc(c)
    int c;
{
	write(1, &c, 1);
}

windrefresh()
{
    /*
     * Need a redraw here? 
     */
}

beep()
{
	write(1, "\007", 1);
}

/*
 * vim: tabstop=4 shiftwidth=4 expandtab: 
 */

