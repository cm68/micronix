/*
 * normdef.h - the declaration/aggregate tables shared by normdecl.c
 * and normdecl2.c.
 */
#ifndef _NORMDEF_H
#define _NORMDEF_H

#define NAME_MAX 16
#define KS_SPECS 0
#define KS_DECL 1
#define KS_BRK 2
#define KS_INIT 3

struct dname {
	char *name;
	char star_count;
};

struct token;
#define ASSIGN_MAX 16
struct dinit {
	char *name;
	struct token *init;
	int init_len;
};

#endif
