/*
 * The source layer, split from norm.c: lexer -> enum lowering ->
 * typedef dissolution.  What the walker pulls through srcget() is
 * already free of ENUM, TYPEDEF, and every typedef name.  The
 * walker above it lives in norm.c; srcget and tdinit are the whole
 * interface.
 */
#include "sys.h"
#include "cpp.h"
#include "lexeme.h"
#include "flt.h"

/* cpp.c: the lexer the enum layer draws from */
extern void lex_get(struct token *);

/*
 * The source layer: lexer -> enum lowering -> typedef dissolution.
 * What the walker pulls is already free of ENUM, TYPEDEF, and every
 * typedef name.
 */

/*
 * Enum lowering (from filtenum).  Enum constants are glorified
 * #defines: each goes into the macro table as its value, the type
 * itself is rewritten to unsigned char, and a bare declaration
 * vanishes.  Constant names are global for the rest of the file,
 * exactly like #define.
 */
static struct token eqbuf[2];	/* CHAR + the lookahead, at most */
static struct token etok;

static void
elex(void)
{
	lex_get(&etok);
}
static char edef[32];
static struct token sinktok;
static struct token srctok;
static struct token peek;
static struct token capname;
static unsigned char eqn, eqr;

static long enum_expr(struct token *t);

/* t holds the current lookahead on entry and exit */
static long
enum_prim(struct token *t)
{
	long v;

	if (t->type == MINUS) {
		lex_get(t);
		return -enum_prim(t);
	}
	if (t->type == TWIDDLE) {
		lex_get(t);
		return ~enum_prim(t);
	}
	if (t->type == LPAR) {
		lex_get(t);
		v = enum_expr(t);
		if (t->type == RPAR)
			lex_get(t);
		else
			gripe(ER_C_EV);
		return v;
	}
	/* an enum constant is an int however the value was spelled */
	if (t->type == NUMBER || t->type == LNUMBER) {
		v = t->v.numeric;
		lex_get(t);
		return v;
	}
	gripe(ER_C_EV);
	if (t->type != END && t->type != E_O_F)
		lex_get(t);
	return zret();
}

static long
enum_term(struct token *t)
{
	long v = enum_prim(t);

	while (t->type == STAR || t->type == TIMES) {
		lex_get(t);
		v *= enum_prim(t);
	}
	return v;
}

static long
enum_expr(struct token *t)
{
	long v = enum_term(t);
	unsigned char op;

	while (t->type == PLUS || t->type == MINUS) {
		op = t->type;
		lex_get(t);
		if (op == PLUS)
			v += enum_term(t);
		else
			v -= enum_term(t);
	}
	return v;
}

static void
epull(register struct token *out)
{
	char *p;
	long val;

	if (eqr < eqn) {
		tokcpy(out, &eqbuf[eqr++]);
		if (eqr == eqn)
			eqr = eqn = 0;
		return;
	}

	elex();
	while (etok.type == ENUM) {
		elex();			/* consume 'enum' */
		if (etok.type == SYM)
			elex();		/* tag: documentation only */

		if (etok.type == BEGIN) {
			val = 0;
			elex();
			while (etok.type != END && etok.type != E_O_F) {
				if (etok.type != SYM) {
					gripe(ER_C_EV);
					elex();
					continue;
				}
				/* build "NAME=" while the name is live */
				p = edef;
				{
					char *n = etok.v.name;
					while (*n)
						*p++ = *n++;
				}
				*p++ = '=';
				elex();
				if (etok.type == ASSIGN) {
					elex();
					val = enum_expr(&etok);
				}
				fmtlong(p, val);
				addDefine(edef);
				val++;
				if (etok.type == COMMA)
					elex();
			}
			if (etok.type == END)
				elex();	/* consume '}' */
			else
				gripe(ER_C_EV);
		}

		/* etok is now the token after the enum construct */
		if (etok.type == SEMI) {
			/* bare "enum [tag] { ... };" - swallow entirely */
			elex();
			continue;
		}
		/* type reference: replace with 'unsigned char' */
		toksynth(out, UNSIGNED);
		toksynth(&eqbuf[eqn++], CHAR);
		tokcpy(&eqbuf[eqn++], &etok);
		return;
	}
	tokcpy(out, &etok);
}

