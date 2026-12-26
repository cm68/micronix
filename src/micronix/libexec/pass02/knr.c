/*
 * K&R function normalization, split from norm.c: the file-scope
 * engagement that turns
 *
 *	int foo(a, b)		int foo(int a, char *b)
 *	int a;		->	{
 *	char *b;
 *	{
 *
 * and, through kout, is the one place file-scope tokens leave the
 * walker.  norm.c calls knr() and knrinit(); everything the header
 * buffering needs lives here.
 */
#include "sys.h"
#include "cpp.h"
#include "lexeme.h"
#include "flt.h"
#include "flt.h"

/*
 * K&R function normalization (from filtknr) - file scope only.
 *
 *	int foo(a, b)		int foo(int a, char *b)
 *	int a;		->	{
 *	char *b;
 *	{
 *
 * The header is buffered from its first type token (or bare name -
 * implicit int) through the { or ; that ends it, then re-emitted in
 * ANSI form.  Anything that stops looking like a K&R definition
 * flushes what was buffered and steps aside.
 */
#define PARAM_MAX 16
struct kparm {
	char *name;
	struct token *type;
	char type_len;
	char stars;
	struct token *post;	/* fn-ptr declarator tail: `)(int)` */
	char post_len;
};
static struct kparm kparms[PARAM_MAX];
static unsigned char kp_cnt;

static struct tokarray rtype_a;
static struct tokarray ptype_a;
static struct tokarray tail_a;
static struct tokarray ptail_a;
static unsigned char kp_stars;
static unsigned char kp_adim;	/* [] groups seen on the declarator in hand */
static unsigned char kp_pdepth;
static unsigned char kp_preopen;
static char *cur_pname;
static struct token fname;
static struct token save_lp;
static struct token kcur;
static struct token ktok;

static void ktokout(void);
static void kfnameout(void);
static void kout_rtype(void);
static void krst_rtype(void);
static void krst_ptype(void);
static void krst_ptail(void);
static void ksavecur(void);

/* mid declarator-list at file scope: later declarators share the
 * first one's base type - no implicit int for them */
unsigned char dlist;

/* file-scope emission: track aggregate heads so a following { is
 * recognized as a struct body, not a statement block */
void
kout(struct token *t)
{
	if ((token_props[t->type] & TF_AGG) || t->type == ENUM)
		inagg = 1;
	else if (t->type != SYM && t->type != BEGIN)
		inagg = 0;
	kscan(t);
	out(t);
}

static void
ktokout(void)
{
	kout(&ktok);
}

static void
koutarr(struct tokarray *a)
{
	int i;

	for (i = 0; i < a->count; i++)
		kout(&a->buf[i]);
}

/* synthesized header tokens go through the same tracking - a TIMES
 * or RPAR must clear a struct head just like a real one, or the
 * body { of a struct-param function reads as a struct body */
static void
kouta(unsigned char type, struct token *ref)
{

	ktok.type = type;
	ktok.v.numeric = 0;
	ktok.lineno = ref->lineno;
	ktok.filename = ref->filename;
	ktokout();
}

static void
koutt(unsigned char type)
{

	toksynth(&ktok, type);
	ktokout();
}

static struct kparm *
find_kparm(char *name)
{
	register struct kparm *pp = kparms;
	unsigned char n = kp_cnt + 1;

	while (--n) {
		if (pp->name == name)
			return pp;
		pp++;
	}
	return 0;
}

static void
save_ptype(char *name, unsigned char stars)
{
	register struct kparm *pp = find_kparm(name);

	if (pp && ptype_a.count > 0) {
		int n;

		n = ptype_a.count;
		pp->type = (struct token *)xalloc(n * sizeof(struct token));
		memcpy(pp->type, ptype_a.buf, n * sizeof(struct token));
		pp->type_len = ptype_a.count;
		pp->stars = stars;
		n = ptail_a.count;
		if (n > 0) {
			pp->post = (struct token *)xalloc(n * sizeof(struct token));
			memcpy(pp->post, ptail_a.buf, n * sizeof(struct token));
			pp->post_len = ptail_a.count;
		}
	}
	krst_ptail();
	/* base type stays buffered: char *a, *b; reuses it for b */
}

