/*
 * flt.h - floating operators as helper calls.
 *
 * A float is a long bit pattern.  There is no conversion of any kind:
 * an operator is rewritten only when both of its operands are floats.
 * The only type knowledge is a flag on a scalar variable, set when its
 * declaration used the float marker.
 *
 * Gated on flt_active, set when the typedef layer captures
 * "typedef long float" (or double).  A translation unit without one
 * pays only a flag test.
 */
#ifndef FLT_H
#define FLT_H

#include "cpp.h"

extern unsigned char flt_active;
extern unsigned char fltguard;		/* reading ahead inside the rewriter */
extern unsigned char flt_decl_guard;	/* a declarator is being read */

void fltinit(void);
void flt_try(struct token *t);
unsigned char flt_pull(struct token *t);

/* Parameters of the function whose body is about to start. */
void fmadd(char *name);
void flt_padd(char *name);
void flt_pclear(void);

#endif
