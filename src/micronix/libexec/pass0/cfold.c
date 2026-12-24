/*
 * The registries and the constant folder, split from norm.c: the
 * walker's chokepoint (pull) decides when a fold may start and
 * calls dofold; everything the fold needs to parse, price, and
 * replay lives here.  parseConst rides the same climber for #if.
 */
#include "cpp.h"
#include "lexeme.h"

#define CFSV_MAX 40	/* SZQ_MAX >= CFSV_MAX + 1: a bail replays all.
			 * 21 held the three-field pack expression the
			 * rules table is made of - nineteen tokens - with
			 * a little to grow, and 16 before that silently
			 * unfolded all 455 of them.  The awk port's objmk
			 * is 37 tokens, longer than any expression the old
			 * limits were sized for; at 21 its left terms were
			 * replayed unfolded and only the rightmost folded,
			 * so a long global built by objmk came out two
			 * bytes of zero.  The folder saves consumed tokens
			 * in szq itself: pull only starts a fold once the
			 * queue has drained, so the slots are free. */

/* norm.c: the walker's replay queue, drained at the chokepoint */
extern struct token szq[];
extern unsigned char szqr, szqw;

/*
 * Sizes (stage 2 of the c0 migration): registries fed by the walks
 * this file already does, and sizeof answered on the spot.
 *
 * Aggregate layouts are packed and byte-aligned, arrays multiply,
 * unions take the max - pass1's typesize arithmetic, computed here
 * so a sizeof folds to a number before pass1 exists.  Anything the
 * registries cannot price goes downstream unfolded, where pass1
 * still answers it; the tree's .s output is byte-identical either
 * way, which is the gate this rides.
 *
 * By the time the walker sees a token, typedefs are dissolved: a
 * type is its keywords, a struct tag, or a name in the registry.
 */
struct streg {
	char *tag;			/* interned */
	struct streg *next;
	unsigned short size;
};
static struct streg *stags;

struct vreg {
	char *name;			/* interned */
	struct vreg *next;
	unsigned short total, elem, deref;
	unsigned char depth;
	unsigned char flt;
};
static struct vreg *vregs, *vfree;
unsigned char scopedep;

unsigned short
stfind(char *tag)
{
	struct streg *s = (struct streg *)findent(stags, tag);

	return s ? s->size : 0;
}

void
stadd(char *tag, unsigned short size)
{
	struct streg *s;

	s = (struct streg *)permalloc(sizeof(*s));
	s->tag = tag;
	s->size = size;
	s->next = stags;
	stags = s;
}

void
vadd(char *name, unsigned short total, unsigned short elem,
    unsigned short deref)
{
	struct vreg *v;

	if (vfree) {
		v = vfree;
		vfree = v->next;
	} else
		v = (struct vreg *)permalloc(sizeof(*v));
	v->name = name;
	v->total = total;
	v->elem = elem;
	v->deref = deref;
	v->depth = scopedep;
	v->flt = 0;
	v->next = vregs;
	vregs = v;
}

static struct vreg *
vfind(char *name)
{
	return (struct vreg *)findent(vregs, name);
}

void
vflt(char *name)
{
	struct vreg *v;

	for (v = vregs; v; v = v->next)
		if (v->name == name && v->depth == scopedep)
			break;
	if (!v) {
		vadd(name, 4, 0, 0);
		v = vregs;
	}
	v->flt = 1;
}

unsigned char
vfltfind(char *name)
{
	struct vreg *v = vfind(name);

	return v && v->flt;
}

void
vpop(void)
{
	struct vreg *v;

	while (vregs && vregs->depth > scopedep) {
		v = vregs;
		vregs = v->next;
		v->next = vfree;
		vfree = v;
	}
}

/* one keyword's contribution to a basic type's size */
unsigned short
kwsz(unsigned char c, unsigned short base)
{
	switch (c) {
	case CHAR:	return 1;
	case SHORT:	return 2;
	case INT:	return (base == 1 || base == 4) ? base : 2;
	case LONG:	return 4;
	case UNSIGNED:	return base ? base : 2;
	}
	return base;
}