/*
 * Typedef dissolution (from filttdef).  A typedef is a declarator
 * with a hole where the name sits; using the name composes the
 * use-site declarator into the hole.  See the phase-1a commit for
 * the full rules - the engine is unchanged, its output queue is now
 * the walker's token source.
 */
struct tdent {
	char *name;			/* interned */
	struct tdent *next;
	struct token *spec, *pre, *post;
	unsigned char nspec, npre, npost;
	unsigned char flat;		/* declarator has no hole - see expand */
};
static struct tdent *tdefs;
static char *tdfloat, *tddouble;	/* interned, for the marker */

/*
 * One set of split arrays per live expansion.  Depth grows only
 * through a typedef inside a declarator of another typedef's use,
 * and one more for the K&R parameter line a terminator can begin.
 * A typedef met after a comma at the same level is a sibling, not a
 * nested use, and expand() loops over it rather than recursing.
 */
#define MAXDEPTH 3
static struct tokarray pres[MAXDEPTH], posts[MAXDEPTH];
static unsigned char xdepth;
static struct tokarray tdspec;

/* the expansion output queue - the one buffer between the source
 * layer and the walker */
static struct pendbuf tdq;

static struct tdent *
tdfind(char *name)
{
	return (struct tdent *)findent(tdefs, name);
}

/* a sink is the queue (null) or a collection in progress */
static void
sink1(struct tokarray *sink, struct token *t)
{
	if (sink)
		tarr_push(sink, t);
	else
		pend_push(&tdq, t);
}

static void
sinkn(struct tokarray *sink, struct token *buf, int n)
{
	while (n--)
		sink1(sink, buf++);
}

/*
 * Pull the next token, letting line housekeeping flow straight out.
 */
static struct token tdbktok;
static unsigned char tdbkhv;

static void
tdpull(struct token *t)
{
	if (tdbkhv) {
		tdbkhv = 0;
		tokcpy(t, &tdbktok);
		return;
	}
	for (;;) {
		epull(t);
		if (!(token_props[t->type] & TF_LINE))
			return;
		pend_push(&tdq, t);
	}
}

static void expand(struct tdent *e, struct token *t,
    struct tokarray *sink);

/*
 * Split one (possibly abstract) declarator into pre / name / post,
 * expanding typedef names inside its groups.  The caller hands in
 * the first token; the terminator comes back in t.
 */
static void
splitdecl(struct token *t, struct tokarray *pre, struct token *name,
    struct tokarray *post)
{
	unsigned char pdepth = 0;

	tarr_reset(pre);
	tarr_reset(post);
	name->type = 0;

	while (t->type == STAR || t->type == TIMES || t->type == LPAR) {
		if (t->type == LPAR)
			pdepth++;
		tarr_push(pre, t);
		tdpull(t);
	}
	if (t->type == SYM) {
		if (!tdfind(t->v.name)) {
			tokcpy(name, t);
			tdpull(t);
		} else {
			/*
			 * A typedef name in the name position: the
			 * declarator's NAME shadowing the typedef, or a
			 * fresh K&R type line.  What follows tells them
			 * apart: a star or another name means type line.
			 */
			tdpull(&peek);
			if (peek.type == STAR || peek.type == TIMES ||
			    peek.type == SYM) {
				tokcpy(&tdbktok, &peek);
				tdbkhv = 1;
			} else {
				tokcpy(name, t);
				tokcpy(t, &peek);
			}
		}
	}
	for (;;) {
		if (t->type == RPAR && pdepth) {
			pdepth--;
			tarr_push(post, t);
			tdpull(t);
			continue;
		}
		if (t->type == LBRACK || t->type == LPAR) {
			unsigned char d = 0;
			struct tdent *e;

			for (;;) {
				if (t->type == LBRACK || t->type == LPAR) {
					d++;
				} else if (t->type == RBRACK ||
				    t->type == RPAR) {
					d--;
					sink1(post, t);
					tdpull(t);
					if (!d)
						break;
					continue;
				} else if (t->type == SYM &&
				    (e = tdfind(t->v.name)) != 0) {
					expand(e, t, post);
					if (t->type == RBRACK ||
					    t->type == RPAR) {
						d--;
						if (!d) {
							tdpull(t);
							break;
						}
					}
					tdpull(t);
					continue;
				}
				sink1(post, t);
				tdpull(t);
			}
			continue;
		}
		return;
	}
}

