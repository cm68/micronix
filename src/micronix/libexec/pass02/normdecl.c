/*
 * normdecl.c - declaration and aggregate lowering.
 *
 * Split from norm.c: the declaration/aggregate walker is the larger
 * half of the normalizer and a separate translation unit keeps cpp's
 * per-unit tables from holding both halves at once.  norm.c keeps the
 * token core, statement lowering and the driver.
 */
#include "sys.h"
#include "cpp.h"
#include "normdef.h"
#include "lexeme.h"
#include "flt.h"

/* norm.c: the token core and output helpers */
void pull(struct token *);
void pushb(struct token *);
void out(struct token *);
void outt(unsigned char);
void outat(unsigned char, struct token *);
void outarr(struct tokarray *);
void outspec(void);
void outlab(char, int, char);
void outgoto(char, int, char);
extern unsigned char cfprio(unsigned char);

/* declaration buffers (a declaration never nests inside another) */
struct tokarray spec_a;
struct tokarray dini_a;

struct dname names[NAME_MAX];
unsigned char name_cnt;
unsigned char cur_stars;

struct dinit assigns[ASSIGN_MAX];
unsigned char assign_cnt;
void aggprime(void);
void mpush(char *tag, unsigned char isu);
void mtok(struct token *t);
void arrstart(char *name, unsigned char stars);
void arrtok(struct token *t);
void arrdone(void);
/*
 * Declaration splitting (from filtdecl)
 */
int
specs_static(void)
{
	return tokhas(&spec_a, STATIC);
}

struct dinit *
init_for(char *name)
{
	register struct dinit *ap = assigns;
	unsigned char n = assign_cnt + 1;

	while (--n) {
		if (ap->name == name)
			return ap;
		ap++;
	}
	return 0;
}

/* type SYM [, SYM]* ; - initializers stay inline only for statics */
void
emit_decl(void)
{
	register struct dname *np;
	unsigned char n;
	struct dinit *ap;
	unsigned char j;
	unsigned char keep = specs_static();
	struct token *ref = &spec_a.buf[0];

	outspec();

	np = names;
	n = name_cnt + 1;
	while (--n) {
		for (j = np->star_count; j > 0; j--)
			outat(STAR, ref);
		outsym(np->name, ref);
		if (keep && (ap = init_for(np->name))) {
			outat(ASSIGN, ref);
			for (j = 0; j < ap->init_len; j++)
				out(&ap->init[j]);
		}
		if (n > 1)
			outat(COMMA, ref);
		np++;
	}
	outat(SEMI, ref);
}

/* name = init ; for each captured initializer */
void
emit_assigns(void)
{
	register struct dinit *ap;
	unsigned char n;
	unsigned char j;
	struct token *ref;

	ap = assigns;
	n = assign_cnt + 1;
	while (--n) {
		ref = ap->init_len > 0 ? &ap->init[0] : &spec_a.buf[0];
		outsym(ap->name, ref);
		outat(ASSIGN, ref);
		for (j = 0; j < ap->init_len; j++)
			out(&ap->init[j]);
		outat(SEMI, ref);
		free(ap->init);
		ap++;
	}
	assign_cnt = 0;
}

void
drop_assigns(void)
{
	register struct dinit *ap = assigns;
	unsigned char n = assign_cnt + 1;

	while (--n)
		free((ap++)->init);
	assign_cnt = 0;
}

void
save_init(char *name)
{
	if (assign_cnt < ASSIGN_MAX && dini_a.count > 0) {
		struct dinit *ap;
		int n;

		n = dini_a.count;
		ap = &assigns[assign_cnt++];
		ap->name = name;
		ap->init = (struct token *)xalloc(n * sizeof(struct token));
		memcpy(ap->init, dini_a.buf, n * sizeof(struct token));
		ap->init_len = dini_a.count;
	}
	tarr_reset(&dini_a);
}

void
save_name(char *name)
{
	if (name_cnt < NAME_MAX) {
		register struct dname *np = &names[name_cnt++];

		np->name = name;
		np->star_count = cur_stars;
	}
	cur_stars = 0;
}


unsigned char spec_isagg;
unsigned char spec_flt;

