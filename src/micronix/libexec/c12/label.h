/*
 * label.h - the tree labelling and register-assignment walk.
 */
#ifndef _LABEL_H
#define _LABEL_H

#include "expr.h"

void label(Expr *e);
void assign(Expr *e, unsigned char tgt);
unsigned char z280imm(Expr *e);

#endif