unsigned char
szkw(unsigned char c)
{
	switch (c) {
	case CHAR:
	case SHORT:
	case INT:
	case LONG:
	case UNSIGNED:
		return 1;
	}
	return 0;
}

/*
 * The base size the current spec_a describes: keywords, or a
 * struct/union tag in the registry.  Zero = not priceable (an enum,
 * an unknown tag, void).
 */

/*
 * Constant folding at the chokepoint (stage 3 of the migration).
 *
 * A constant beginning a subexpression - the previous token said
 * an operand starts here - is parsed as far as constants go, with
 * the same grammar core the #if evaluator uses: pass1's operator
 * table, long arithmetic.  If an operator was consumed and
 * everything reduced, one number replaces the run - INUMBER for
 * int, LNUMBER when a long operand appeared - typed the way
 * pass1's own fold would have typed it.  The moment anything
 * non-constant shows up, every consumed token replays through the
 * queue and pass1 sees the original, byte for byte.
 */
extern long capply(long a, long b, unsigned char op);
extern long cunary(long a, unsigned char op);
extern unsigned char cfprio(unsigned char t);

static unsigned char cfn;
static struct token cfcur;
static unsigned char cfbad;
static unsigned char cflong;	/* the folded value is long */
static unsigned char cfops;
static unsigned char cfbin;	/* a real binary op folded */
static unsigned char cfuns;	/* the folded type is unsigned */
static unsigned char cflit;	/* the value came straight from a literal */

static unsigned char cfdir;	/* directive mode: tokens from cur */

static unsigned char
cfstep(void)
{
	if (cfdir) {
		gettoken();
		tokcpy(&cfcur, &cur);
		return 0;
	}
	if (cfn >= CFSV_MAX) {
		cfbad = 1;
		return 1;
	}
	tokcpy(&szq[(int)cfn], &cfcur);
	cfn++;
	pull(&cfcur);
	return 0;
}

static long cfxp(unsigned char limit);
static long cfsizeof(void);

static long
cfbail(void)
{
	cfbad = 1;
	return 0;
}

static unsigned short
cfbrk(void)
{
	unsigned short cnt;

	if (cfstep() || !(token_props[cfcur.type] & TF_NUM)) {
		cfbad = 1;
		return 0;
	}
	cnt = (unsigned short)cfcur.v.numeric;
	if (cfstep())
		return 0;
	if (cfcur.type != RBRACK) {
		cfbad = 1;
		return 0;
	}
	if (cfstep())
		return 0;
	return cnt;
}

