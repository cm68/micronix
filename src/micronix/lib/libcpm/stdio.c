/*
 * stdio.c - the buffered FILE layer over the pass file calls.
 *
 * Only the tools pull this object: the compiler passes open their
 * files with open/read/write directly and never name a FILE.  It
 * keeps the CP/M stdio.h layout, because ld hands a static buffer to
 * a FILE by writing _ptr/_cnt/_base/_flag/_file itself.
 *
 * Regular FILEs are buffered in BUFSIZ blocks; stdin, stdout and
 * stderr are the console, unbuffered, through BDOS 1 and 2.  Text
 * files get the CP/M \r\n and ^Z translation unless the mode says
 * "b"; the object files the assembler and linker read are binary.
 */
#include	<stdio.h>

#define	CONSOLE	0x7f		/* _file of the three console streams */

extern int	open(char *, int);
extern int	creat(char *, int);
extern int	close(int);
extern int	read(int, char *, int);
extern int	write(int, char *, int);
extern long	lseek(unsigned char, long, int);
extern long	_fsize(int);
extern int	bdos(int, int);
extern char *	malloc(unsigned);
extern void	free(char *);
extern int	_doprnt(void (*)(), char *, int *);
extern void	(*_flshhook)(void);

FILE	_iob[_NFILE] = {
	{ 0, 0, 0, _IOREAD|_IONBF, CONSOLE },
	{ 0, 0, 0, _IOWRT|_IONBF, CONSOLE },
	{ 0, 0, 0, _IOWRT|_IONBF, CONSOLE },
};

static union stdbuf {
	char		bufarea[BUFSIZ];
	union stdbuf *	link;
} *freep;

char *
_bufallo()
{
	register union stdbuf *pp;

	if ((pp = freep) != 0)
		freep = pp->link;
	else
		pp = (union stdbuf *)malloc(BUFSIZ);
	if (pp == 0)
		return 0;
	return pp->bufarea;
}

void
_buffree(char *pp)
{
	register union stdbuf *up;

	if (pp == 0)
		return;
	up = (union stdbuf *)pp;
	up->link = freep;
	freep = up;
}

static int
getraw(FILE *f)
{
	int c, n;
	char ch;

	if (f->_file == CONSOLE) {
		c = bdos(1, 0);
		return c & 0xff;
	}
	/*
	 * A read-write stream has no direction until a read or a write
	 * claims it, and a seek leaves it undecided so either may come
	 * next.  A stream that has been written has to be flushed before
	 * the read can see the bytes.
	 */
	if (!(f->_flag & _IOREAD)) {
		if (f->_flag & _IOWRT) {
			if (!(f->_flag & _IORW))
				return EOF;
			fflush(f);
			f->_flag &= ~_IOWRT;
		}
		f->_flag |= _IOREAD;
	}
	if (f->_cnt > 0) {
		f->_cnt--;
		return (unsigned char)*f->_ptr++;
	}
	if (f->_base != 0) {
		n = read(f->_file, f->_base, BUFSIZ);
		if (n <= 0) {
			if (n == 0)
				f->_flag |= _IOEOF;
			else
				f->_flag |= _IOERR;
			return EOF;
		}
		f->_ptr = f->_base;
		f->_cnt = n - 1;
		return (unsigned char)*f->_ptr++;
	}
	if (read(f->_file, &ch, 1) == 1)
		return (unsigned char)ch;
	f->_flag |= _IOEOF;
	return EOF;
}

int
fgetc(FILE *f)
{
	int c;

	if (f->_flag & _IOEOF)
		return EOF;
	for (;;) {
		c = getraw(f);
		if (c == EOF)
			return EOF;
		if (f->_flag & _IOBINARY)
			return c;
		if (c == '\r')
			continue;
		if (c == 0x1a) {
			f->_flag |= _IOEOF;
			return EOF;
		}
		return c;
	}
}

