/*
 * There is no math library here.
 *
 * Limited floating point now exists: <float.h> typedefs float and
 * double to a 32-bit long in the float.s format, and libfloat.a
 * supplies the arithmetic helpers, <printf> conversions and <scanf>
 * parsing.  A program links them with -lfloat.  What is still missing
 * is the mathematics itself - sqrt, sin, log and the rest - and there
 * is one representation, not a family, so this header declares none
 * of them.  A program that needs them supplies its own, against the
 * same float.h.
 */

/* vim: set tabstop=4 shiftwidth=4 noexpandtab: */
