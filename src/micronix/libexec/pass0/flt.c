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
#include "sys.h"
#include "cpp.h"
#include "lexeme.h"
#include "flt.h"

extern void pull(struct token *);
extern unsigned char cfprev;
extern unsigned char scopedep;
extern unsigned char cfprio(unsigned char);

unsigned char flt_active;
unsigned char fltguard;
unsigned char flt_decl_guard;

static struct tokarray fin, fout;
static struct pendbuf fq;
static struct token fbuf;
static unsigned char fcount;
static int fused;
static struct token fcur;
static struct token otok;
static struct token ztok;
static struct token fref;

static void
fpushout(void)
{
	tarr_push(&fout, &fcur);
}
static unsigned char fbad, fsaw;

#define FM_MAX 16
static char *fmn[FM_MAX];
static unsigned char fmnn;

void
fmadd(char *name)
{
	if (!flt_active || !name || fmnn >= FM_MAX)
		return;
	fmn[fmnn++] = name;
}

static unsigned char cflt;
static char *fhop[11];
static char *hn[] = {
	"fmul", "fadd", "fsub", "fdiv", "fneg",
	"feq", "fne", "fle", "flt", "fge", "fgt"
};

static void parse_bin(unsigned char, unsigned char *);
static void parse_unary(unsigned char *);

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

static void
fmove(void)
{
	fget();
	fpushout();
}

static void
oinst(int pos, struct token *t)
{
	int old = fout.count;
	int i;

	toksynth(&ztok, E_O_F);
	tarr_push(&fout, &ztok);
	/*
	 * Move whole tokens with tokcpy rather than copying them byte by
	 * byte, which loses pointer provenance on capability hosts.
	 */
	for (i = old; i > pos; i--)
		tokcpy(&fout.buf[i], &fout.buf[i - 1]);
	tokcpy(&fout.buf[pos], t);
}

static void
oref(struct token *ref)
{
	otok.lineno = ref->lineno;
	otok.filename = ref->filename;
}

static void
oins(int pos, unsigned char type, struct token *ref)
{

	toksynth(&otok, type);
	oref(ref);
	oinst(pos, &otok);
}

static void
parse_prim(unsigned char *f)
{
	unsigned char t = fpeek()->type;
	char *name;
	unsigned char i;

	*f = 0;
	cflt = 0;
	switch (t) {
	case FNUMBER:
		fmove();
		*f = 1;
		cflt = 1;
		fsaw = 1;
		return;
	case NUMBER:
	case INUMBER:
	case LNUMBER:
		fmove();
		return;
	case SYM:
		fget();
		name = fcur.v.name;
		fpushout();
		cflt = vfltfind(name);
		*f = cflt;
		if (fpeek()->type == LPAR) {
			fmove();
			if (fpeek()->type != RPAR) {
				for (;;) {
					parse_bin(13, f);
					if (fbad)
						return;
					if (fpeek()->type != COMMA)
						break;
					fmove();
				}
			}
			if (fpeek()->type != RPAR) {
				fbad = 1;
				return;
			}
			fmove();
			*f = cflt = 0;
			if (vfltfind(name)) {
				*f = cflt = 1;
				fsaw = 1;
			}
			return;
		}
		if (fpeek()->type == DOT || fpeek()->type == ARROW) {
			fmove();
			if (fpeek()->type != SYM) {
				fbad = 1;
				return;
			}
			fget();
			name = fcur.v.name;
			fpushout();
			for (i = 0; i < fmnn; i++)
				if (fmn[i] == name)
					break;
			*f = cflt = (i < fmnn);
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
		fmove();
		parse_bin(13, f);
		if (fbad)
			return;
		if (fpeek()->type != RPAR) {
			fbad = 1;
			return;
		}
		fmove();
		return;
	}
	fbad = 1;
}

static void
parse_unary(unsigned char *f)
{
	unsigned char t = fpeek()->type;
	struct token ref;
	unsigned char s;
	int e;

	switch (t) {
	case MINUS:
		tokcpy(&ref, fpeek());
		fget();
		s = fout.count;
		parse_unary(f);
		if (fbad)
			return;
		if (*f) {
			e = fout.count;
			toksynthnam(&otok, SYM, fhop[4]);
			oref(&ref);
			oinst(s, &otok);
			oins(s + 1, LPAR, &ref);
			oins(e + 2, RPAR, &ref);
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
	case STAR:	return fhop[0];
	case PLUS:	return fhop[1];
	case MINUS:	return fhop[2];
	case DIV:	return fhop[3];
	}
	if (op >= EQ && op <= GT)
		return fhop[op - (EQ - 5)];
	return 0;
}

static void
parse_bin(unsigned char limit, unsigned char *f)
{
	unsigned char lf, rf, p;
	int ls, le;
	unsigned char op;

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
		tokcpy(&fref, &fout.buf[ls]);
		if (lf && rf) {
			char *hf = hop(op);

			if (hf) {
				toksynthnam(&otok, SYM, hf);
				oref(&fref);
				oinst(ls, &otok);
				oins(ls + 1, LPAR, &fref);
				oins(le + 2, COMMA, &fref);
				toksynth(&otok, RPAR);
				oref(&fref);
				tarr_push(&fout, &otok);
				*f = op >= EQ ? 0 : 1;
				fsaw = 1;
			} else {
				oins(le, op, &fref);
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
			oins(le, op, &fref);
			*f = 0;
		}
		cflt = *f;
		lf = *f;
		le = fout.count;
	}
}

unsigned char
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
	fhop[0] = 0;
}

void
flt_try(struct token *t)
{
	int i;
	unsigned char f;

	if (!flt_active || (token_props[t->type] & TF_LINE))
		return;
	if (t->type == LPAR && (token_props[cfprev] & TF_COND))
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
		for (i = 0; i < 11; i++)
			fhop[i] = intern(hn[i]);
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
	if (fbad || !fsaw || fout.count == 0) {
		pend_buf(&fq, &fin.buf[1], fin.count - 1);
		return;
	}
	tokcpy(t, &fout.buf[0]);
	pend_buf(&fq, &fout.buf[1], fout.count - 1);
	pend_buf(&fq, &fin.buf[fused], fin.count - fused);
}
