/*
 * p1exprdef.h - the expression node, and nothing that walks it.
 *
 * outh.c and outast.c read the node's fields; they do not build or
 * parse expressions.  Keeping the definition here lets them say so,
 * and lets p1expr.h carry the constructor/parser API alone.
 */
#ifndef _P1EXPRDEF_H
#define _P1EXPRDEF_H

#include "p1base.h"

/*
 * expressions hold computations
 */
struct expr {
	unsigned char flags;
#define	E_CONST     0x01
#define E_RESOLVED	0x02
#define	E_FUNARG    0x04
#define E_POSTFIX   0x08
#define E_AARG      0x10	/* first argument is passed in A */
	unsigned char op;
	struct expr *left;
	struct expr *right;
	/*
	 * There is no up.  There was, and every construction site wrote
	 * it, but nothing in the tree ever read one - the walks all go
	 * down.  Two bytes a node on the machine that runs out of nodes,
	 * and a store or two at every place a node is built.
	 */
	struct expr *next;

	struct type *type;
    /* for STRING expressions, cast to (struct name *) to get synthetic name */
	struct var *var;      

	unsigned long v;
};

#endif
