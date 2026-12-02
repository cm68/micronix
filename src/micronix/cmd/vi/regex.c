/*
 * regex.c - the basic regular expression matcher from 2.11BSD grep.
 *
 * The ex address /re/ and ?re? use this, so a pattern may have ^, $,
 * ., *, a bracket class, \(...\) groups and \1 back references.  The
 * code is the self-contained machine cmd/grep carries, trimmed to a
 * compiler and a yes/no match of one line; the line is passed as a
 * C string and the answer is whether it matches anywhere.
 */
#define	CBRA	1
#define	CCHR	2
#define	CDOT	4
#define	CCL	6
#define	NCCL	8
#define	CDOL	10
#define	CEOF	11
#define	CKET	12
#define	CBACK	18

#define	STAR	01

#define	ESIZE	256
#define	NBRA	9

static char expbuf[ESIZE];
static unsigned char circf;
static char *braslist[NBRA];
static char *braelist[NBRA];
char *re_start, *re_end;
static char bittab[] = {
	1, 2, 4, 8, 16, 32, 64, 128
};

static int re_advance(char *lp, char *ep);
static int ecmp(char *a, char *b, int count);

/*
 * Compile pat into expbuf.  Returns 0 on success, -1 on a malformed
 * pattern or a pattern too big for the compiled buffer.
 */
int
re_compile(char *pat)
{
	register int c;
	register char *ep, *sp;
	char *cstart;
	char *lastep;
	int cclcnt, closed, numbra, neg;
	char bracket[NBRA], *bracketp;

	ep = expbuf;
	sp = pat;
	lastep = 0;
	bracketp = bracket;
	closed = numbra = 0;
	circf = 0;
	for (cclcnt = 0; cclcnt < NBRA; cclcnt++) {
		braslist[cclcnt] = 0;
		braelist[cclcnt] = 0;
	}
	if (*sp == '^') {
		circf = 1;
		sp++;
	}
	for (;;) {
		if (ep >= &expbuf[ESIZE])
			return -1;
		if ((c = *sp++) != '*')
			lastep = ep;
		switch (c) {

		case '\0':
			*ep++ = CEOF;
			return 0;

		case '.':
			*ep++ = CDOT;
			continue;

		case '*':
			if (lastep == 0 || *lastep == CBRA || *lastep == CKET)
				goto defchar;
			*lastep |= STAR;
			continue;

		case '$':
			if (*sp != '\0')
				goto defchar;
			*ep++ = CDOL;
			continue;

		case '[':
			if (&ep[17] >= &expbuf[ESIZE])
				return -1;
			*ep++ = CCL;
			neg = 0;
			if ((c = *sp++) == '^') {
				neg = 1;
				c = *sp++;
			}
			cstart = sp;
			do {
				if (c == '\0')
					return -1;
				if (c == '-' && sp > cstart && *sp != ']') {
					int lo = sp[-2] & 0177;
					int hi = *sp & 0177;

					for (; lo < hi; lo++)
						ep[lo >> 3] |= bittab[lo & 07];
					sp++;
				}
				{
					int uc = c & 0177;

					ep[uc >> 3] |= bittab[uc & 07];
				}
			} while ((c = *sp++) != ']');
			if (neg) {
				for (cclcnt = 0; cclcnt < 16; cclcnt++)
					ep[cclcnt] ^= -1;
				ep[0] &= 0376;
			}
			ep += 16;
			continue;

		case '\\':
			if ((c = *sp++) == 0)
				return -1;
			if (c == '(') {
				if (numbra >= NBRA)
					return -1;
				*bracketp++ = numbra;
				*ep++ = CBRA;
				*ep++ = numbra++;
				continue;
			}
			if (c == ')') {
				if (bracketp <= bracket)
					return -1;
				*ep++ = CKET;
				*ep++ = *--bracketp;
				closed++;
				continue;
			}
			if (c >= '1' && c <= '9') {
				if ((c -= '1') >= closed)
					return -1;
				*ep++ = CBACK;
				*ep++ = c;
				continue;
			}

		defchar:
		default:
			*ep++ = CCHR;
			*ep++ = c;
		}
	}
}

/*
 * Does line match the compiled pattern anywhere?  A pattern that
 * begins with ^ is anchored and is tried only at the start.
 */
int
re_match(char *line)
{
	char *p = line;
	int i;

	if (circf) {
		for (i = 0; i < NBRA; i++) {
			braslist[i] = 0;
			braelist[i] = 0;
		}
		re_start = p;
		return re_advance(p, expbuf);
	}
	do {
		for (i = 0; i < NBRA; i++) {
			braslist[i] = 0;
			braelist[i] = 0;
		}
		re_start = p;
		if (re_advance(p, expbuf))
			return 1;
	} while (*p++);
	return 0;
}

char *
re_group_start(int i)
{
	if (i < 0 || i >= NBRA)
		return 0;
	return braslist[i];
}

char *
re_group_end(int i)
{
	if (i < 0 || i >= NBRA)
		return 0;
	return braelist[i];
}

int
re_anchored(void)
{
	return circf;
}

static int
re_advance(lp, ep)
char *lp, *ep;
{
	register char *curlp;
	char c;
	char *bbeg;
	int ct;

	for (;;) switch (*ep++) {

	case CCHR:
		if (*ep++ == *lp++)
			continue;
		return 0;

	case CDOT:
		if (*lp++)
			continue;
		return 0;

	case CDOL:
		if (*lp == 0)
			continue;
		return 0;

	case CEOF:
		re_end = lp;
		return 1;

	case CCL:
		c = *lp++ & 0177;
		if (ep[c >> 3] & bittab[c & 07]) {
			ep += 16;
			continue;
		}
		return 0;

	case CBRA:
		braslist[*ep++] = lp;
		continue;

	case CKET:
		braelist[*ep++] = lp;
		continue;

	case CBACK:
		bbeg = braslist[*ep];
		if (braelist[*ep] == 0)
			return 0;
		ct = braelist[*ep++] - bbeg;
		if (ecmp(bbeg, lp, ct)) {
			lp += ct;
			continue;
		}
		return 0;

	case CBACK | STAR:
		bbeg = braslist[*ep];
		if (braelist[*ep] == 0)
			return 0;
		ct = braelist[*ep++] - bbeg;
		curlp = lp;
		while (ecmp(bbeg, lp, ct))
			lp += ct;
		while (lp >= curlp) {
			if (re_advance(lp, ep))
				return 1;
			lp -= ct;
		}
		return 0;

	case CDOT | STAR:
		curlp = lp;
		while (*lp++);
		goto star;

	case CCHR | STAR:
		curlp = lp;
		while (*lp++ == *ep);
		ep++;
		goto star;

	case CCL | STAR:
		curlp = lp;
		do {
			c = *lp++ & 0177;
		} while (ep[c >> 3] & bittab[c & 07]);
		ep += 16;
		goto star;

	star:
		if (--lp == curlp)
			continue;
		if (*ep == CCHR) {
			c = ep[1];
			do {
				if (*lp != c)
					continue;
				if (re_advance(lp, ep))
					return 1;
			} while (lp-- > curlp);
			return 0;
		}
		do {
			if (re_advance(lp, ep))
				return 1;
		} while (lp-- > curlp);
		return 0;

	default:
		return 0;
	}
}

static int
ecmp(a, b, count)
char *a, *b;
int count;
{
	register int cc = count;

	while (cc--)
		if (*a++ != *b++)
			return 0;
	return 1;
}
