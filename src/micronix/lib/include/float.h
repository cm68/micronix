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
 * and never links them; the program's own library provides them.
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

#endif
