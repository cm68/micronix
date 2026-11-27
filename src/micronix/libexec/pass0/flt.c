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
extern unsigned char scopedep;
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

#define FM_MAX 16
static char *fmn[FM_MAX];
static unsigned char fmnn;

static unsigned char
fmfind(char *name)
{
	unsigned char i;

	for (i = 0; i < fmnn; i++)
		if (fmn[i] == name)
			return 1;
	return 0;
}

void
fmadd(char *name)
{
	if (!flt_active || !name || fmnn >= FM_MAX)
		return;
	fmn[fmnn++] = name;
}

static unsigned char cflt;
static char *h_add, *h_sub, *h_mul, *h_div, *h_neg;
static char *h_eq, *h_ne, *h_lt, *h_le, *h_gt, *h_ge;

static void parse_bin(int, int *);
static void parse_unary(int *);

void
flt_padd(char *name)
{
	unsigned char save = scopedep;

	if (!flt_active || !name)
		return;
	scopedep = 1;
	vflt(name);
	scopedep = save;
}

void
flt_pclear(void)
{
	unsigned char save = scopedep;

	if (!flt_active)
		return;
	scopedep = 0;
	vpop();
	scopedep = save;
}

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
oinst(int pos, struct token *t)
{
	int old = fout.count;

	ogrow(1);
	bmove((char *)&fout.buf[pos + 1], (char *)&fout.buf[pos],
	    (old - pos) * sizeof(struct token));
	tokcpy(&fout.buf[pos], t);
}

static void
oins(int pos, unsigned char type, struct token *ref)
{
	struct token t;

	toksynth(&t, type);
	t.lineno = ref->lineno;
	t.filename = ref->filename;
	oinst(pos, &t);
}

static void
oinsym(int pos, char *name, struct token *ref)
{
	struct token t;

	toksynthnam(&t, SYM, name);
	t.lineno = ref->lineno;
	t.filename = ref->filename;
	oinst(pos, &t);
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
	cflt = 0;
	switch (t) {
	case FNUMBER:
		fget();
		tarr_push(&fout, &fcur);
		*f = 1;
		cflt = 1;
		fsaw = 1;
		return;
	case NUMBER:
	case INUMBER:
	case LNUMBER:
		fget();
		tarr_push(&fout, &fcur);
		return;
		fget();
		tarr_push(&fout, &fcur);
		return;
	case SYM:
		fget();
		name = fcur.v.name;
		tarr_push(&fout, &fcur);
		cflt = vfltfind(name);
		*f = cflt;
		if (fpeek()->type == LPAR) {
			fget();
			tarr_push(&fout, &fcur);
			if (fpeek()->type != RPAR) {
				for (;;) {
					parse_bin(13, f);
					if (fbad)
						return;
					if (fpeek()->type != COMMA)
						break;
					fget();
					tarr_push(&fout, &fcur);
				}
			}
			if (fpeek()->type != RPAR) {
				fbad = 1;
				return;
			}
			fget();
			tarr_push(&fout, &fcur);
			*f = cflt = 0;
			if (vfltfind(name)) {
				*f = cflt = 1;
				fsaw = 1;
			}
			return;
		}
		if (fpeek()->type == DOT || fpeek()->type == ARROW) {
			fget();
			tarr_push(&fout, &fcur);
			if (fpeek()->type != SYM) {
				fbad = 1;
				return;
			}
			fget();
			name = fcur.v.name;
			tarr_push(&fout, &fcur);
			*f = cflt = fmfind(name);
			if (*f)
				fsaw = 1;
			return;
		}
		if (vfltfind(name)) {
			*f = 1;
			cflt = 1;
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
	}
	parse_prim(f);
}

static char *
hop(unsigned char op)
{
	switch (op) {
	case PLUS:	return h_add;
	case MINUS:	return h_sub;
	case STAR:	return h_mul;
	case DIV:	return h_div;
	case EQ:	return h_eq;
	case NEQ:	return h_ne;
	case LT:	return h_lt;
	case LE:	return h_le;
	case GT:	return h_gt;
	case GE:	return h_ge;
	}
	return 0;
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
			char *hf = hop(op);

			if (hf) {
				ohelper(hf, ls, le, &ref);
				*f = op >= EQ ? 0 : 1;
				fsaw = 1;
			} else {
				oins(le, op, &ref);
				*f = 0;
			}
		} else if (lf || rf) {
			/*
			 * One float and one not.  There is no implicit
			 * conversion in this language; say so instead of
			 * quietly doing long arithmetic on a bit pattern.
			 */
			fbad = 1;
			fsaw = 1;
			gripe(ER_C_FX);
			return;
		} else {
			oins(le, op, &ref);
			*f = 0;
		}
		cflt = *f;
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
	fmnn = 0;
	cflt = 0;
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
	case SYM:
	case LPAR:
	case MINUS:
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
