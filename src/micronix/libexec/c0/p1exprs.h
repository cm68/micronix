/*
 * p1exprs.h - the two expression calls the declaration parser makes.
 *
 * decl.c and declparse.c free initializer trees and nothing else from
 * the expression API.  This keeps them out of p1expr.h's constructors
 * and operator table.
 */
#ifndef _P1EXPRS_H
#define _P1EXPRS_H

struct expr;

void FreeExpr(struct expr *e);
void hlOpen(void);

#endif