static long
cfpm(void)
{
	long v;
	unsigned char op, tuns, tw;

	switch (cfcur.type) {
	case NUMBER:
	case INUMBER:
	case LNUMBER:
		v = cfcur.v.numeric;
		/* a literal past sixteen bits is long by magnitude,
		 * exactly as pass1 types it.  (Spelled without a UL
		 * suffix: this compiler's lexer knows only 'l'.) */
		cflong = cfcur.type == LNUMBER || (v >> 16) != 0;
		/* A bare literal gets the smallest type that holds it:
		 * 0..255 is unsigned char and promotes to signed int,
		 * but 256..65535 is unsigned short and promotes to
		 * unsigned int, where division, shift and the relations
		 * differ from signed long.  INUMBER and LNUMBER are
		 * already int and long. */
		cfuns = cfcur.type == NUMBER && v > 255;
		cflit = 1;
		if (cfstep())
			return zret();
		return v;
	case LPAR:
		if (cfstep())
			return zret();
		/*
		 * A type cast, "(type)expr".  The folder's own arithmetic is
		 * long-wide - capply works in long - so a widening cast only
		 * has to set cflong, and a narrowing one truncates the value
		 * here.  Before this, "(long)1 << 24" bailed out at the
		 * keyword, c0's "never fold longs" left it a tree, and a
		 * static initialiser wrote two bytes of zero where a four-byte
		 * long belonged.
		 *
		 * Only the integer keywords are folded.  A pointer or struct
		 * cast names a place, not a number: "(char *)" meets the '*'
		 * where the ')' belongs and bails, leaving pass1 to handle it
		 * exactly as before.
		 */
		if (szkw(cfcur.type)) {
			unsigned short size = 0;
			unsigned char uns = 0;

			while (szkw(cfcur.type)) {
				if (cfcur.type == UNSIGNED)
					uns = 1;
				size = kwsz(cfcur.type, size);
				if (cfstep())
					return zret();
			}
			if (cfcur.type != RPAR) {
				return cfbail();
			}
			cfstep();
			cfops++;
			v = cfpm();
			if (cfbad)
				return zret();
			/* the cast's width is the answer's, whatever came in */
			cflong = size > 2;
			if (size == 2)
				cfbin = 1;
			/* unsigned char promotes to signed int */
			cfuns = uns && size > 1;
			cflit = 0;
			if (size == 1) {
				v &= 0xff;
				if (!uns)
					v = (long)(char)v;
			} else if (size == 2) {
				v &= 0xffff;
				if (!uns)
					v = (long)(short)v;
			}
			return v;
		}
		v = cfxp(13);
		if (cfbad)
			return zret();
		if (cfcur.type != RPAR) {
			return cfbail();
		}
		cfstep();
		cfops++;	/* parens count: (5) folds to 5 */
		return v;
	case MINUS:
	case PLUS:
	case BANG:
	case TWIDDLE:
		op = cfcur.type;
		if (cfstep())
			return zret();
		cfops++;
		v = cfpm();
		tuns = cfuns;
		tw = cflong;
		/*
		 * Minus and complement of an unsigned value replay: the
		 * token cannot carry the type.  A minus on a bare literal
		 * is the exception, and the compiler's own "-32768" is
		 * why: the literal is unsigned by its smallest type, but
		 * the source wrote a negative constant and every later
		 * comparison reads it that way.  Bang yields int, and a
		 * unary plus keeps the operand's type.
		 */
		if (tuns && (op == MINUS || op == TWIDDLE) &&
		    !(op == MINUS && cflit)) {
			return cfbail();
		}
		v = cunary(v, op);
		if (op == BANG) {
			cflong = 0;
			cfbin = 1;
			cfuns = 0;
		} else {
			cfuns = (op == MINUS) ? 0 : tuns;
			cflong = tw;
		}
		cflit = 0;
		return v;
	case SYM:
	case SIZEOF_KW:
		/* in a directive an undefined name is zero, which is
		 * what #if has always meant by it; sizeof never was
		 * a directive operand */
		if (cfdir) {
			cfstep();
			return zret();
		}
		if (cfcur.type == SIZEOF_KW) {
			if (cfstep())
				return zret();
			return cfsizeof();
		}
	}
	return cfbail();
}

/*
 * sizeof, a primary of the folder's grammar.  The operand is a
 * type - keywords, a registered tag, the abstract array a
 * typedef'd array dissolves to - or a registered variable, with
 * *p and arr[i] reaching through the entry.  An unpriceable
 * operand sets cfbad and the whole expression replays for pass1.
 * The result counts as an operation: it was never a literal, and
 * pass1 types its own answer int.
 */