/*
 * Save a token array into the permanent arena.
 */
#ifdef DEBUG
long tdkeepB;		/* poolstats: bytes kept for entries */
int tdkeepN;
#endif

static struct token *
keep(struct tokarray *a, unsigned char *n)
{
	struct token *p;

	*n = a->count;
	if (!a->count)
		return 0;
	p = (struct token *)permalloc(a->count * sizeof(struct token));
#ifdef DEBUG
	tdkeepB += a->count * sizeof(struct token);
	tdkeepN++;
#endif
	memcpy(p, a->buf, a->count * sizeof(struct token));
	return p;
}

/*
 * A typedef name met in the stream: emit the specs once, then wrap
 * declarators until the list ends.  On return the terminator has
 * been sunk and t holds it.
 */
static void
expand(struct tdent *e, struct token *t, struct tokarray *sink)
{
	struct token name;
	struct tokarray *pre, *post;
	unsigned char have = 0;

	if (xdepth >= MAXDEPTH) {
		error("typedefs nested too deep");
		return;
	}
	pre = &pres[xdepth];
	post = &posts[xdepth];
	xdepth++;

emit:
	sinkn(sink, e->spec, e->nspec);
	for (;;) {
		if (!have)
			tdpull(t);
		have = 0;
		splitdecl(t, pre, &name, post);
		{
			unsigned char parens = pre->count && e->npost;

			sinkn(sink, e->pre, e->npre);
			if (parens) {
				toksynth(&sinktok, LPAR);
				sink1(sink, &sinktok);
			}
			sinkn(sink, pre->buf, pre->count);
			if (name.type)
				sink1(sink, &name);
			sinkn(sink, post->buf, post->count);
			if (parens) {
				toksynth(&sinktok, RPAR);
				sink1(sink, &sinktok);
			}
			sinkn(sink, e->post, e->npost);
		}
		if (t->type == ASSIGN) {
			sink1(sink, t);
			/*
			 * An initialiser is not ours to read.  With no
			 * hole in the declarator there is nothing left
			 * to emit for the declarators that follow, so
			 * the rest of the declaration can go back to
			 * the stream - and the initializer drain loop, which would pull
			 * the whole brace initialiser through the queue
			 * only to find a comma this loop no longer
			 * cares about, never runs.  "cell fldtab
			 * [MAXFLD] = { ... }" is that case, and it is
			 * what overflows pass0.  Only when the output
			 * is the queue: a sink is a collection this
			 * call is already holding.
			 */
			if (e->flat && !sink) {
				xdepth--;
				return;
			}
			{
				unsigned char d = 0;
				struct tdent *e;

				for (;;) {
					tdpull(t);
					if (t->type == SYM &&
					    (e = tdfind(t->v.name)) != 0) {
						expand(e, t, sink);
						if (t->type == SEMI ||
						    (t->type == COMMA && !d))
							break;
						if (t->type == RPAR ||
						    t->type == RBRACK) {
							if (!d)
								break;
							d--;
						}
						continue;
					}
					if (t->type == LPAR ||
					    t->type == LBRACK ||
					    t->type == BEGIN) {
						d++;
					} else if (t->type == RPAR ||
					    t->type == RBRACK ||
					    t->type == END) {
						if (!d) {
							sink1(sink, t);
							break;
						}
						d--;
					} else if (t->type == SEMI ||
					    (t->type == COMMA && !d)) {
						sink1(sink, t);
						break;
					}
					sink1(sink, t);
				}
			}
			if (t->type != COMMA)
				break;
		}
		if (t->type != COMMA) {
			/* the terminator can itself be a typedef name:
			 * a K&R parameter line begins with one */
			if (t->type == SYM) {
				struct tdent *e3 = tdfind(t->v.name);

				if (e3) {
					expand(e3, t, sink);
					break;
				}
			}
			sink1(sink, t);
			break;
		}
		/* past the comma: ours, or somebody else's? */
		sink1(sink, t);
		tdpull(t);
		if (t->type == STAR || t->type == TIMES ||
		    t->type == LPAR) {
			have = 1;
			continue;
		}
		if (t->type == SYM) {
			struct tdent *e2 = tdfind(t->v.name);

			if (!e2) {
				have = 1;
				continue;
			}
			/*
			 * Another typedef's declarators at the same
			 * level, not a nested use: "UINT8 a, UINT16 b"
			 * is one declaration, and a typedef name is only
			 * syntax that expands away here.  Switch the
			 * active entry and go back for its spec instead
			 * of recursing, so a prototype's parameter list
			 * can name as many typedef'd types as it has
			 * room for - and so the second spec is one jump,
			 * not a second copy of the expansion.
			 */
			e = e2;
			goto emit;
		}
		/* a type keyword or anything else: not our list */
		sink1(sink, t);
		break;
	}
	xdepth--;
}