static void
emit_rettype(void)
{
	if (rtype_a.count == 0 && !dlist)
		kouta(INT, &fname);
	else
		kout_rtype();
}

static void
kpp0(void)
{
	cur_pname = 0;
	kp_stars = 0;
	kp_adim = 0;
	kp_pdepth = 0;
}

/* the merged ANSI-style declaration */
static void
emit_ansi(void)
{
	register struct kparm *pp;
	unsigned char n;
	unsigned char j;

	/* synthesize the implicit int: c0 requires a return type */
	emit_rettype();
	kfnameout();
	kouta(LPAR, &fname);

	pp = kparms;
	n = kp_cnt + 1;
	while (--n) {
		if (pp->type_len > 0) {
			j = pp->type_len;
			{
				struct token *s = pp->type;
				while (j--)
					kout(s++);
			}
		} else {
			/* K&R default: untyped params are int */
			kouta(INT, &fname);
		}
		for (j = pp->stars; j; j--)
			kouta(TIMES, &fname);
		ktok.type = SYM;
		ktok.v.name = pp->name;
		ktok.lineno = fname.lineno;
		ktok.filename = fname.filename;
		ktokout();
		for (j = 0; j < pp->post_len; j++)
			kout(&pp->post[j]);
		if (n != 1)
			kouta(COMMA, &fname);
		pp++;
	}

	kouta(RPAR, &fname);
	/* declarator tail: `)) (args)` of void (*signal(...))(args) */
	koutarr(&tail_a);
}

static void
kreset(void)
{
	register struct kparm *pp = kparms;
	unsigned char n = kp_cnt + 1;

	while (--n) {
		free(pp->type);
		pp->type = 0;
		free(pp->post);
		pp->post = 0;
		pp->post_len = 0;
		pp++;
	}
	krst_rtype();
	kp_cnt = 0;
	krst_ptype();
	tarr_reset(&tail_a);
	krst_ptail();
	kp_preopen = 0;
	kp_pdepth = 0;
}

/* knr() states */
#define K_RTYPE		0	/* buffering the return type */
#define K_NAME		1	/* saw a candidate function name */
#define K_PARAMS	2	/* inside the () name list */
#define K_PDECL		3	/* reading K&R parameter declarations */
#define K_PTYPE		4	/* buffering one parameter's type */
#define K_TAIL		5	/* declarator tail: `)) (args)` */

/*
 * Abort: this stopped looking like K&R.  Re-emit what was consumed
 * (with the implicit int - an abort happens only after `name (`,
 * always a function) and let the rest flow.  st is the state the
 * machine was in when it gave up.
 */
static void
abort_knr(unsigned char st)
{
	register struct kparm *pp;
	unsigned char n;
	unsigned char i;

	emit_rettype();
	kfnameout();
	kout(&save_lp);
	pp = kparms;
	n = kp_cnt + 1;
	while (--n) {
		toksynthnam(&ktok, SYM, pp->name);
		ktokout();
		if (n != 1 || st == K_PARAMS)
			koutt(COMMA);
		pp++;
	}
	if (st == K_PDECL || st == K_PTYPE || st == K_TAIL) {
		/* the ) was consumed on leaving K_PARAMS - put it back,
		 * then flush the tail and any partial K&R param decl */
		koutt(RPAR);
		koutarr(&tail_a);
		koutarr(&ptype_a);
		for (i = 0; i < kp_stars; i++)
			koutt(TIMES);
		if (cur_pname) {
			toksynthnam(&ktok, SYM, cur_pname);
			ktokout();
		}
		koutarr(&ptail_a);
		krst_ptype();
		krst_ptail();
		kpp0();
	}
	/* in K_PARAMS the ) is still upcoming and flows through */
	krst_rtype();
	tarr_reset(&tail_a);
	kp_preopen = 0;
	kp_cnt = 0;
}

