/*
 * Floating point.
 *
 * A float is a 32-bit long in the format float.s defines: a sign bit,
 * seven exponent bits biased at 64, and a normalized 24-bit mantissa.
 * float and double are the same four-byte representation.
 *
 * There is no conversion between floats and integers and no mixed
 * arithmetic.  pass0 rewrites a + b to fadd(a, b) only when both
 * operands are floats, and reports "mixed float and non-float"
 * otherwise; compare with 0.0, not 0.  A program that wants a numeric
 * conversion supplies it.
 *
 * The helpers are ordinary long functions.  pass0 emits calls to them
 * and never links them; -lfloat supplies these definitions, the
 * float-aware _fnum/_atof and the formatted I/O built on them.
 */
#ifndef _FLOAT_H
#define _FLOAT_H

typedef long float;
typedef long double;

long fadd(long, long);
long fsub(long, long);
long fmul(long, long);
long fdiv(long, long);
long fneg(long);

int feq(long, long);
int fne(long, long);
int flt(long, long);
int fle(long, long);
int fgt(long, long);
int fge(long, long);

/*
 * The v-formatted output calls are in libfloat beside the helpers,
 * because a program that does not link -lfloat has no float-aware
 * _doprnt to hand them.  The argument list is the pointer ccc's
 * varargs leaves behind, which is why it is int * and not va_list.
 * struct _iobuf is the FILE that stdio.h defines.
 */
int vprintf(char *, int *);
int vfprintf(struct _iobuf *, char *, int *);
int vsprintf(char *, char *, int *);

#endif
