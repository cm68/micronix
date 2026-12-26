/*
 * p1const.h - the constant-expression and type-token questions.
 *
 * declare.c asks these three and nothing else from the expression
 * header; a source that does not build expression trees should not
 * take the constructors and operator table with them.
 */
#ifndef _P1CONST_H
#define _P1CONST_H

#include "p1base.h"

/*
 * parseConst leaves its answer here rather than returning it.  A long
 * return travels in HL:DE and costs every call site the unpacking;
 * the value is consumed immediately after the call at both callers,
 * so a single cell is enough - even a re-entrant call would have
 * finished with it before the outer one stores its own.
 */
extern unsigned long constVal;
void parseConst(void);

#endif