/*
 * The whole typedef declaration, "typedef" already consumed.
 * Nothing goes downstream except a struct body, which is streamed
 * one member token per srcget call to keep the queue small.
 */
static unsigned char tdbody;	/* mid-body: tdcur is live */
static unsigned char tdfin;	/* body closed: resume the specs */
static unsigned char tddepth;
static struct token tdcur;

static void
tdpullcur(void)
{
	tdpull(&tdcur);
}
static unsigned char aftertag;

static void capture2(struct token *t);

/*
 * Is this typedef's base spec a long?  Only `typedef long float;` (and
 * the same for double) is the float.h switch; an ordinary program may
 * also write `typedef struct ... float;` or `typedef struct ... double;`
 * and keep using the words as ordinary identifiers.  The marker makes
 * the type a 32-bit long, so it is only valid when the underlying spec
 * actually named long.
 */
static void
capture2(struct token *t)
{
	struct tdent *e;

	/*
	 * specs: a struct/union head, keywords, or an earlier typedef.
	 * struct/union first - the generic arm would eat the keyword
	 * and leave the tag looking like a name.
	 */
	for (;;) {
		if (token_props[t->type] & TF_AGG) {
			tarr_push(&tdspec, t);
			tdpull(t);
			if (t->type != SYM) {
				error("typedef of unnamed struct needs a tag");
				return;
			}
			tarr_push(&tdspec, t);
			tdpull(t);
			if (t->type == BEGIN) {
				/* the body is a real declaration of the
				 * tag, streamed downstream once */
				pend_buf(&tdq, tdspec.buf, tdspec.count);
				pend_push(&tdq, t);
				tdpull(t);
				tokcpy(&tdcur, t);
				tddepth = 1;
				tdbody = 1;
				return;
			}
			continue;
		}
		if (token_props[t->type] & TF_TYPE) {
			tarr_push(&tdspec, t);
			tdpull(t);
			continue;
		}
		if (t->type == SYM && tdfind(t->v.name) != 0) {
			/* a typedef of a typedef: loud, not silent */
			error("typedef of a typedef");
			while (t->type != SEMI && t->type != E_O_F)
				tdpull(t);
			return;
		}
		break;
	}

	/* declarators: each one becomes an entry */
	for (;;) {
		splitdecl(t, &pres[0], &capname, &posts[0]);
		if (!capname.type) {
			error("typedef with no name");
			return;
		}
		e = (struct tdent *)permalloc(sizeof(*e));
		e->name = capname.v.name;
		if ((capname.v.name == tdfloat || capname.v.name == tddouble) &&
		    tokhas(&tdspec, LONG)) {
			/*
			 * "typedef long float;" is the switch.  The
			 * underlying type is the representation and is
			 * replaced by a marker the walker can see; the
			 * emitter spells it LONG again.
			 */
			struct token *m =
			    (struct token *)permalloc(sizeof(*m));

			m->type = capname.v.name == tdfloat ? FLOAT : DOUBLE;
			m->v.numeric = 0;
			m->lineno = capname.lineno;
			m->filename = capname.filename;
			e->spec = m;
			e->nspec = 1;
			flt_active = 1;
		} else
			e->spec = keep(&tdspec, &e->nspec);
		e->pre = keep(&pres[0], &e->npre);
		e->post = keep(&posts[0], &e->npost);
		/*
		 * A declarator with no hole needs no composing: the use
		 * site's own tokens are already what came out, so the
		 * spec can simply stand in for the name.  Decided here,
		 * once, rather than re-derived at every use.
		 */
		e->flat = !e->npre && !e->npost;
		e->next = tdefs;
		tdefs = e;

		if (t->type == COMMA) {
			tdpull(t);
			continue;
		}
		if (t->type != SEMI)
			error("junk in typedef");
		return;
	}
}

