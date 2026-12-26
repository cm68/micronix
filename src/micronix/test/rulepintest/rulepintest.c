/*
 * Pins for pass2 rewrite rules that nothing else in the corpus
 * reaches.  Each function is shaped to hit a specific rule for a
 * value in a less usual home - a byte accumulator fed by a word
 * call result, a byte shift by a register-homed count, a narrowing
 * store through the index register.
 *
 * The pointer-as-count and pointer-as-addend cases are ccc-only:
 * they pin rule shapes whose operands are pointer-typed, which C
 * does not allow and the host reference compiler rejects.  They are
 * guarded so the native build still serves as the reference for the
 * ordinary shapes.
 */
#define CHECK(n, got, want)	if ((got) != (want)) return (n)

unsigned char g_ub, g_ub2, g_ua[4];
char g_ca[4];
short g_idx;
char g_buf[4];
char *g_cp;
short g_ss;
char g_pbuf[4];
char *g_gp;

/* LSHIFT by 8 with the value in its BC home: ld h,c / ld l,0 */
short
sh8(short x)
{
	register short n;

	n = x;
	return n << 8;
}

/* LSHIFT by a runtime count in a register home, constant and
 * byte-variable left operands */
void
shbc(short x)
{
	register short n;

	n = x;
	g_ub = 1 << n;
	g_ub2 = g_ub2 << n;
}

/* ASSIGN REGVAR INHL: a word result narrowed into both byte
 * register homes, B and C */
short
w2reg(short x)
{
	register char b;
	register char c;

	b = g_ub;
	c = g_ub2;
	b = x * 3;
	c = x * 5;
	g_ub = b;
	g_ub2 = c;
	return (short)(b & 0xff) + (short)(c & 0xff);
}

/* ASSIGN DEREF INHL REGVAR RF_IX: a word narrowed through a register
 * pointer homed in IX */
short
stix(short x, char *base)
{
	register char *p;

	p = base;
	*p = x * 3;
	return (short)(*p & 0xff);
}

/* Computed lvalue whose RHS leaves HL alone: address stays in HL */
short
stbyte(short v)
{
	g_gp = g_pbuf;
	g_ub2 = (unsigned char)v;
	*++g_gp = g_ub2;
	return (short)(g_pbuf[1] & 0xff);
}

/* Computed lvalue with an RHS that needs HL but leaves DE free:
 * the address is parked in DE and stored through the DE rules */
short
stword(short v)
{
	g_ss = v;
	g_gp = g_pbuf;
	*++g_gp = g_ss >> 8;
	return (short)(g_pbuf[1] & 0xff);
}

/* Side-effecting comma RHS consuming HL, yielding a constant: the
 * address sits in DE and P_NUM,INDE stores the literal */
short
stconst(short v)
{
	g_ss = v;
	g_gp = g_pbuf;
	*++g_gp = (g_ss = g_ss, 5);
	return (short)(g_pbuf[1] & 0xff);
}

#ifdef CCC
char *
retp(void)
{
	return (char *)3;
}

/* PLUS INA INDE: a byte accumulator plus a word call result in DE */
short
plusde(void)
{
	g_ub = 10;
	g_ub += retp();
	return g_ub;
}

/* RSHIFT INA INBC, signed and unsigned: a byte shifted in place by a
 * count homed in BC (here the low byte of a pointer register home) */
short
rshbc(void)
{
	char *p;
	short r;

	p = g_cp;
	g_cp = p;
	g_ca[0] = -16;
	g_idx = 0;
	g_ca[g_idx++] >>= p;
	g_ua[0] = 0x80;
	g_idx = 0;
	g_ua[g_idx++] >>= p;
	r = (short)g_ca[0];
	r += (short)g_ua[0];
	return r;
}
#endif

int
main()
{
	CHECK(1, sh8(0x12), 0x1200);

	g_ub2 = 1;
	shbc(3);
	CHECK(2, g_ub, 8);
	CHECK(3, g_ub2, 8);

	CHECK(4, w2reg(5), 15 + 25);
	CHECK(5, g_ub, 15);
	CHECK(6, g_ub2, 25);

	g_buf[0] = 0;
	CHECK(7, stix(5, g_buf), 15);
	CHECK(8, (short)g_buf[0], 15);

	g_pbuf[0] = 0;
	g_pbuf[1] = 0;
	g_pbuf[2] = 0;
	CHECK(12, stbyte(0x5a), 0x5a);
	CHECK(13, stword(0x1234), 0x12);
	CHECK(14, stconst(9), 5);
	CHECK(15, g_ss, 9);

#ifdef CCC
	g_cp = (char *)2;
	CHECK(9, plusde(), 13);

	CHECK(10, rshbc(), -4 + 32);
	CHECK(11, g_idx, 1);
#endif
	return 0;
}