static int
putraw(int c, FILE *f)
{
	if (f->_file == CONSOLE) {
		bdos(2, c);
		return (unsigned char)c;
	}
	if (!(f->_flag & _IOWRT)) {
		if (f->_flag & _IOREAD) {
			if (!(f->_flag & _IORW)) {
				f->_flag |= _IOERR;
				return EOF;
			}
			/*
			 * Switching from reading to writing without a
			 * seek: the descriptor is out in front by the
			 * bytes still sitting unread in the buffer, so
			 * put it back where the program believes it is.
			 */
			if (f->_cnt > 0)
				lseek(f->_file, -(long)f->_cnt, 1);
			f->_flag &= ~_IOREAD;
		}
		f->_flag |= _IOWRT;
		f->_ptr = f->_base;
		f->_cnt = 0;
	}
	if (f->_base != 0) {
		if (f->_cnt >= BUFSIZ)
			if (fflush(f))
				return EOF;
		*f->_ptr++ = (char)c;
		f->_cnt++;
	} else {
		char ch = (char)c;
		if (write(f->_file, &ch, 1) != 1)
			f->_flag |= _IOERR;
	}
	if (f->_flag & _IOERR)
		return EOF;
	/*
	 * Unsigned, not the int that came in: a plain char is signed
	 * here, so 0xFF arrives as -1 and fwrite, which stops on EOF,
	 * would take the data byte for end of file.  ld found it - a
	 * Z80 image ends its first segment on 0xFF.
	 */
	return (unsigned char)c;
}

int
fputc(int c, FILE *f)
{
	if (!(f->_flag & (_IOWRT|_IOREAD|_IORW)))
		return EOF;
	if (!(f->_flag & _IOBINARY) && c == '\n')
		fputc('\r', f);
	return putraw(c, f);
}

int
fflush(FILE *f)
{
	if (f == 0) {
		int i;
		for (i = 0; i < _NFILE; i++)
			fflush(&_iob[i]);
		return 0;
	}
	if (!(f->_flag & _IOWRT) || f->_base == 0 || f->_cnt == 0)
		return 0;
	if (write(f->_file, f->_base, f->_cnt) != f->_cnt)
		f->_flag |= _IOERR;
	f->_cnt = 0;
	f->_ptr = f->_base;
	return (f->_flag & _IOERR) ? EOF : 0;
}

int
fclose(FILE *f)
{
	if (!(f->_flag & (_IOREAD|_IOWRT|_IORW)))
		return EOF;
	fflush(f);
	f->_flag &= ~(_IOREAD|_IOWRT|_IORW|_IONBF);
	if (f->_base != 0 && !(f->_flag & _IOMYBUF)) {
		_buffree(f->_base);
		f->_base = 0;
	}
	if (f->_file != CONSOLE) {
		if (close(f->_file) == -1 || (f->_flag & _IOERR))
			return EOF;
	}
	f->_file = 0;
	return 0;
}

void	_stdio_clean(void);

FILE *
freopen(char *name, char *mode, FILE *iob)
{
	int c;
	char *base;
	int plus = 0;
	char *m;

	if (iob->_flag & (_IOREAD|_IOWRT|_IORW))
		fclose(iob);
	iob->_flag = 0;
	/*
	 * '+' means the same descriptor is both, which the assembler's
	 * temporary files rely on: it writes the object body, seeks
	 * back to the start and reads it out again.  'b' may sit after
	 * the '+' ("w+b"), so scan the whole mode rather than looking
	 * only at mode[1].
	 */
	for (m = mode; *m; m++) {
		if (*m == 'b')
			iob->_flag |= _IOBINARY;
		if (*m == '+')
			plus = 1;
	}
	c = 0;
	switch (*mode) {
	case 'w':
		c++;
	case 'a':
		c++;
	case 'r':
		break;
	}
	if (c == 0) {
		iob->_file = open(name, 0);
	} else if (c == 1) {
		iob->_file = open(name, 1);
		if (iob->_file < 0)
			iob->_file = creat(name, 0644);
	} else {
		iob->_file = creat(name, 0644);
	}
	if (iob->_file < 0) {
		iob->_flag = 0;
		return 0;
	}
	base = _bufallo();
	if (base == 0) {
		close(iob->_file);
		iob->_flag = 0;
		return 0;
	}
	iob->_base = base;
	iob->_ptr = base;
	iob->_cnt = 0;
	if (c == 0)
		iob->_flag |= _IOREAD;
	else
		iob->_flag |= _IOWRT;
	if (plus)
		iob->_flag |= _IORW;
	if (c == 1)
		fseek(iob, 0L, 2);
	_flshhook = _stdio_clean;
	return iob;
}