unsigned short specbase(void)
{
	unsigned short base = 0;
	unsigned char i;

	spec_isagg = 0;
	spec_flt = 0;
	for (i = 0; i < spec_a.count; i++) {
		unsigned char c = spec_a.buf[i].type;

		switch (c) {
		case STRUCT:
		case UNION:
			spec_isagg = 1;
			if (i + 1 < spec_a.count &&
			    spec_a.buf[i+1].type == SYM) {
				return stfind(spec_a.buf[i+1].v.name);
			}
			return 0;
		case ENUM:
			return 0;
		case FLOAT:
		case DOUBLE:
			spec_flt = 1;
			base = 4;
			break;
		default:
			if (szkw(c))
				base = kwsz(c, base);
			break;
		}
	}
	return base;
}

/* the scalar/pointer declarators finish_decl is about to emit */
void
sizedecl(void)
{
	unsigned short base = specbase();
	unsigned char i;

	for (i = 0; i < name_cnt; i++) {
		unsigned char st = names[i].star_count;

		if (st || (base && spec_isagg))
			vadd(names[i].name, st ? 2 : base, 0,
			    st > 1 ? 2 : st ? base : 0);
		if (flt_active && spec_flt && !st)
			vflt(names[i].name);
	}
}

/*
 * An array declarator: decl() streams the brackets, this collects
 * the verdict.  Multiplied counts, one bracket group for an
 * indexable element size, anything unpriceable drops the entry.
 */
char *arr_name;
unsigned char arr_stars;
unsigned short arr_base;
unsigned short arr_cnt;
unsigned char arr_nbrk;
unsigned char arr_bad;

void
arrstart(char *name, unsigned char stars)
{
	arr_name = name;
	arr_stars = stars;
	arr_base = specbase();
	arr_cnt = 0;
	arr_nbrk = 0;
	arr_bad = 0;
}

void
arrtok(struct token *t)
{
	if (!arr_name)
		return;
	if (token_props[t->type] & TF_NUM) {
		unsigned short v = (unsigned short)t->v.numeric;

		arr_cnt = arr_cnt ? arr_cnt * v : v;
	} else if (t->type == RBRACK)
		arr_nbrk++;
	else if (t->type != LBRACK)
		arr_bad = 1;	/* an expression: not priced */
}

void
arrdone(void)
{
	unsigned short el;

	if (arr_name && !arr_bad && arr_cnt) {
		el = arr_stars ? 2 : arr_base;
		if (el)
			vadd(arr_name, el * arr_cnt,
			    arr_nbrk == 1 ? el : 0, 0);
	}
	arr_name = 0;
}

/*
 * Member pricing, fed a token at a time from aggrpass.  A small
 * frame per nested body; the same declarator walk as everywhere,
 * shrunk to what members can be.
 */
struct mframe {
	char *tag;
	unsigned short off;
	unsigned short base;
	unsigned char isunion;
	unsigned char pd;
	unsigned char inbrk;
	unsigned char bad;
	unsigned char arr;
	unsigned char ptr;
	unsigned char nbrk;
	unsigned char name;	/* the declarator's name has been seen */
	unsigned char fn;	/* inside the function's parameter list */
	unsigned char flt;
	unsigned char isbit;	/* this member carries a : width */
	unsigned char bitw;	/* its width */
	unsigned char bitseen;	/* the width token has been read */
	unsigned char bitacc;	/* bits used in the open 16-bit window */
	unsigned char bitopen;	/* a bitfield window is open */
	char *mname;
};
#define MAXMFR 4
struct mframe mfr[MAXMFR];
unsigned char mfeed;	/* aggrpass feeds the pricer */
struct mframe *mtop = mfr;
unsigned char msawtag;
char *mtag;
unsigned char mkind;

void
mmember(struct mframe *m)
{
	unsigned short sz;

	if (m->isbit && !m->isunion) {
		if (!m->bitseen || m->bitw > 15 || !m->base)
			m->bad = 1;
		else if (m->bitw == 0) {
			if (m->bitacc) {
				m->off += (m->bitacc + 7) >> 3;
				m->bitacc = 0;
			}
			m->bitopen = 0;
		} else {
			if (m->bitacc + m->bitw > 16) {
				m->off += (m->bitacc + 7) >> 3;
				m->bitacc = 0;
			}
			m->bitacc += m->bitw;
			m->bitopen = 1;
		}
	} else {
		sz = m->ptr ? 2 : m->base;
		if (m->arr)
			sz *= m->arr;
		if (!sz)
			m->bad = 1;
		else if (m->isunion) {
			if (sz > m->off)
				m->off = sz;
		} else {
			if (m->bitopen) {
				m->off += (m->bitacc + 7) >> 3;
				m->bitacc = 0;
				m->bitopen = 0;
			}
			m->off += sz;
		}
	}
	if (flt_active && m->mname && m->flt && !m->ptr && !m->nbrk)
		fmadd(m->mname);
	memset((char *)&m->arr, 0, 9);
}