/*
 * One file-scope engagement, entered on a type token or a bare SYM.
 * Everything through the end of the construct is consumed; on return
 * the next pull starts fresh.
 */
static void
kpush(struct tokarray *a)
{
	tarr_push(a, &kcur);
}

static void
krst_rtype(void)
{
	tarr_reset(&rtype_a);
}

static void
krst_ptype(void)
{
	tarr_reset(&ptype_a);
}

static void
krst_ptail(void)
{
	tarr_reset(&ptail_a);
}

static void
kcurout(void)
{
	kout(&kcur);
}

static void
kfnameout(void)
{
	kout(&fname);
}

static void
kpp_rtype(void)
{
	kpush(&rtype_a);
}

static void
kpp_tail(void)
{
	kpush(&tail_a);
}

static void
kpp_ptype(void)
{
	kpush(&ptype_a);
}

static void
kpp_ptail(void)
{
	kpush(&ptail_a);
}

static unsigned char
kcurpull(void)
{
	pull(&kcur);
	return kcur.type;
}

static void
kcurpushb(void)
{
	pushb(&kcur);
}

static void
kcur_emit(void)
{
	if (kcur.type == BEGIN)
		kcurpushb();
	else
		kcurout();
}

static void
kout_rtype(void)
{
	koutarr(&rtype_a);
}

static void
ksavecur(void)
{
	save_ptype(cur_pname, kp_stars);
}

static void knr2(struct token *t);

void
knr(struct token *t)
{
	flt_decl_guard = 1;
	knr2(t);
	flt_decl_guard = 0;
}

