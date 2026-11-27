/*
 * flt.c - floating operators as helper calls.
 *
 * A float is a long bit pattern.  There is no conversion: an operator
 * is rewritten only when both of its operands are floats.  A mixed
 * expression is left exactly as written, to mean whatever the long
 * operators mean; helper calls are explicit.
 *
 * The only type knowledge is a flag on a scalar variable, set when its
 * declaration used the float marker.  A translation unit that never
 * declared float or double pays one flag test per token.
 */
#include <stdlib.h>
#include <string.h>
#include "cpp.h"
#include "lexeme.h"
#include "flt.h"

extern void pull(struct token *);
extern unsigned char cfprev;
extern int cfprio(unsigned char);

unsigned char flt_active;
unsigned char fltguard;
unsigned char flt_decl_guard;

static struct tokarray fin, fout;
static struct pendbuf fq;
static struct token fbuf;
static unsigned char fcount;
static int fused;
static struct token fcur;
static unsigned char fbad, fsaw;

static char *h_add, *h_sub, *h_mul, *h_div, *h_neg;
static char *h_eq, *h_ne, *h_lt, *h_le, *h_gt, *h_ge;

static void parse_bin(int, int *);
static void parse_unary(int *);

/*
 * Input: two-token lookahead.  Every pulled token goes into fin;
 * fused counts the ones consumed, so fin.buf[fused..] is the tail
 * that must follow the rewritten expression.
 */
static struct token *
fpeek(void)
{
	if (!fcount) {
		pull(&fbuf);
		tarr_push(&fin, &fbuf);
		fcount = 1;
	}
	return &fbuf;
}

static void
fget(void)
{
	tokcpy(&fcur, fpeek());
	fcount = 0;
	fused++;
}

/* overlapping copy, backwards when the destination is higher */
static void
bmove(char *d, char *s, int n)
{
	int i;

	if (d > s)
		for (i = n - 1; i >= 0; i--)
			d[i] = s[i];
	else
		for (i = 0; i < n; i++)
			d[i] = s[i];
}

static void
ogrow(int n)
{
	struct token z;

	toksynth(&z, E_O_F);
	while (n-- > 0)
		tarr_push(&fout, &z);
}

static void
oins(int pos, unsigned char type, struct token *ref)
{
	struct token t;
	int old = fout.count;

	toksynth(&t, type);
	t.lineno = ref->lineno;
	t.filename = ref->filename;
	ogrow(1);
	bmove((char *)&fout.buf[pos + 1], (char *)&fout.buf[pos],
	    (old - pos) * sizeof(struct token));
	tokcpy(&fout.buf[pos], &t);
}

static void
oinsym(int pos, char *name, struct token *ref)
{
	struct token t;
	int old = fout.count;

	toksynthnam(&t, SYM, name);
	t.lineno = ref->lineno;
	t.filename = ref->filename;
	ogrow(1);
	bmove((char *)&fout.buf[pos + 1], (char *)&fout.buf[pos],
	    (old - pos) * sizeof(struct token));
	tokcpy(&fout.buf[pos], &t);
}

static void
opush(unsigned char type, struct token *ref)
{
	struct token t;

	toksynth(&t, type);
	t.lineno = ref->lineno;
	t.filename = ref->filename;
	tarr_push(&fout, &t);
}

/* fneg ( operand ) */
static void
owrap(int start, int end, char *fn, struct token *ref)
{
	oinsym(start, fn, ref);
	oins(start + 1, LPAR, ref);
	oins(end + 2, RPAR, ref);
}

/* fn ( left , right ) */
static void
ohelper(char *fn, int ls, int le, struct token *ref)
{
	oinsym(ls, fn, ref);
	oins(ls + 1, LPAR, ref);
	oins(le + 2, COMMA, ref);
	opush(RPAR, ref);
}

static void
parse_prim(int *f)
{
	unsigned char t = fpeek()->type;
	char *name;

	*f = 0;
	switch (t) {
	case FNUMBER:
		fget();
		tarr_push(&fout, &fcur);
		*f = 1;
		fsaw = 1;
		return;
	case NUMBER:
	case INUMBER:
	case LNUMBER:
	case STRING:
		fget();
		tarr_push(&fout, &fcur);
		return;
	case SYM:
		fget();
		name = fcur.v.name;
		tarr_push(&fout, &fcur);
		if (vfltfind(name)) {
			*f = 1;
			fsaw = 1;
		}
		return;
	case LPAR:
		fget();
		tarr_push(&fout, &fcur);
		parse_bin(13, f);
		if (fbad)
			return;
		if (fpeek()->type != RPAR) {
			fbad = 1;
			return;
		}
		fget();
		tarr_push(&fout, &fcur);
		return;
	}
	fbad = 1;
}

static void
parse_unary(int *f)
{
	unsigned char t = fpeek()->type;
	struct token ref;
	int s;

	switch (t) {
	case PLUS:
		fget();
		tarr_push(&fout, &fcur);
		parse_unary(f);
		return;
	case MINUS:
		tokcpy(&ref, fpeek());
		fget();
		s = fout.count;
		parse_unary(f);
		if (fbad)
			return;
		if (*f) {
			owrap(s, fout.count, h_neg, &ref);
			fsaw = 1;
		} else
			oins(s, MINUS, &ref);
		return;
	case BANG:
		fget();
		tarr_push(&fout, &fcur);
		parse_unary(f);
		*f = 0;
		return;
	case STAR:
	case AMPER:
		fget();
		tarr_push(&fout, &fcur);
		parse_unary(f);
		*f = 0;
		return;
	case TWIDDLE:
	case INCR:
	case DECR:
		fget();
		tarr_push(&fout, &fcur);
		parse_unary(f);
		*f = 0;
		return;
	}
	parse_prim(f);
}

