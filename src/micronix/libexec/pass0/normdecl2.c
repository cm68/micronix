/*
 * normdecl2.c - the declaration scanner and parser.
 *
 * The second half of normdecl.c: after the declaration/aggregate
 * helpers have been built, this walks the specifier/declarator/initializer
 * grammar and calls them.  The shared tables are in normdecl.c and
 * declared here; the structs are in normdef.h.
 */
#include "sys.h"
#include "cpp.h"
#include "normdef.h"
#include "lexeme.h"
#include "flt.h"

/* norm.c: the token core */
void pull(struct token *);
void pushb(struct token *);
void out(struct token *);
void outt(unsigned char);
void outat(unsigned char, struct token *);
void outarr(struct tokarray *);
void outlab(char, int, char);
void outgoto(char, int, char);
void outtsemi(void);
extern unsigned char cfprio(unsigned char);

/* normdecl.c: the declaration/aggregate helpers and their tables */
extern struct tokarray spec_a;
extern struct tokarray dini_a;
extern struct dname names[];
extern unsigned char name_cnt;
extern unsigned char cur_stars;
extern unsigned char assign_cnt;
extern unsigned char mfeed;
extern unsigned char ks_st;
extern unsigned short ks_base;
extern unsigned char ks_stars;
extern unsigned short ks_cnt;
extern unsigned char ks_nbrk;
extern unsigned char ks_bad;
extern unsigned char ks_pd;
extern unsigned char ks_id;
extern unsigned char ks_awtag;
extern unsigned char ks_isagg;
extern unsigned char ks_flt;
extern unsigned char ks_kind;

extern char *arr_name;
extern unsigned char arr_stars;
extern unsigned short arr_base, arr_cnt;
extern unsigned char arr_nbrk, arr_bad;
extern unsigned char spec_isagg, spec_flt;
extern unsigned char mfeed, msawtag, mkind;
extern char *mtag;
extern unsigned char fp_in, fp_flt, fp_star, fp_arr;
extern char *fp_name;
extern char *ks_name, *ks_tag;
static struct token dcur;
static struct token atok;

static void
outdcur(void)
{
	out(&dcur);
}

static void
sreset(void)
{
	tarr_reset(&spec_a);
}

void
outspec(void)
{
	outarr(&spec_a);
}

static void
ksclear(void)
{
	ks_base = 0;
	ks_isagg = 0;
	ks_flt = 0;
}
int specs_static(void);
void emit_decl(void);
void emit_assigns(void);
void drop_assigns(void);
void save_init(char *name);
void save_name(char *name);
void sizedecl(void);
void arrstart(char *name, unsigned char stars);
void arrtok(struct token *t);
void arrdone(void);
void mpush(char *tag, unsigned char isu);
void mtok(struct token *t);
void ksdone(void);
void fp_reset(void);
void fp_tok(struct token *t);