void
srcget(struct token *out)
{
	struct tdent *e;

	for (;;) {
		if (tdbody && !pend_has(&tdq)) {
			/* one member token per call, expansions in
			 * small bursts */
			struct tdent *m;

			for (;;) {
				if (tdcur.type == BEGIN)
					tddepth++;
				else if (tdcur.type == END) {
					if (--tddepth == 0) {
						pend_push(&tdq, &tdcur);
						tdpullcur();
						pend_tok(&tdq, SEMI);
						tdbody = 0;
						tdfin = 1;
						break;
					}
				} else if (tdcur.type == SYM &&
				    (m = tdfind(tdcur.v.name)) != 0) {
					expand(m, &tdcur, 0);
					/*
					 * expand() sinks the declaration's
					 * terminator and leaves tdcur on it.
					 * The body loop would emit it a second
					 * time - the stray ';' an anonymous
					 * struct array grew after a typedef'd
					 * member.  Step past it.  The
					 * initializer fast path returns on
					 * ASSIGN instead, and the rest of that
					 * declaration must still stream.
					 */
					if (tdcur.type == SEMI)
						tdpullcur();
					continue;
				}
				pend_push(&tdq, &tdcur);
				tdpullcur();
				break;
			}
		}
		if (tdfin && !pend_has(&tdq)) {
			/* the body has drained; the declarators follow,
			 * starting with the token already in hand */
			tdfin = 0;
			tokcpy(&srctok, &tdcur);
			capture2(&srctok);
			continue;
		}
		if (pend_has(&tdq)) {
			pend_pop(&tdq, out);
			return;
		}
		epull(&srctok);
		if (srctok.type == E_O_F) {
			tokcpy(out, &srctok);
			return;
		}

		if (srctok.type == TYPEDEF) {
			tarr_reset(&tdspec);
			tdpull(&srctok);
			capture2(&srctok);
			continue;	/* nothing but the queue */
		}

		if (srctok.type == SYM && !aftertag &&
		    (e = tdfind(srctok.v.name)) != 0) {
			expand(e, &srctok, 0);
			continue;
		}

		/*
		 * A tag position is a different namespace: "struct
		 * Expr" must not have its tag expanded even though
		 * Expr is also a typedef name.  Member access likewise.
		 */
		aftertag = (srctok.type == STRUCT || srctok.type == UNION ||
		    srctok.type == DOT || srctok.type == ARROW);

		tokcpy(out, &srctok);
		return;
	}
}

/*
 * Entry points
 */

void
tdinit(void)
{
	unsigned char i;

	tdfloat = intern("float");
	tddouble = intern("double");
	eqn = eqr = 0;
	pend_init(&tdq, 16);
	tarr_init(&tdspec, 8);
	for (i = 0; i < MAXDEPTH; i++) {
		tarr_init(&pres[i], 8);
		tarr_init(&posts[i], 8);
	}
	tdefs = 0;
	xdepth = 0;
	tdbkhv = 0;
	tdbody = 0;
	tdfin = 0;
	aftertag = 0;
}
