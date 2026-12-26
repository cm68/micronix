/*
 * p1emit.h - the assembly and AST emitters.
 *
 * They take expression pointers but never look inside a node from
 * here, so a file that only emits does not need the constructor API
 * or the expression definition - outh.c and outast.c include
 * p1exprdef.h when they do read the fields.
 */
#ifndef _P1EMIT_H
#define _P1EMIT_H

#include "p1base.h"

struct expr;
struct name;
struct type;

extern unsigned short hlArgSym;  /* parameter named while HL still held it */
extern void emitFuncPre(struct name *func);
extern void emitAsmStmt(char *text);
extern char *getAsmText(void);
extern void emitGv(struct name *var);
extern void emitExpr(struct expr *e);
extern void emitOperand(struct expr *e, struct type *t);
extern int cntCondLbls(struct expr *e);
char isRegvar(struct expr *e);	/* takes a struct expr */

#endif