static void
knr2(struct token *t)
{
	register unsigned char st;
	register unsigned char ct;

	krst_rtype();
	kp_preopen = 0;
	if (t->type == SYM) {
		/* implicit-int definition: fseek(f, o, p) char *f; */
		tokcpy(&fname, t);
		st = K_NAME;
	} else {
		tarr_push(&rtype_a, t);
		st = K_RTYPE;
	}

	for (;;) {
		ct = kcurpull();
		if (ct == E_O_F) {
			if (st == K_RTYPE)
				kout_rtype();
			krst_rtype();
			return;
		}

		switch (st) {
		case K_RTYPE:
			/* `( *` of a parenthesized declarator buffers as
			 * part of the prefix */
			if (ct == LPAR) {
				kpp_rtype();
				kp_preopen++;
				continue;
			}
			if (is_type_tok(&kcur) || ct == STAR ||
			    ct == TIMES) {
				kpp_rtype();
				continue;
			}
			if (ct == SYM) {
				if (tag_pending(&rtype_a)) {
					kpp_rtype();
					continue;
				}
				tokcpy(&fname, &kcur);
				st = K_NAME;
				continue;
			}
			kout_rtype();
			krst_rtype();
			kp_preopen = 0;
			if (ct == BEGIN)
				kcurpushb();
			else
				kcurout();
			return;

		case K_NAME:
			if (ct == LPAR) {
				tokcpy(&save_lp, &kcur);
				st = K_PARAMS;
				kp_pdepth = 1;
				kp_cnt = 0;
				continue;
			}
			if (ct == COMMA)
				dlist = 1;
			else if (ct == SEMI)
				dlist = 0;
			kout_rtype();
			kfnameout();
			krst_rtype();
			kp_preopen = 0;
			kcur_emit();
			return;

		case K_PARAMS:
			if (ct == RPAR) {
				kp_pdepth--;
				if (kp_pdepth == 0)
					st = K_PDECL;
				continue;
			}
			if (ct == LPAR) {
				kp_pdepth++;
				continue;
			}
			if (ct != COMMA) {
				if (is_type_tok(&kcur)) {
					/* types in the list = ANSI: stream
					 * the rest through its ) verbatim,
					 * or the parameter names re-engage
					 * at file scope and a list comma
					 * leaves dlist set - which cost the
					 * next bare-SYM definition its
					 * implicit int */
					abort_knr(st);
					kcurout();
					while (kp_pdepth > 0) {
						ct = kcurpull();
						if (ct == E_O_F)
							return;
						if (ct == LPAR)
							kp_pdepth++;
						else if (ct == RPAR)
							kp_pdepth--;
						kcurout();
					}
					return;
				}
				if (ct == SYM) {
					if (kp_cnt >= PARAM_MAX) {
						gripe(ER_C_PC);
						continue;
					}
					{
						register struct kparm *pp;

						pp = &kparms[kp_cnt++];
						pp->name = kcur.v.name;
						pp->type = 0;
						pp->type_len = 0;
						pp->stars = 0;
						pp->post = 0;
						pp->post_len = 0;
					}
				}
			}
			continue;

		case K_TAIL:
			if (ct == RPAR && kp_preopen > 0) {
				kpp_tail();
				kp_preopen--;
				continue;
			}
			if (ct == LPAR) {
				kpp_tail();
				kp_preopen++;
				continue;
			}
			if (kp_preopen > 0) {
				kpp_tail();
				continue;
			}
			/* tail complete: reprocess as K_PDECL */
			st = K_PDECL;
			/* FALLTHROUGH */
		case K_PDECL:
			if (ct == BEGIN) {
				/* function body: the merged declaration,
				 * then the { dispatches as a block */
				emit_ansi();
				dlist = 0;
				kreset();
				kcurpushb();
				return;
			}
			if (ct == SEMI) {
				if (ptype_a.count == 0 && cur_pname == 0) {
					/* no K&R declarations: a prototype */
					emit_ansi();
					dlist = 0;
					kreset();
					kcurout();
					return;
				}
				if (cur_pname)
					ksavecur();
				cur_pname = 0;
				krst_ptype();
				kp_stars = 0;
				kp_adim = 0;
				continue;
			}
			if (ct == COMMA && ptype_a.count == 0 &&
			    cur_pname == 0) {
				/* declarator list: type f(), g(); */
				emit_ansi();
				dlist = 1;
				kreset();
				kcurout();
				return;
			}
			if (is_type_tok(&kcur)) {
				kpp_ptype();
				st = K_PTYPE;
				continue;
			}
			/*
			 * A declaration that is nothing but the name:
			 *
			 *	f(a) a; { }	f(a, b) int a; b; { }
			 *
			 * K&R implicit int, and the only thing missing was
			 * permission to see it - K_PTYPE already reads the
			 * name, the commas, the stars and the [] decay, and
			 * emit_ansi already spells a parameter with no type
			 * as int.  Falling through to abort_knr instead
			 * meant the whole rewrite was abandoned, and worse
			 * than abandoned in a mixed list: "f(a, b) int a;
			 * b;" had already folded int a into the rewrite
			 * when b aborted it, so what reached c0 was neither
			 * the K&R text nor the ANSI text but half of each.
			 *
			 * Only for a name from this function's own
			 * parameter list.  Any other SYM here is not a K&R
			 * parameter declaration and still belongs to
			 * abort_knr, which is what keeps the bail-out
			 * meaning something.
			 */
			if (ct == SYM && find_kparm(kcur.v.name)) {
				cur_pname = kcur.v.name;
				st = K_PTYPE;
				continue;
			}
			if (ct == RPAR && kp_preopen > 0) {
				kpp_tail();
				kp_preopen--;
				st = K_TAIL;
				continue;
			}
			abort_knr(st);
			kcur_emit();
			return;

		case K_PTYPE:
			/*
			 * Parenthesized declarator in a K&R param decl,
			 * void (*action)(int);: prefix into ptype_a, the
			 * SYM inside is the name, the rest into ptail_a.
			 */
			if (kp_pdepth > 0 || ptail_a.count > 0) {
				if (ct == LPAR) {
					if (cur_pname)
						kpp_ptail();
					else
						kpp_ptype();
					kp_pdepth++;
					continue;
				}
				if (ct == RPAR) {
					kpp_ptail();
					kp_pdepth--;
					continue;
				}
				if (kp_pdepth > 0) {
					if (!cur_pname && (ct == STAR ||
					    ct == TIMES)) {
						kpp_ptype();
						continue;
					}
					if (!cur_pname && ct == SYM) {
						cur_pname = kcur.v.name;
						continue;
					}
					kpp_ptail();
					continue;
				}
				/* depth 0 with a tail: fall through to
				 * the , / ; handling */
			}
			if (ct == LPAR && cur_pname == 0) {
				kpp_ptype();
				kp_pdepth = 1;
				continue;
			}
			if (is_type_tok(&kcur)) {
				kpp_ptype();
				continue;
			}
			if (ct == STAR || ct == TIMES) {
				kp_stars++;
				continue;
			}
			if (ct == SYM) {
				if (tag_pending(&ptype_a)) {
					kpp_ptype();
					continue;
				}
				cur_pname = kcur.v.name;
				continue;
			}
			if (ct == COMMA) {
				/* int a, b; - same type, next param */
				unsigned char had_tail = (ptail_a.count > 0);

				if (cur_pname)
					ksavecur();
				kpp0();
				if (had_tail) {
					/* fn-ptr `( *` prefix is
					 * per-declarator, no sharing */
					krst_ptype();
					kp_pdepth = 0;
				}
				continue;
			}
			if (ct == SEMI) {
				if (cur_pname)
					ksavecur();
				krst_ptype();
				krst_ptail();
				kpp0();
				st = K_PDECL;
				continue;
			}
			/*
			 * An array parameter IS a pointer - "int a[]" as a
			 * parameter means "int *a", and the bound, if one is
			 * written, means nothing.  So a [] group is one more
			 * star and the tokens inside it are dropped, which
			 * puts "main(ac, av) int ac; char *av[];" - how every
			 * program of that vintage spells argv - into exactly
			 * the ANSI form c0 already compiles.
			 *
			 * Without this the [ matched nothing here and fell
			 * into abort_knr below: the normalizer gave up, put
			 * the original K&R text back, and ANSI-only c0 met
			 * "int foo(a) int a[];" and answered "fn array" -
			 * an honest complaint about a shape it should never
			 * have been shown.
			 *
			 * Only the FIRST group decays.  "char a[][10]" is
			 * "char (*a)[10]", which is neither a star nor a
			 * suffix, and emit_ansi can spell neither - so that
			 * one has to go back to abort_knr rather than
			 * quietly become char **a.
			 *
			 * Which means the group cannot be thrown away until
			 * the token AFTER it has been seen.  It is buffered
			 * in ptail_a - guaranteed empty here, a fn-ptr tail
			 * and an array suffix cannot both be in hand - and
			 * only then turned into a star.  If a second [
			 * follows, ptail_a still holds the first group
			 * verbatim, abort_knr flushes it where it belongs,
			 * and the text that goes to c0 is the text that came
			 * in.  Decaying first and discovering the second
			 * dimension afterwards would have handed c0
			 * "char *a[10]" - a shape it compiles WITHOUT
			 * complaint, and the wrong one.
			 */
			if (ct == LBRACK && cur_pname &&
			    kp_pdepth == 0 && ptail_a.count == 0 &&
			    kp_adim == 0) {
				unsigned char depth = 1;

				kpp_ptail();
				while (depth > 0) {
					ct = kcurpull();
					if (ct == E_O_F)
						return;
					if (ct == LBRACK)
						depth++;
					else if (ct == RBRACK)
						depth--;
					kpp_ptail();
				}
				kp_adim++;
				ct = kcurpull();
				if (ct == E_O_F)
					return;
				if (ct == LBRACK) {
					abort_knr(st);
					kcurout();
					return;
				}
				/* a plain [] after all: it is one star */
				krst_ptail();
				kp_stars++;
				kcurpushb();
				continue;
			}
			abort_knr(st);
			kcur_emit();
			return;
		}
	}
}

void
knrinit(void)
{
	tarr_init(&rtype_a, 8);
	tarr_init(&ptype_a, 8);
	tarr_init(&tail_a, 8);
	tarr_init(&ptail_a, 8);
	kp_cnt = 0;
	kpp0();
	kp_preopen = 0;
	dlist = 0;
}