void
mpush(char *tag, unsigned char isu)
{
	struct mframe *m;

	if (mtop >= mfr + MAXMFR) {
		mfr[MAXMFR - 1].bad = 1;
		return;
	}
	m = mtop++;
	memset((char *)m, 0, sizeof(*m));
	m->tag = tag;
	m->isunion = isu;
}

void
mpop(void)
{
	struct mframe *m = --mtop;
	unsigned short sz = m->off;

	/* an anonymous body has no tag to register under, which is why
	 * mpush takes a null one; the size is still the enclosing
	 * member's, and mpop below hands it up */
	if (!m->isunion && m->bitopen)
		sz += (m->bitacc + 7) >> 3;
	if (!m->bad && m->tag)
		stadd(m->tag, sz);
	if (mtop > mfr) {
		/* "} name;" continues as the enclosing member */
		if (m->bad)
			mtop[-1].bad = 1;
		mtop[-1].base = sz;
	}
}

void
mtok(struct token *t)
{
	struct mframe *m;

	if ((token_props[t->type] & TF_LINE))
		return;
	if (msawtag) {
		msawtag = 0;
		if (t->type == SYM) {
			mtag = t->v.name;
			return;
		}
		mtag = 0;
		/* anonymous body: the kind survives to the BEGIN */
	}
	if (token_props[t->type] & TF_AGG) {
		msawtag = 1;
		mkind = (t->type == UNION) ? 2 : 1;
		return;
	}
	if (mtop == mfr)
		return;
	m = mtop - 1;
	if (mkind && t->type == BEGIN) {
		mpush(mtag, mkind == 2);
		mtag = 0;
		mkind = 0;
		return;
	}
	if (mtag) {
		/* "struct x" by reference; a pointer member never
		 * needs the base, mmember flags the ones that do */
		m->base = stfind(mtag);
		m->flt = 0;
		mtag = 0;
		mkind = 0;
	}
	if (m->inbrk) {
		if (token_props[t->type] & TF_NUM)
			m->arr = m->arr ? m->arr *
			    (unsigned short)t->v.numeric
			    : (unsigned short)t->v.numeric;
		else if (t->type == RBRACK) {
			if (!m->arr)
				m->bad = 1;
			m->nbrk++;
			m->inbrk = 0;
		} else
			m->bad = 1;
		return;
	}
	if (m->isbit && !m->bitseen) {
		if (t->type == NUMBER || t->type == INUMBER) {
			if (t->v.numeric >= 0 && t->v.numeric <= 15)
				m->bitw = (unsigned char)t->v.numeric;
			else
				m->bad = 1;
		} else
			m->bad = 1;
		m->bitseen = 1;
		return;
	}
	switch (t->type) {
	case COLON:
		if (m->fn || m->pd || m->inbrk)
			m->bad = 1;
		else {
			m->isbit = 1;
			m->bitw = 0;
			m->bitseen = 0;
		}
		break;
	case STAR:	if (!m->fn) m->ptr++; break;
	case LPAR:
		/* A '(' once the name is out is the function's parameter
		 * list; a '(' before the name is the parenthesised
		 * declarator of "unsigned (*slist[8])()" - an array of
		 * function pointers, which proc.h keeps its signal
		 * dispositions in - and the '*' and '[]' inside it are
		 * the member's own, not parameter noise. */
		if (m->name && !m->pd)
			m->fn = 1;
		else
			m->pd++;
		break;
	case RPAR:	if (m->pd) m->pd--; break;
	case LBRACK:	if (!m->fn) m->inbrk = 1; break;
	case SYM:	if (!m->fn) {
				m->mname = t->v.name;
				m->name = 1;
			}
			break;
	case COMMA:	if (!m->fn && !m->pd) mmember(m); break;
	case SEMI:	mmember(m);
			m->base = 0;
			m->name = 0;
			m->fn = 0;
			break;
	case BEGIN:	mpush(0, 0); break;	/* anonymous body */
	case END:	mpop(); break;
	default:
		if (m->fn)
			break;
		if (t->type == FLOAT || t->type == DOUBLE) {
			m->flt = 1;
			m->base = 4;
		} else if (szkw(t->type)) {
			m->flt = 0;
			m->base = kwsz(t->type, m->base);
		}
		break;
	}
}

/*
 * sizeof, answered from the registries.  On entry the SIZEOF_KW has
 * been pulled; the walk consumes the operand.  What folds becomes
 * an INUMBER - typed int like the construct it replaces, not by
 * magnitude - and what does not is replayed for pass1 through a
 * small queue ahead of the source.
 */