void
kscan(struct token *t)
{
	register unsigned char ct;

	ct = t->type;
	if ((token_props[ct] & TF_LINE))
		return;
	if (fp_in)
		fp_tok(t);
	if (ks_awtag) {
		ks_awtag = 0;
		if (ct == SYM) {
			ks_tag = t->v.name;
			ks_base = stfind(ks_tag);
			ks_isagg = 1;
			ks_flt = 0;
			return;
		}
		/*
		 * An anonymous body, and it has no tag to be registered
		 * under.  This kept the last one seen, so
		 *
		 *	struct big { char x[100]; };
		 *	static struct { char y[6]; } anchor;
		 *
		 * priced the anonymous body and filed its size under
		 * "big" - and stadd pushes while stfind takes the first
		 * match, so the wrong answer shadowed the right one and
		 * sizeof(struct big) became 6.  mtok has always cleared
		 * its copy here; this one never did.
		 */
		ks_tag = 0;
	}
	if (token_props[ct] & TF_AGG) {
		ks_awtag = 1;
		ks_kind = (ct == UNION) ? 2 : 1;
		ksclear();
		if (ks_st == KS_INIT)
			return;
		ks_st = KS_SPECS;
		return;
	}
	if (ct == ENUM) {
		ks_kind = 0;
		ksclear();
		ks_bad = 1;
		return;
	}
	switch (ks_st) {
	case KS_SPECS:
		switch (ct) {
		case FLOAT:
		case DOUBLE:
			ks_flt = 1;
			ks_base = 4;
			return;
		case STAR:
			ks_stars++;
			ks_st = KS_DECL;
			return;
		case SYM:
			ks_name = t->v.name;
			ks_st = KS_DECL;
			return;
		case SEMI:
			ksclear();
			ks_bad = 0;
			return;
		default:
			if (szkw(ct))
				ks_base = kwsz(ct, ks_base);
			return;
		}
	case KS_DECL:
		switch (ct) {
		case STAR:	if (!ks_pd && !ks_name) ks_stars++;
				break;
		case SYM:	if (!ks_pd && !ks_name)
					ks_name = t->v.name;
				break;
		case LPAR:	if (!ks_pd && ks_name) {
					if (flt_active) {
						if (ks_flt && !ks_stars)
							vflt(ks_name);
						fp_in = 1;
						fp_reset();
					}
					ks_name = 0;	/* a function */
				}
				ks_pd++;
				break;
		case RPAR:	if (ks_pd) ks_pd--;
				/*
				 * The parenthesis that closes a
				 * parameter list ends the declarator,
				 * and its name went at the LPAR.  A
				 * function is not a thing sizeof may
				 * be asked about, so there is nothing
				 * to register - but the return type's
				 * stars and its size were still
				 * standing, and a definition's body
				 * never comes through this scanner
				 * (stmt takes it), so nothing cleared
				 * them either.  They landed on the
				 * next declaration:
				 *
				 *	char *f(char *p) { return p; }
				 *	static struct { short de_ino;
				 *			char de_name[14]; } de;
				 *
				 * filed de as a two-byte pointer, so
				 * sizeof de folded to 2 where pass1
				 * would have said 16.  login's
				 * ttyname read two bytes of a
				 * sixteen-byte /dev entry, matched
				 * no device, and answered NULL.
				 */
				if (!ks_pd && !ks_name) {
					ks_stars = 0;
					ks_cnt = 0;
					ks_nbrk = 0;
					ks_bad = 0;
					ksclear();
				}
				break;
		case LBRACK:	if (!ks_pd) ks_st = KS_BRK; break;
		case ASSIGN:	if (ks_pd) break;
				ksdone();
				ks_st = KS_INIT;
				ks_id = 0;
				break;
		case COMMA:	if (!ks_pd) ksdone(); break;
		case SEMI:	ksdone();
				ksclear();
				ks_st = KS_SPECS;
				break;
		}
		return;
	case KS_BRK:
		if (token_props[ct] & TF_NUM)
			ks_cnt = ks_cnt ? ks_cnt *
			    (unsigned short)t->v.numeric
			    : (unsigned short)t->v.numeric;
		else if (ct == RBRACK) {
			if (!ks_cnt)
				ks_bad = 1;
			ks_nbrk++;
			ks_st = KS_DECL;
		} else
			ks_bad = 1;
		return;
	case KS_INIT:
		switch (ct) {
		case BEGIN:
		case LPAR:
		case LBRACK:	ks_id++; break;
		case END:
		case RPAR:
		case RBRACK:	if (ks_id) ks_id--; break;
		case COMMA:	if (!ks_id) ks_st = KS_DECL; break;
		case SEMI:	if (!ks_id) {
					ksclear();
					ks_st = KS_SPECS;
				}
				break;
		}
		return;
	}
}

void sizedecl(void);

static void
emit_names(void)
{
	sizedecl();
	if (name_cnt > 0) {
		unsigned char keep = specs_static();

		emit_decl();
		if (keep)
			drop_assigns();
		else
			emit_assigns();
	}
}

void
finish_decl(void)
{
	emit_names();
	sreset();
	name_cnt = 0;
	cur_stars = 0;
}

/*
 * Stream a brace-balanced region verbatim: the body of a struct or
 * union defined mid-function or at file scope.  Members are not
 * declarations to split - a bitfield's colon would tear one apart.
 * The BEGIN has been emitted; consumes through the matching END.
 */
void
aggrpass(void)
{
	unsigned char d = 1;

	for (;;) {
		pull(&atok);
		if (atok.type == E_O_F)
			return;
		if (atok.type == BEGIN)
			d++;
		else if (atok.type == END && --d == 0) {
			if (mfeed) {
				mtok(&atok);
				mfeed = 0;
			}
			out(&atok);
			return;
		}
		if (mfeed)
			mtok(&atok);
		out(&atok);
	}
}

