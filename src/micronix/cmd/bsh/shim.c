#
/*
 * system shims the kernel does not provide
 */

#include	"defs.h"

/*
 * Externs used by this file.  They used to live in defs.h;
 * keeping them here leaves pass0's fixed header cost out of the
 * files that do not need them.
 */
extern INT	shmask;
#ifdef	MICRONIX1
#include	"dup.h"
#endif

/*
 * Functions and memory externs used by this file.  The
 * headers now carry only macros and constants.
 */
INT		umask(INT);

INT		shmask;

#ifdef	MICRONIX1
/* dup2 semantics: the shell wants dup(fa|DUPFLG, fb) */
VOID	dup2(fa, fb)
	REG INT		fa, fb;
{
	REG INT		fd;
	REG INT		n = 0;
	INT		held[16];

	IF fa==fb THEN return FI
	close(fb);
	WHILE (fd=dup(fa))<fb
	DO	IF fd<0 THEN return FI
		IF n<16 THEN held[n++]=fd FI
	OD
	IF fd<0 THEN return FI
	/* close only what this call took: the range below fb can hold
	   descriptors the shell already owns */
	WHILE n>0 DO close(held[--n]) OD
}
#endif

/* there is no umask syscall; keep the value for creat() */
INT	umask(m)
	INT		m;
{
	INT		old = shmask;
	IF m>=0 THEN shmask = m FI
	return(old);
}
