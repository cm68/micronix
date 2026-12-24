/*
 * p1io.h - the raw file calls pass1 makes.
 *
 * The target side of p1sys.h: six calls and the two constants they
 * are asked for.
 */
#ifndef _P1IO_H
#define _P1IO_H

#ifdef __GNUC__

#include <unistd.h>
#include <fcntl.h>

#else

#define SEEK_SET 0
#define SEEK_CUR 1
#define SEEK_END 2
#define O_RDONLY 0

extern int open(char *, int, ...);
extern int creat(char *, int);
extern int close(int);
extern int read(int, char *, int);
extern int write(int, char *, int);
extern long lseek(unsigned char, long, int);

#endif

#endif