static void
parse_bin(int limit, int *f)
{
	int lf, rf, p;
	int ls, le;
	unsigned char op;
	struct token ref;

	ls = fout.count;
	parse_unary(f);
	lf = *f;
	le = fout.count;
	for (;;) {
		if (fbad)
			return;
		op = fpeek()->type;
		if (op == QUES)
			return;
		p = cfprio(op);
		if (!p || p > limit)
			return;
		fget();
		parse_bin(p - 1, &rf);
		if (fbad)
			return;
		tokcpy(&ref, &fout.buf[ls]);
		if (lf && rf) {
			switch (op) {
			case PLUS:
				ohelper(h_add, ls, le, &ref);
				*f = 1; fsaw = 1;
				break;
			case MINUS:
				ohelper(h_sub, ls, le, &ref);
				*f = 1; fsaw = 1;
				break;
			case STAR:
				ohelper(h_mul, ls, le, &ref);
				*f = 1; fsaw = 1;
				break;
			case DIV:
				ohelper(h_div, ls, le, &ref);
				*f = 1; fsaw = 1;
				break;
			case EQ:
				ohelper(h_eq, ls, le, &ref);
				*f = 0; fsaw = 1;
				break;
			case NEQ:
				ohelper(h_ne, ls, le, &ref);
				*f = 0; fsaw = 1;
				break;
			case LT:
				ohelper(h_lt, ls, le, &ref);
				*f = 0; fsaw = 1;
				break;
			case LE:
				ohelper(h_le, ls, le, &ref);
				*f = 0; fsaw = 1;
				break;
			case GT:
				ohelper(h_gt, ls, le, &ref);
				*f = 0; fsaw = 1;
				break;
			case GE:
				ohelper(h_ge, ls, le, &ref);
				*f = 0; fsaw = 1;
				break;
			default:
				oins(le, op, &ref);
				*f = 0;
				break;
			}
		} else {
			if (lf || rf) {
				/*
				 * One float and one not.  There is no
				 * implicit conversion in this language;
				 * say so instead of quietly doing long
				 * arithmetic on a bit pattern.
				 */
				fbad = 1;
				fsaw = 1;
				gripe(ER_C_FX);
				return;
			}
			oins(le, op, &ref);
			*f = 0;
		}
		lf = *f;
		le = fout.count;
	}
}

int
flt_pull(struct token *t)
{
	if (!pend_has(&fq))
		return 0;
	pend_pop(&fq, t);
	return 1;
}

void
fltinit(void)
{
	fcount = 0;
	fused = 0;
	fbad = fsaw = 0;
	fltguard = 0;
	flt_decl_guard = 0;
	flt_active = 0;
	fin.buf = 0;
	fout.buf = 0;
	fq.buf = 0;
	h_add = 0;
}

void
flt_try(struct token *t)
{
	int i, f;

	if (!flt_active || t->type == NEWLINE || t->type == LINENO)
		return;
	if (t->type == LPAR && (cfprev == IF || cfprev == WHILE ||
	    cfprev == FOR || cfprev == SWITCH))
		return;
	switch (t->type) {
	case FNUMBER:
	case NUMBER:
	case INUMBER:
	case LNUMBER:
	case STRING:
	case SYM:
	case LPAR:
	case PLUS:
	case MINUS:
	case BANG:
	case TWIDDLE:
	case STAR:
	case AMPER:
	case INCR:
	case DECR:
		break;
	default:
		return;
	}
	if (!fin.buf) {
		tarr_init(&fin, 32);
		tarr_init(&fout, 32);
		pend_init(&fq, 32);
		h_add = intern("fadd");
		h_sub = intern("fsub");
		h_mul = intern("fmul");
		h_div = intern("fdiv");
		h_neg = intern("fneg");
		h_eq = intern("feq");
		h_ne = intern("fne");
		h_lt = intern("flt");
		h_le = intern("fle");
		h_gt = intern("fgt");
		h_ge = intern("fge");
	}
	tarr_reset(&fin);
	tarr_reset(&fout);
	fcount = 0;
	fused = 0;
	fbad = fsaw = 0;
	tokcpy(&fbuf, t);
	fcount = 1;
	tarr_push(&fin, t);
	fltguard = 1;
	parse_bin(13, &f);
	fltguard = 0;
	if (fbad || !fsaw) {
		for (i = 1; i < fin.count; i++)
			pend_push(&fq, &fin.buf[i]);
		return;
	}
	if (fout.count == 0) {
		for (i = 1; i < fin.count; i++)
			pend_push(&fq, &fin.buf[i]);
		return;
	}
	tokcpy(t, &fout.buf[0]);
	for (i = 1; i < fout.count; i++)
		pend_push(&fq, &fout.buf[i]);
	for (i = fused; i < fin.count; i++)
		pend_push(&fq, &fin.buf[i]);
}
