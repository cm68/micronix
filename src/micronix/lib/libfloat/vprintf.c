/*
 * The v-formatted output calls that libc does not grow on its own.
 *
 * The argument list is the same one ccc's varargs uses: a pointer to
 * the first stacked argument.  libfloat supplies these beside its
 * float-aware _doprnt, so a program that says -lfloat can use them
 * without a second copy in the smaller libc.
 */

#include	<stdio.h>

extern int	_doprnt(void (*)(), char *, int *);

static char *	vsptr;
static FILE *	vfpf;

static void
vputstr(c)
int	c;
{
	*vsptr++ = c;
}

static void
vputfile(c)
int	c;
{
	putc(c, vfpf);
}

static void
vputstdout(c)
int	c;
{
	putc(c, stdout);
}

int
vsprintf(char *s, char *f, int *a)
{
	vsptr = s;
	_doprnt(vputstr, f, a);
	*vsptr = 0;
	return vsptr - s;
}

int
vfprintf(FILE *file, char *f, int *a)
{
	vfpf = file;
	return _doprnt(vputfile, f, a);
}

int
vprintf(char *f, int *a)
{
	return _doprnt(vputstdout, f, a);
}

/* vim: set tabstop=4 shiftwidth=4 noexpandtab: */