static long
cfsizeof(void)
{
	unsigned short ans = 0;
	unsigned short base = 0;
	unsigned char parens = 0, stars = 0, kind = 0;
	struct vreg *vr;

	if (cfcur.type == LPAR) {
		parens = 1;
		if (cfstep())
			return zret();
	}
	while (cfcur.type == STAR) {
		stars++;
		if (cfstep())
			return zret();
	}
	if (cfcur.type == FLOAT || cfcur.type == DOUBLE) {
		kind = 1;
		base = 4;		/* the long representation */
		if (cfstep())
			return zret();
	} else if (szkw(cfcur.type)) {
		kind = 1;
		while (szkw(cfcur.type)) {
			base = kwsz(cfcur.type, base);
			if (cfstep())
				return zret();
		}
	} else if (cfcur.type == STRUCT || cfcur.type == UNION) {
		kind = 1;
		if (cfstep())
			return zret();
		if (cfcur.type != SYM) {
			return cfbail();
		}
		base = stfind(cfcur.v.name);
		if (cfstep())
			return zret();
	} else if (cfcur.type == SYM && stars <= 1) {
		if ((vr = vfind(cfcur.v.name)) == 0) {
			return cfbail();
		}
		if (!stars) {
			ans = vr->total;
			if (cfstep())
				return zret();
			if (cfcur.type == LBRACK) {
				ans = vr->elem;	/* any constant index */
				cfbrk();
				if (cfbad)
					return zret();
			}
		} else {
			if (!vr->deref) {
				return cfbail();
			}
			ans = vr->deref;
			if (cfstep())
				return zret();
		}
	} else {
		return cfbail();
	}
	/* a member selection, call, or further subscript reaches past
	 * what the registry priced - replay for pass1 */
	if (cfcur.type == DOT || cfcur.type == ARROW)
		return cfbail();
	if (!kind && (cfcur.type == LBRACK || cfcur.type == LPAR))
		return cfbail();
	if (kind) {
		while (cfcur.type == STAR) {
			stars++;
			if (cfstep())
				return zret();
		}
		ans = stars ? 2 : base;
		/* the abstract array a typedef'd array becomes -
		 * pass1 never could read one */
		while (cfcur.type == LBRACK) {
			unsigned short cnt = cfbrk();

			if (cfbad)
				return zret();
			ans *= cnt;
		}
	}
	if (parens) {
		if (cfcur.type != RPAR) {
			return cfbail();
		}
		if (cfstep())
			return zret();
	}
	if (!ans) {
		return cfbail();
	}
	cfops++;
	cfbin = 1;	/* an operation: pass1 types its answer int */
	cfuns = 0;
	cflong = 0;
	cflit = 0;
	return (long)ans;
}

static long
cfxp(unsigned char limit)
{
	long v, m;
	unsigned char p;
	unsigned char op, luns, runs;
	unsigned char lw, rw;

	v = cfpm();
	for (;;) {
		if (cfbad)
			return zret();
		p = cfprio(cfcur.type);
		if (!p || p > limit)
			return v;
		if (cfcur.type == QUES) {
			if (cfstep())
				return zret();
			m = cfxp(13);
			if (cfbad)
				return zret();
			luns = cfuns;
			lw = cflong;
			if (cfcur.type != COLON) {
				return cfbail();
			}
			if (cfstep())
				return zret();
			/* spelled if/else: pass2 miscompiles a
			 * long-valued ?: (garbage arm) - the first
			 * code to want one; see the pin note */
			if (v)
				cfxp(12);	/* consume, keep m */
			else
				m = cfxp(12);
			runs = cfuns;
			rw = cflong;
			v = m;
			cfuns = luns || runs;
			cflong = lw || rw;
			if (cfuns && !cflong)
				v &= 0xffff;
			cflit = 0;
			cfops++;
			continue;
		}
		op = cfcur.type;
		if (cfstep())
			return zret();
		luns = cfuns;
		lw = cflong;
		m = cfxp(p - 1);
		if (cfbad)
			return zret();
		runs = cfuns;
		rw = cflong;
		/*
		 * The folder computes in signed long.  Division,
		 * remainder, signed right shift and the relations can
		 * all be changed by an unsigned operand, and the token
		 * stream cannot carry that type forward.  Replay those
		 * to pass1, which has the type tree.  Addition,
		 * subtraction, bitwise and left shift keep the same bit
		 * pattern and stay folded.
		 */
		if ((luns || runs) &&
		    ((op >= DIV && op <= RSHIFT) ||
		     (op >= EQ && op <= GT))) {
			return cfbail();
		}
		v = capply(v, m, op);
		cfops++;
		cfbin = 1;
		/*
		 * A relation or a logical operator yields int, however
		 * long its operands were.  Leaving cflong set emitted
		 * "1L+2L == 3L" as a long 1, which was wrong as a
		 * printf argument and put a widened constant in front of
		 * pass1.
		 */
		switch (op) {
		case EQ:
		case NEQ:
		case LT:
		case GT:
		case LE:
		case GE:
		case LAND:
		case LOR:
			cflong = 0;
			cfuns = 0;
			break;
		case LSHIFT:
			/* a shift keeps the left operand's type */
			cfuns = luns;
			cflong = lw;
			break;
		default:
			cfuns = luns || runs;
			cflong = lw || rw;
			break;
		}
		if (cfuns && !cflong)
			v &= 0xffff;
		cflit = 0;
	}
}