/*
 * Prime the member pricer from spec_a: the body about to stream is
 * the definition of this tag.  Enums have no members to price.
 */
void
aggprime(void)
{
	char *tag = 0;
	unsigned char isu = 0;
	unsigned char i;

	for (i = 0; i < spec_a.count; i++) {
		unsigned char c = spec_a.buf[i].type;

		if (c == ENUM)
			return;
		if (c == UNION)
			isu = 1;
		if ((token_props[c] & TF_AGG) &&
		    i + 1 < spec_a.count &&
		    spec_a.buf[i+1].type == SYM)
			tag = spec_a.buf[i+1].v.name;
	}
	mpush(tag, isu);
	mfeed = 1;
}

/* decl() states */
#define D_DECL	0	/* collecting specs, stars, names */
#define D_NAME	1	/* after a declarator name */
#define D_INIT	2	/* collecting a scalar initializer */
#define D_ARR	3	/* inside an array declarator's brackets */
#define D_ARRE	4	/* just past the closing bracket */
#define D_AINIT	5	/* an array's inline initializer */

/*
 * One declaration engagement, entered on a type token wherever the
 * old filtdecl would have left ST_NORMAL - a statement head or the
 * middle of an expression (a cast's type flows through the same
 * flush).  Returns 1 when the declaration consumed its semicolon
 * (the statement is over), 0 when it flushed mid-stream and the
 * caller should keep going.
 */
int decl2(struct token *t);

int
decl(struct token *t)
{
	unsigned char r;

	flt_decl_guard = 1;
	r = decl2(t);
	flt_decl_guard = 0;
	return r;
}