/*
 * File-scope declarations, watched off kout's stream.  One flat
 * walk: specs, stars, a name, brackets, an initializer to skip.
 * Function declarators drop the name (nothing may sizeof one);
 * a struct body does not pass this way at all - norm_run routes
 * it through aggrpass - so a tag reference resolves through the
 * registry by the time the following declarators arrive.
 */
#define KS_SPECS	0
#define KS_DECL		1
#define KS_BRK		2
#define KS_INIT		3
unsigned char ks_st;
unsigned short ks_base;
unsigned char ks_stars;
char *ks_name;
unsigned short ks_cnt;
unsigned char ks_nbrk;
unsigned char ks_bad;
unsigned char ks_pd;
unsigned char ks_id;
unsigned char ks_awtag;
unsigned char ks_isagg;
unsigned char ks_flt;
char *ks_tag;		/* aggregate head, for norm_run */
unsigned char ks_kind;

void
ksdone(void)
{
	unsigned short el;

	if (ks_name && !ks_bad) {
		if (ks_cnt) {
			el = ks_stars ? 2 : ks_base;
			if (el)
				vadd(ks_name, el * ks_cnt,
				    ks_nbrk == 1 ? el : 0, 0);
		} else if (ks_stars)
			vadd(ks_name, 2, 0,
			    ks_stars > 1 ? 2 : ks_base);
		else if (ks_base && ks_isagg)
			vadd(ks_name, ks_base, 0, 0);
	}
	if (flt_active && ks_name && ks_flt && !ks_stars && !ks_nbrk && !ks_isagg)
		vflt(ks_name);
	ks_name = 0;
	ks_stars = 0;
	ks_cnt = 0;
	ks_nbrk = 0;
	ks_bad = 0;
	/* the base type survives a comma: "float a, b;" */
}

/*
 * Function parameter types, scanned from the ANSI header the walker
 * emits (K&R heads are converted to it first).  Only names matter: a
 * float scalar parameter is flagged, and every named parameter enters
 * the body's scope so it shadows an outer float.  Nested parentheses
 * (function pointers) and array brackets are skipped.
 */
unsigned char fp_in, fp_flt, fp_star, fp_arr;
char *fp_name;

void
fp_reset(void)
{
	fp_flt = fp_star = fp_arr = 0;
	fp_name = 0;
}

void
fp_end(void)
{
	if (fp_name && fp_flt && !fp_star && !fp_arr)
		flt_padd(fp_name);
	fp_reset();
}

void
fp_tok(struct token *t)
{
	if (!fp_in)
		return;
	switch (t->type) {
	case FLOAT:
	case DOUBLE:	fp_flt = 1; break;
	case STAR:
	case TIMES:	fp_star++; break;
	case LBRACK:	fp_arr = 1; break;
	case SYM:	if (!fp_name)
				fp_name = t->v.name;
			break;
	case COMMA:	fp_end(); break;
	case RPAR:	fp_end(); fp_in = 0; break;
	}
}

/*
 * The declaration state the driver resets and the file-scope aggregate
 * begin/end it asks about, kept here so norm.c does not name the moved
 * statics.
 */
void
normdecl_reset(void)
{
	tarr_init(&spec_a, 8);
	tarr_init(&dini_a, 8);
	name_cnt = 0;
	assign_cnt = 0;
	cur_stars = 0;
	mtop = mfr;
	mfeed = 0;
	msawtag = 0;
	mtag = 0;
	arr_name = 0;
	ks_st = 0;
	ks_base = 0;
	ks_stars = 0;
	ks_name = 0;
	ks_cnt = 0;
	ks_nbrk = 0;
	ks_bad = 0;
	ks_pd = 0;
	ks_awtag = 0;
	ks_tag = 0;
	ks_kind = 0;
	ks_flt = 0;
	ks_isagg = 0;
	fp_in = 0;
	fp_reset();
}

void aggrpass(void);

int
normdecl_begin(struct token *t)
{
	if (!inagg)
		return 0;
	inagg = 0;
	if (ks_kind) {
		if (ks_awtag) {
			ks_awtag = 0;
			ks_tag = 0;
		}
		mpush(ks_tag, ks_kind == 2);
		mfeed = 1;
		ks_kind = 0;
	}
	out(t);
	aggrpass();
	return 1;
}

void
nd_scan_reset(void)
{
	ks_st = KS_SPECS;
	ks_flt = 0;
	ks_name = 0;
}
