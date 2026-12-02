#
/*
 * the shell's tentative globals, defined once
 *
 * v7 relied on the linker merging common symbols; this linker does not,
 * so defs.h declares them extern and they live here.
 */

#include	"defs.h"
#include <setjmp.h>

/*
 * Externs used by this file.  They used to live in defs.h;
 * keeping them here leaves pass0's fixed header cost out of the
 * files that do not need them.
 */
extern INT		ioset;
extern IOPTR		iotemp;		/* files to be deleted sometime */
extern IOPTR		iopend;		/* documents waiting to be read at NL */
extern INT		dolc;
extern STRING		*dolv;
extern DOLPTR		argfor;
extern ARGPTR		gchain;
extern INT		wdval;
extern INT		wdnum;
extern ARGPTR		wdarg;
extern INT		wdset;
extern BOOL		reserv;
extern STRING		cmdadr;
extern STRING		exitadr;
extern STRING		dolladr;
extern STRING		pcsadr;
extern STRING		pidadr;
extern STRING		tmpnam;
extern INT		serial;
extern INT		peekc;
extern STRING		comdiv;
extern INT		flags;
extern jmp_buf		subshell;
extern jmp_buf		errshell;
extern BOOL		trapnote;
extern BOOL		backnote;
extern CHAR		jobline[JOBNM];
extern INT		joblinep;
extern BOOL		jobsnap;
extern INT		exitval;
extern BOOL		execbrk;
extern INT		loopcnt;
extern INT		breakcnt;

INT		ioset;
IOPTR		iotemp;
IOPTR		iopend;

INT		dolc;
STRING		*dolv;
DOLPTR		argfor;
ARGPTR		gchain;

INT		wdval;
INT		wdnum;
ARGPTR		wdarg;
INT		wdset;
BOOL		reserv;

STRING		cmdadr;
STRING		exitadr;
STRING		dolladr;
STRING		pcsadr;
STRING		pidadr;

STRING		tmpnam;
INT		serial;

INT		peekc;
STRING		comdiv;

INT		flags;

jmp_buf		subshell;
jmp_buf		errshell;

BOOL		trapnote;
BOOL		backnote;

CHAR		jobline[JOBNM];
INT		joblinep;
BOOL		jobsnap;

INT		exitval;
BOOL		execbrk;
INT		loopcnt;
INT		breakcnt;
