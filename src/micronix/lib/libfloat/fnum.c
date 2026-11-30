/*
 * _fnum() - %e %f %g for _doprnt(), on the float.s representation.
 *
 * The argument arrives by address, because the compiler pushes a long
 * for a float and _doprnt hands its pointer along.  efmt is 0 for %f,
 * 1 for %g and 2 for %e, which is what doprnt's sign counter means
 * for the float conversions.
 *
 * fbcd() produces twelve significant decimal digits and the power of
 * ten of the first one, exactly from the binary mantissa and exponent.
 * The formatting below rounds those digits and lays them out; it does
 * not use the float helpers, so the only rounding is the one asked
 * for.
 */

#define putc(c)		(*pputc)(c)
#define NDIG		12
#define MAXD		128
#define MAXPREC		40
#define OUTSZ		128

static int big[MAXD];
static int blen;

static void
big_set(unsigned long v)
{
	blen = 0;
	if (v == 0) {
		big[0] = 0;
		blen = 1;
		return;
	}
	while (v != 0) {
		big[blen++] = v % 10;
		v /= 10;
	}
}

static void
big_mul2()
{
	int i, carry, t;

	carry = 0;
	for (i = 0; i < blen; i++) {
		t = big[i] * 2 + carry;
		big[i] = t % 10;
		carry = t / 10;
	}
	if (carry)
		big[blen++] = carry;
}

static void
big_div2()
{
	int i, rem, t;

	rem = 0;
	for (i = blen - 1; i >= 0; i--) {
		t = rem * 10 + big[i];
		big[i] = t / 2;
		rem = t & 1;
	}
	while (blen > 1 && big[blen - 1] == 0)
		blen--;
}

/*
 * Twelve significant decimal digits of the positive float val, and
 * the power of ten of the first one.  For 1.0 the digits are
 * 100000000000 and the exponent is 0.  Zero comes out as all zeros
 * and exponent 0.
 */
static void
fbcd(long val, int *pE, char *digits)
{
	int expf, shift, i, k, ms, e, next;
	int d[NDIG];
	unsigned long mant;

	expf = (val >> 24) & 0x7f;
	mant = (unsigned long)(val & 0xffffffL);
	if (expf == 0 || mant == 0) {
		for (i = 0; i < NDIG; i++)
			digits[i] = '0';
		*pE = 0;
		return;
	}
	shift = expf - 88;
	big_set(mant);
	if (shift >= 0) {
		for (i = 0; i < shift; i++)
			big_mul2();
		k = 0;
	} else {
		k = -shift;
		for (i = blen - 1; i >= 0; i--)
			big[i + k] = big[i];
		for (i = 0; i < k; i++)
			big[i] = 0;
		blen += k;
		for (i = 0; i < k; i++)
			big_div2();
	}
	ms = blen - 1;
	while (ms > 0 && big[ms] == 0)
		ms--;
	if (big[ms] == 0) {
		for (i = 0; i < NDIG; i++)
			digits[i] = '0';
		*pE = 0;
		return;
	}
	e = ms - k;
	for (i = 0; i < NDIG; i++) {
		int idx = ms - i;
		d[i] = (idx >= 0 && idx < blen) ? big[idx] : 0;
	}
	next = (ms - NDIG >= 0 && ms - NDIG < blen) ? big[ms - NDIG] : 0;
	if (next >= 5) {
		i = NDIG - 1;
		while (i >= 0) {
			if (++d[i] < 10)
				break;
			d[i] = 0;
			i--;
		}
		if (i < 0) {
			for (i = NDIG - 1; i > 0; i--)
				d[i] = d[i - 1];
			d[0] = 1;
			e++;
		}
	}
	for (i = 0; i < NDIG; i++)
		digits[i] = '0' + d[i];
	*pE = e;
}

/*
 * Round the digits to keep significant places.  keep <= 0 is the case
 * where the value is below the last place the caller asked for.
 */
static int
round_digits(char *d, int *pE, int keep)
{
	int i;

	if (keep < 0) {
		for (i = 0; i < NDIG; i++)
			d[i] = '0';
		*pE = 0;
		return 0;
	}
	if (keep == 0) {
		if (d[0] >= '5') {
			d[0] = '1';
			*pE = *pE + 1;
			return 1;
		}
		for (i = 0; i < NDIG; i++)
			d[i] = '0';
		*pE = 0;
		return 0;
	}
	if (keep >= NDIG)
		return NDIG;
	if (d[keep] >= '5') {
		i = keep - 1;
		while (i >= 0) {
			if (++d[i] <= '9')
				break;
			d[i] = '0';
			i--;
		}
		if (i < 0) {
			d[0] = '1';
			for (i = 1; i < keep; i++)
				d[i] = '0';
			*pE = *pE + 1;
		}
	}
	return keep;
}

