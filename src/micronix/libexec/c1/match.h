/*
 * match.h - the rule pattern matcher's exported questions.
 *
 * pnode/opmatch are private to match.c; the rewrite engine asks
 * pmatch, shouldpres and ispow2.
 */
#ifndef _MATCH_H
#define _MATCH_H

#include "expr.h"

struct rule;

int pmatch(struct rule *rp, Expr *e);
unsigned char shouldpres(Expr *e);
unsigned char ispow2(unsigned long n);

#endif
