/*
 * _atof() - the %e %f %g conversion for _doscan().
 *
 * This is the fallback, the counterpart of the one in fnum.c.  A
 * program that links -lfloat gets libfloat.a's _atof and _doscan,
 * which know the float.s representation; this member consumes the
 * digits and stores nothing.
 *
 * Both the text and the destination arrive by address, since a struct
 * is neither passed by value nor returned.
 */

_atof(s, dest)
char *	s;
char *	dest;
{
	return 0;
}

/* vim: set tabstop=4 shiftwidth=4 noexpandtab: */