FILE *
fopen(char *name, char *mode)
{
	register FILE *f;

	for (f = _iob; f != &_iob[_NFILE]; f++)
		if (!(f->_flag & (_IOREAD|_IOWRT|_IORW)))
			break;
	if (f == &_iob[_NFILE])
		return 0;
	return freopen(name, mode, f);
}

int
fread(void *buf, unsigned size, unsigned nitems, FILE *f)
{
	register char *p = buf;
	register unsigned count;
	int c;

	count = size * nitems;
	while (count) {
		if ((c = fgetc(f)) == EOF)
			break;
		--count;
		*p++ = (char)c;
	}
	return nitems - (count + size - 1) / size;
}

int
fwrite(void *buf, unsigned size, unsigned nitems, FILE *f)
{
	register unsigned count;
	register char *p = buf;

	count = size * nitems;
	while (count) {
		if (fputc(*p++, f) == EOF)
			break;
		--count;
	}
	return nitems - (count + size - 1) / size;
}

char *
fgets(char *s, int n, FILE *f)
{
	register char *p = s;
	int c;

	if (n <= 0)
		return 0;
	while (--n > 0) {
		if ((c = fgetc(f)) == EOF)
			break;
		*p++ = (char)c;
		if (c == '\n')
			break;
	}
	if (p == s)
		return 0;
	*p = 0;
	return s;
}

int
fputs(char *s, FILE *f)
{
	while (*s)
		if (fputc(*s++, f) == EOF)
			return EOF;
	return 0;
}

int
puts(char *s)
{
	if (fputs(s, stdout) == EOF)
		return EOF;
	return fputc('\n', stdout);
}

#undef putchar
int
putchar(int c)
{
	return fputc(c, stdout);
}

static FILE *fpf;

static void
emit_file(int c)
{
	fputc(c, fpf);
}

static void
emit_stdout(int c)
{
	fputc(c, stdout);
}

int
fprintf(file, f, a)
FILE *	file;
char *	f;
int	a;
{
	fpf = file;
	return _doprnt(emit_file, f, &a);
}

int
printf(f, a)
char *	f;
int	a;
{
	return _doprnt(emit_stdout, f, &a);
}

void
perror(char *s)
{
	fprintf(stderr, "%s: error\n", s);
}

int
ungetc(int c, FILE *f)
{
	if (c == EOF || !(f->_flag & _IOREAD) || f->_base == 0 ||
	    f->_cnt == BUFSIZ)
		return EOF;
	if (f->_ptr == f->_base)
		f->_ptr++;
	else
		f->_cnt++;
	*--f->_ptr = (char)c;
	return (unsigned char)c;
}

int
fseek(FILE *f, long offs, int ptr)
{
	if (f->_flag & _IOERR)
		return -1;
	if ((f->_flag & _IOWRT) && fflush(f))
		return -1;
	else if (ptr == SEEK_CUR && (f->_flag & _IOREAD))
		offs -= f->_cnt;	/* not yet consumed from the buffer */
	if (lseek(f->_file, offs, ptr) == -1L) {
		f->_flag |= _IOERR;
		return -1;
	}
	f->_cnt = 0;
	f->_ptr = f->_base;
	/*
	 * A read-write stream is left with no direction: whichever of a
	 * read and a write comes next is free to claim it.  Clearing
	 * only one bit would leave the stream stuck in the direction
	 * the last operation took.
	 */
	if (f->_flag & _IORW)
		f->_flag &= ~(_IOREAD | _IOWRT);
	f->_flag &= ~_IOEOF;
	return 0;
}

long
ftell(FILE *f)
{
	long pos;

	pos = lseek(f->_file, 0L, 1);
	if (f->_flag & _IOREAD)
		pos -= f->_cnt;
	else if (f->_flag & _IOWRT)
		pos += f->_cnt;
	return pos;
}

int
rewind(FILE *f)
{
	fseek(f, 0L, 0);
	return 0;
}

void
_stdio_clean(void)
{
	int i;

	for (i = 0; i < _NFILE; i++)
		if (_iob[i]._flag & (_IOREAD|_IOWRT|_IORW))
			fclose(&_iob[i]);
}

/* vim: set tabstop=4 shiftwidth=4 noexpandtab: */