long
parseConst(token_t stop)
{
	long v;
	struct token sv;
	unsigned char svbad, svlong, svops, svbin, svuns, svlit;

	tokcpy(&sv, &cfcur);
	svbad = cfbad;
	svlong = cflong;
	svops = cfops;
	svbin = cfbin;
	svuns = cfuns;
	svlit = cflit;
	cfdir = 1;
	cfbad = 0;
	tokcpy(&cfcur, &cur);
	v = cfxp(13);
	cfdir = 0;
	cfbad = svbad;
	cflong = svlong;
	cfops = svops;
	cfbin = svbin;
	cfuns = svuns;
	cflit = svlit;
	tokcpy(&cfcur, &sv);
	while (cur.type != stop && cur.type != E_O_F)
		gettoken();
	return v;
}

void
dofold(struct token *t)
{
	long v;

	cfn = 0;
	cfbad = 0;
	cflong = 0;
	cfops = 0;
	cfbin = 0;
	cfuns = 0;
	cflit = 0;
	incf = 1;
	tokcpy(&cfcur, t);
	v = cfxp(cflimit);
	incf = 0;
	if (cfbad || !cfops) {
		/*
		 * Nothing folded: hand back the first token and
		 * replay the rest, the follower included.  The saved
		 * tokens are already sitting in szq, so the queue only
		 * has to expose them: szq[0] is t, szq[1..cfn-1] are
		 * the tokens consumed after it.
		 */
		if (cfn > 0) {
			szqr = 1;
			szqw = cfn;
			if (szqw < SZQ_MAX)
				tokcpy(&szq[szqw++], &cfcur);
		}
		return;
	}
	/*
	 * A fold with a real binary operator is typed the way
	 * pass1's fold types an operation: int, or long when the
	 * folded value is long.  A fold of only unary signs and parens
	 * is still a literal, and a literal is typed by magnitude -
	 * pass1 gives "-1" a byte, and must keep doing so.
	 */
	toksynth(t, cflong ? LNUMBER : (cfbin ? INUMBER : NUMBER));
	t->v.numeric = v;
	/* the follower re-enters ahead of the source */
	if (szqw < SZQ_MAX)
		tokcpy(&szq[szqw++], &cfcur);
}

#ifdef DEBUG
void
sizedump(void)
{
	struct streg *sp;
	struct vreg *v;

	for (sp = stags; sp; sp = sp->next)
		fdprintf(2, "  struct %s = %d\n", sp->tag, sp->size);
	for (v = vregs; v; v = v->next)
		fdprintf(2, "  var %s = %d elem %d deref %d @%d\n",
		    v->name, v->total, v->elem, v->deref, v->depth);
}
#endif


void
reginit(void)
{
	stags = 0;
	vregs = 0;
	vfree = 0;
	scopedep = 0;
}
