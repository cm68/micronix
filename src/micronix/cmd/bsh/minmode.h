#
/*
 * UNIX shell - the data types main.c actually uses.
 *
 * Not every source needs every command-tree type.  This is the subset
 * for main.c: the basic shell types, the file block it reads through
 * standin, and the pointers it passes to cmd()/execute() and the name
 * tree.  The full mode.h still serves the files that walk the tree.
 */
#ifndef BSH_MINMODE_H
#define BSH_MINMODE_H

#include <types.h>

typedef char	CHAR;
typedef int	UFD;
typedef int	INT;
typedef int	VOID;
typedef long int	L_INT;
typedef unsigned POS;
typedef char	*STRING;
typedef char	*MSG;
typedef char	*STKPTR;
typedef char	*BYTPTR;

struct blk;
typedef struct blk	*BLKPTR;

struct fileblk;
typedef struct fileblk	*FILE;
typedef struct fileblk	FILEBLK;

struct trenod;
typedef struct trenod	*TREPTR;

struct ionod;
typedef struct ionod	*IOPTR;

struct namnod;
typedef struct namnod	NAMNOD;
typedef struct namnod	*NAMPTR;

#define NIL	0
#define BUFSIZ	64
#define Rcheat(a)	((int)(a))
#define Lcheat(a)	(*(int *)&(a))

/* the file block: standin->fdes and standin->feof are the only fields
 * main.c touches, but FILEBLK stdfile is a whole one */
struct fileblk {
	UFD	fdes;
	POS	flin;
	BOOL	feof;
	CHAR	fsiz;
	STRING	fnxt;
	STRING	fend;
	STRING	*feval;
	FILE	fstak;
	CHAR	fbuf[BUFSIZ];
};

#endif
