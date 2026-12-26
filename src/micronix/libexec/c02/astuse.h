/*
 * Per-expression register-use and result-home demand carried in the
 * AST from c0 to c1.  The low bits say which registers evaluating the
 * expression may write; bits 5-6 name where its result naturally
 * lands, and bit 7 marks Z280 one-register immediate arithmetic so
 * the code generator need not rediscover the shape.  c0 derives this
 * from the expression's own shape and type.
 */
#ifndef ASTUSE_H
#define ASTUSE_H

#define AST_USE_A	0x01
#define AST_USE_HL	0x02
#define AST_USE_DE	0x04
#define AST_USE_BC	0x08
#define AST_USE_IX	0x10
#define AST_USE_CLOB	0x1f

#define AST_RES_SHIFT	5
#define AST_RES_MASK	0x60
#define AST_RES_NONE	0x00
#define AST_RES_A	0x20
#define AST_RES_HL	0x40
#define AST_RES_DE	0x60

/* Z280 immediate arithmetic in HL: word add/sub by a literal. */
#define AST_USE_IMM	0x80

/* Conservative value for synthetic nodes with no AST metadata. */
#define AST_USE_UNKNOWN	0xff

#endif