int
decl2(struct token *t)
{
	register unsigned char st = D_DECL;
	register unsigned char ct;
	unsigned char xtag;	/* struct/union/enum: next SYM is the tag */
	unsigned char pdepth = 0;	/* paren depth in initializers */
	unsigned char idepth = 0;	/* brace depth in an array initializer */
	unsigned char arrd = 0;	/* bracket depth in an array declarator */
	unsigned char i;

	sreset();
	name_cnt = 0;
	assign_cnt = 0;
	cur_stars = 0;
	xtag = (token_props[t->type] & TF_AGG) || t->type == ENUM;
	tarr_push(&spec_a, t);

	for (;;) {
		pull(&dcur);
		ct = dcur.type;
		if (ct == E_O_F) {
			outspec();
			sreset();
			return 1;
		}

		if (ct == BEGIN) {
			if (st == D_AINIT) {
				idepth++;
				outdcur();
				continue;
			}
			if (st == D_DECL || st == D_NAME) {
				/*
				 * Aggregate definition in declaration
				 * position: flush the specs and stream
				 * the body verbatim.
				 */
				unsigned char isagg = tokhas(&spec_a, STRUCT) ||
				    tokhas(&spec_a, UNION) ||
				    tokhas(&spec_a, ENUM);
				if (isagg)
					aggprime();
				outspec();
				outdcur();
				sreset();
				name_cnt = 0;
				cur_stars = 0;
				if (isagg)
					aggrpass();
				return 0;
			}
			/* D_INIT and the rest: straight out (mirrors the
			 * old intercept; a brace here is broken input) */
			outdcur();
			continue;
		}
		if (ct == END) {
			if (st == D_AINIT) {
				idepth--;
				outdcur();
				continue;
			}
			outdcur();
			continue;
		}

		switch (st) {
		case D_DECL:
			if (is_type_tok(&dcur)) {
				xtag = (ct == STRUCT ||
				    ct == UNION || ct == ENUM);
				tarr_push(&spec_a, &dcur);
				continue;
			}
			if (ct == STAR) {
				cur_stars++;
				xtag = 0;
				continue;
			}
			if (ct == SYM) {
				if (xtag) {
					tarr_push(&spec_a, &dcur);
					xtag = 0;
					continue;
				}
				save_name(dcur.v.name);
				st = D_NAME;
				continue;
			}
			/* not a declaration: flush specs, stars, token */
			outspec();
			for (i = 0; i < cur_stars; i++)
				outt(STAR);
			outdcur();
			sreset();
			cur_stars = 0;
			return 0;

		case D_NAME:
			if (ct == ASSIGN) {
				st = D_INIT;
				pdepth = 0;
				idepth = 0;
				tarr_reset(&dini_a);
				continue;
			}
			if (ct == COMMA) {
				st = D_DECL;
				continue;
			}
			if (ct == SEMI) {
				/* the declaration's own ; comes from
				 * emit_decl; the source's is dropped */
				finish_decl();
				return 1;
			}
			if (ct == STAR) {
				outdcur();
				continue;
			}
			if (ct == LPAR || ct == LBRACK) {
				/*
				 * Function or array declarator: emit
				 * type, stars, name, opener; a function's
				 * tail flows through unchanged, an
				 * array's dimension is streamed and the
				 * declaration continues after it.
				 */
				struct dname *np = &names[name_cnt - 1];
				struct token *ref = spec_a.count > 0 ?
				    &spec_a.buf[0] : &dcur;

				/*
				 * The declarators before this one are a
				 * declaration in their own right, and have to
				 * be emitted before it.
				 *
				 * They used to be dropped on the floor.  A
				 * function declarator emits its own name here
				 * and then leaves the walk - the rest of the
				 * line flows through unchanged, which is why
				 * the names AFTER it survived - and nothing
				 * emitted what had been collected in names[]
				 * ahead of it.  So
				 *
				 *	char *file, *s_getmsg(), msg[80];
				 *
				 * reached pass1 as if "file" had never been
				 * written, and its use eight lines later was
				 * reported as an unknown name being called.
				 * Declaring the function that returns a
				 * pointer in among the variables that will
				 * hold its result is an ordinary K&R habit -
				 * there is nowhere else to put it before
				 * prototypes - so old sources are full of it.
				 *
				 * name_cnt is dropped first so the function's
				 * own name is not emitted twice: it is the
				 * last one collected, and it is written out
				 * below with its parenthesis.
				 *
				 * Only for a function.  An array declarator
				 * stays inside the walk - "the type is kept"
				 * below - so the names before it are still
				 * pending and finish_decl emits them with the
				 * ones after, which is right and is left
				 * alone.
				 */
				name_cnt--;
				if (ct == LPAR && name_cnt > 0) {
					emit_names();
					name_cnt = 0;
				}

				outspec();
				for (i = np->star_count; i > 0; i--)
					outat(STAR, ref);
				outsym(np->name, ref);
				outdcur();
				if (ct == LPAR) {
					sreset();
					return 0;
				}
				/* the type is kept: declarators after
				 * the array still split */
				arrstart(np->name, np->star_count);
				arrd = 1;
				st = D_ARR;
				continue;
			}
			finish_decl();
			outdcur();
			return 0;

		case D_ARR:
			outdcur();
			arrtok(&dcur);
			if (ct == LBRACK)
				arrd++;
			else if (ct == RBRACK && --arrd == 0)
				st = D_ARRE;
			continue;

		case D_ARRE:
			if (ct == LBRACK) {
				outdcur();
				arrd = 1;
				st = D_ARR;
				continue;
			}
			if (ct == ASSIGN) {
				/*
				 * An array initializer stays inline: an
				 * aggregate cannot become an assignment,
				 * and its only legal homes want it
				 * inline anyway.
				 */
				arrdone();
				outdcur();
				pdepth = 0;
				idepth = 0;
				st = D_AINIT;
				continue;
			}
			if (ct == COMMA) {
				/* close this declaration, keep the type:
				 * char buf[12], *p  ->  two declarations */
				arrdone();
				outtsemi();
				st = D_DECL;
				continue;
			}
			if (ct == SEMI) {
				arrdone();
				outtsemi();
				finish_decl();
				return 1;
			}
			/* not a shape this splits: flush and step aside */
			arr_name = 0;
			outdcur();
			sreset();
			name_cnt = 0;
			return 0;

		case D_AINIT:
		case D_INIT:
			if (ct == LPAR)
				pdepth++;
			else if (ct == RPAR)
				pdepth--;
			if (pdepth == 0 && idepth == 0 &&
			    (ct == COMMA || ct == SEMI)) {
				if (st == D_AINIT)
					outtsemi();
				else
					save_init(names[name_cnt - 1].name);
				if (ct == SEMI) {
					finish_decl();
					return 1;
				}
				st = D_DECL;
				continue;
			}
			if (st == D_AINIT)
				outdcur();
			else
				tarr_push(&dini_a, &dcur);
			continue;
		}
	}
}
