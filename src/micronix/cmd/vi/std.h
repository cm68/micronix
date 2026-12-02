/*
 * std.h - the shape MINCE expects of its C.
 *
 * The editor was written for Whitesmiths C and ported to several
 * systems through a file like this one.  This is the Micronix shape:
 * ccc's int is sixteen bits, a file is a small integer descriptor, and
 * the console is a raw terminal rather than a CP/M BDOS call.
 *
 * Nothing here includes <stdio.h>.  MINCE never used stdio; its FILE
 * is a descriptor, and its own routines do the little buffering there
 * is.  Keeping stdio out avoids a collision over the name FILE and
 * keeps the libc members this program does not need out of the image.
 */
#ifndef _MINCE_STD_H
#define _MINCE_STD_H

#define VOID		int
#define BOOL		int
#define TEXT		char
#define COUNT		int
#define UCOUNT		unsigned int
#define BYTES		unsigned int
#define BITS		unsigned int
#define LONG		long
#define METACH		unsigned int
#define UTINY		unsigned char
#define ARGINT		int

#define FAST
#define LOCAL		static
#define GLOBAL
#define IMPORT		extern
#define INTERN		static
#define EXPORT

#define YES		1
#define NO		0
#define TRUE		(-1)
#define FALSE		0

#ifndef NULL
#define NULL		((void *)0)
#endif

#define BYTMASK		0xFF
#ifndef EOF
#define EOF		(-1)
#endif
#define BUFSIZE		128

#include <ctype.h>

/*
 * A file is a descriptor.  MINCE opens its swap file and its input
 * files as integers; READ, WRITE and UPDATE are its own three modes,
 * which the wrappers in sysdep.c translate to open(2) flags.
 */
#define FILE		int
#define READ		0
#define WRITE		1
#define UPDATE		2
#define STDIN		0
#define STDOUT		1
#define STDERR		2

/*
 * The file calls the editor makes.  They are not the Unix ones: the
 * third argument is MINCE's binary flag, and create() truncates a file
 * that open() would only open.  sysdep.c holds the wrappers.
 */
extern int mince_open(char *name, int mode, int binary);
extern int mince_create(char *name, int mode, int binary);
extern int mince_close(int fd);
extern int mince_read(int fd, char *buf, int len);
extern int mince_write(int fd, char *buf, int len);
extern long mince_lseek(int fd, long offset, int whence);

#define open(n, m, b)	mince_open((n), (m), (b))
#define create(n, m, b)	mince_create((n), (m), (b))
#define close(f)	mince_close(f)
#define read(f, b, n)	mince_read((f), (b), (n))
#define write(f, b, n)	mince_write((f), (b), (n))
#define lseek(f, o, w)	mince_lseek((f), (o), (w))

/* The little library the port needs beyond libc. */
extern int lenstr(char *s);
extern int cmpstr(char *s1, char *s2);
extern int cmpbuf(char *s1, char *s2, int len);
extern char *cpystr(char *dst, char *s1, char *s2);
extern char *catstr(char *dst, char *s1, char *s2);
extern int btoi(char *s, int len, int *result, int sign);
extern int btos(char *s, int len, int *result, int sign);
extern int error(char *msg1, char *msg2);
extern char *uname(void);
extern char **getflags(int argc, char **argv, int *bflag, int *newargc);
extern char *ExeCute(char *cmd, char *tmpfile);

#define nalloc(size, unused)	__malloc(size)

/* libc members this program uses. */
extern void *__malloc(unsigned int size);
extern void *malloc(unsigned int size);
extern void free(void *p);
extern void exit(int status);
extern int remove(char *name);
extern char *getenv(char *name);

#ifndef abs
#define abs(x)		((x) < 0 ? -(x) : (x))
#endif

#include "proto.h"

#endif /* _MINCE_STD_H */
