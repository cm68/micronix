/*
 * Float comparisons, on top of fsub.
 *
 * The 32-bit float's sign bit is also the long's sign bit, and its
 * exponent and mantissa grow with magnitude.  For a nonzero difference
 * d, d < 0 as a long means d is negative, and -0 is the only value
 * that would break that rule; the core normalizes a zero result, but
 * test the magnitude anyway.
 */

long fsub(long, long);

#define FMAG	0x7fffffffL

int
feq(long a, long b)
{
	return (fsub(a, b) & FMAG) == 0;
}

int
fne(long a, long b)
{
	return (fsub(a, b) & FMAG) != 0;
}

int
flt(long a, long b)
{
	long d;

	d = fsub(a, b);
	if ((d & FMAG) == 0)
		return 0;
	return d < 0;
}

int
fle(long a, long b)
{
	long d;

	d = fsub(a, b);
	if ((d & FMAG) == 0)
		return 1;
	return d < 0;
}

int
fgt(long a, long b)
{
	return flt(b, a);
}

int
fge(long a, long b)
{
	return fle(b, a);
}
