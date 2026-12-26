/*
 * outh.c - the AST writer's helpers
 *
 * What outh.c exports: the label and goto emitters, the width and
 * demotion questions pass2 needs answered, and the locals lookup.
 *
 * One source's contract in one header, so a caller takes this and not
 * everything else that used to share p1stmt.h with it.
 */
#ifndef _P1OUTH_H
#define _P1OUTH_H

#include "p1base.h"
struct expr;
struct type;
struct name;
struct local;

struct local *findInLocals(struct name *want);
char isasgn(unsigned char t);
void emitChild(struct expr *e);
void cmpunsigned(struct expr *e);
char sideeffect(struct expr *e);
char dchainreg(struct expr *e);
char bytevalued(struct expr *e);
char candemote(struct expr *e, int size);
struct expr *demote(struct expr *e, struct type *t);
unsigned char valwidth(struct type *t);
struct type *opwidth(struct expr *e);
char typeSfx(struct type *t);
int cntCondLbls(struct expr *e);


#endif
