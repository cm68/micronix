/*
 * _atof() - the %e %f %g conversion for _doscan().
 *
 * The destination is the four-byte float.s representation, stored as
 * a long.  Parsing is decimal and exact for the nine digits the format
 * can hold; scaling by ten is done with the same helpers a program's
 * arithmetic uses.
 */

long fmul(long, long);
long fdiv(long, long);

#define F_TEN	0x44A00000L	/* 10.0 */

static long
itof(unsigned long n)
{
	int b, expf;
	unsigned long mant;

	if (n == 0)
		return 0;
	b = 0;
	while ((n >> b) > 1)
		b++;
	if (b >= 23)
		mant = n >> (b - 23);
	else
		mant = n << (23 - b);
	expf = b + 65;
	return (long)(((unsigned long)expf << 24) | (mant & 0xffffffL));
}

_atof(s, dst)
char *s;
char *dst;
{
	int sign, seen, before, nd, exp10, e, esign;
	unsigned long n;
	long val;

	while (*s == ' ' || *s == '\t' || *s == '\n' || *s == '\r')
		s++;
	sign = 0;
	if (*s == '-') {
		sign = 1;
		s++;
	} else if (*s == '+')
		s++;
	n = 0;
	seen = 0;
	before = 1;
	nd = 0;
	exp10 = 0;
	for (;;) {
		int c;

		c = *s;
		if (c >= '0' && c <= '9') {
			if (!seen && c == '0') {
				if (!before)
					exp10--;
			} else {
				seen = 1;
				if (nd < 9) {
					n = n * 10 + (c - '0');
					nd++;
					if (!before)
						exp10--;
				} else if (before)
					exp10++;
			}
			s++;
			continue;
		}
		if (c == '.' && before) {
			before = 0;
			s++;
			continue;
		}
		break;
	}
	e = 0;
	esign = 0;
	if (*s == 'e' || *s == 'E') {
		s++;
		if (*s == '-') {
			esign = 1;
			s++;
		} else if (*s == '+')
			s++;
		while (*s >= '0' && *s <= '9') {
			if (e < 200)
				e = e * 10 + (*s - '0');
			s++;
		}
		if (esign)
			e = -e;
		exp10 += e;
	}
	val = 0;
	if (n != 0) {
		val = itof(n);
		while (exp10 > 0) {
			val = fmul(val, F_TEN);
			exp10--;
		}
		while (exp10 < 0) {
			val = fdiv(val, F_TEN);
			exp10++;
		}
	}
	if (sign)
		val = val | 0x80000000L;
	*(long *)dst = val;
	return 0;
}

/* vim: set tabstop=4 shiftwidth=4 noexpandtab: */
