/*
 * _fnum() - the %e %f %g conversion for _doprnt().
 *
 * This is the fallback.  libfloat.a carries a real _fnum for the
 * float.s representation and its own _doprnt, and the driver puts a
 * command-line -lfloat before this archive, so a program that asks for
 * floating point never reaches this member.  A program that does not
 * gets a '?' and no float code.
 *
 * The argument arrives by address, since a struct is neither passed
 * by value nor returned.
 */

#define	putc(c)	(*pputc)(c)

void			(*pputc)(int);
_fnum(val, prec, width, efmt, pputc)
char *			val;
char			prec;
unsigned char		width;
unsigned char		efmt;
void			(*pputc)(int);
{
	putc('?');
	return 1;
}

/* vim: set tabstop=4 shiftwidth=4 noexpandtab: */