static char
digit(d, n, pos)
char *d;
int n;
int pos;
{
	if (pos < 0 || pos >= n)
		return '0';
	return d[pos];
}

static int
build_f(op, d, n, E, prec)
char *op;
char *d;
int n, E, prec;
{
	int i, j;
	char *start;

	start = op;
	if (E >= 0) {
		for (i = 0; i <= E; i++)
			*op++ = digit(d, n, i);
		if (prec > 0) {
			*op++ = '.';
			for (j = 1; j <= prec; j++)
				*op++ = digit(d, n, E + j);
		}
	} else {
		*op++ = '0';
		if (prec > 0) {
			*op++ = '.';
			for (j = 1; j <= prec; j++)
				*op++ = digit(d, n, E + j);
		}
	}
	*op = 0;
	return op - start;
}

static int
build_e(op, d, n, E, prec)
char *op;
char *d;
int n, E, prec;
{
	int i, e;
	char *start;

	start = op;
	*op++ = d[0];
	if (prec > 0) {
		*op++ = '.';
		for (i = 1; i <= prec; i++)
			*op++ = digit(d, n, i);
	}
	*op++ = 'e';
	e = E;
	if (e < 0) {
		*op++ = '-';
		e = -e;
	} else
		*op++ = '+';
	if (e >= 100) {
		*op++ = e / 100 + '0';
		e %= 100;
	}
	*op++ = e / 10 + '0';
	*op++ = e % 10 + '0';
	*op = 0;
	return op - start;
}

/*
 * %g has no trailing zeros in its fraction, and no point if the
 * fraction is empty.  The exponent, if any, follows the fraction.
 */
static int
strip_g(s, len)
char *s;
int len;
{
	int i, j, epos, dot;

	epos = len;
	for (i = 0; i < len; i++)
		if (s[i] == 'e') {
			epos = i;
			break;
		}
	dot = -1;
	for (i = 0; i < epos; i++)
		if (s[i] == '.')
			dot = i;
	if (dot < 0)
		return len;
	i = epos - 1;
	while (i > dot && s[i] == '0')
		i--;
	if (i == dot)
		i--;
	i++;
	j = epos;
	while (j <= len)
		s[i++] = s[j++];
	return i - 1;
}

_fnum(val, prec, width, efmt, pputc)
char *val;
char prec;
unsigned char width;
unsigned char efmt;
void (*pputc)(int);
{
	char digits[NDIG];
	char out[OUTSZ];
	char *op;
	int E, keep, p, i, len, w, n, gmode;
	long x;
	unsigned char sign;

	x = *(long *)val;
	if (x < 0) {
		sign = 1;
		x = x & 0x7fffffffL;
	} else
		sign = 0;
	if (prec < 0)
		prec = 6;
	if (prec > MAXPREC)
		prec = MAXPREC;
	fbcd(x, &E, digits);
	op = out;
	if (sign)
		*op++ = '-';
	gmode = (efmt == 1);
	if (efmt == 2) {
		p = prec;
		keep = p + 1;
	} else if (efmt == 1) {
		p = prec;
		if (p < 1)
			p = 1;
		if (E < -4 || E >= p) {
			efmt = 2;
			p = p - 1;
			keep = p + 1;
		} else {
			efmt = 0;
			p = p - 1 - E;
			keep = E + p + 1;
		}
	} else {
		p = prec;
		keep = E + p + 1;
	}
	n = round_digits(digits, &E, keep);
	if (efmt == 2)
		len = build_e(op, digits, n, E, p);
	else
		len = build_f(op, digits, n, E, p);
	len += op - out;
	if (gmode)
		len = strip_g(out, len);
	w = width;
	if (w > len) {
		for (i = 0; i < w - len; i++)
			putc(' ');
		for (i = 0; i < len; i++)
			putc(out[i]);
		return w;
	}
	for (i = 0; i < len; i++)
		putc(out[i]);
	return len;
}

/* vim: set tabstop=4 shiftwidth=4 noexpandtab: */
