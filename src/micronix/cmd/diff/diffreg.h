#
/*
 * diff - algorithm data shared by the two diffreg translation units.
 *
 * The 25 KB diffreg.c was one translation unit, and the guest's 16-bit
 * pass0 ran out of heap on it.  The algorithm stays in diffreg.c; the
 * output and file-reading half moved to diffreg2.c.
 */
#ifndef BSH_DIFFREG_H
#define BSH_DIFFREG_H

#include <stdio.h>

struct cand {
	int	x;
	int	y;
	int	pred;
};

struct line {
	int	serial;
	int	value;
};

#define prints(s)	fputs(s,stdout)

extern FILE *input[2];
extern struct cand cand;
extern struct line *file[2], line;
extern struct line *sfile[2];
extern int len[2], slen[2];
extern int pref, suff;
extern int *class, *member, *klist;
extern struct cand *clist;
extern int clen;
extern int *J;
extern long *ixold, *ixnew;
extern char *chrtran;
extern char clow2low[], cup2low[];

int asciifile(FILE *);
int change(int, int, int, int);
int check(void);
char *copytemp(void);
int diffreg(void);
int dump_context(void);
int equiv(struct line *, int, struct line *, int, int *);
int fetch(long *, int, int, FILE *, char *, int);
int newcand(int, int, int);
int output(void);
int prepare(int, FILE *);
int prune(void);
int range(int, int, char *);
int readhash(FILE *);
int search(int *, int, int);
int skipline(int);
int sort(struct line *, int);
char *splice(char *, char *);
int stone(int *, int, int *, int *);
int unravel(int);
int unsort(struct line *, int, int *);

struct context_vec {
	int	a;
	int	b;
	int	c;
	int	d;
};

#define MAX_CONTEXT	128
extern struct context_vec *cv_start, *cv_end, *cv_ptr;

#endif
