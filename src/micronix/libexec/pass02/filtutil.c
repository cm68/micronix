/*
 * filtutil.c - token buffer utilities for the normalizer
 *
 * What is left of the filter pipeline's shared machinery: the
 * growable token array, the one pending queue (the typedef layer's
 * expansion output), and the token classifiers.
 */
/* cpp.h brings stdlib/stdio; a second direct include would
 * redeclare the prototypes - stdlib.h's guard covers only its
 * typedefs, and zc3 -CPM makes the redeclaration fatal */
#include "sys.h"
#include "cpp.h"
#include "lexeme.h"

#ifdef DEBUG
/*
 * Live bytes across every buffer, and the high-water mark.
 * poolstats prints the peak: this is the number that has to fit in
 * the Z80's gap, and the one to watch when a buffer is resized.
 */
long fbufB, fbufPk;

/* every buffer ever inited, so poolstats can dump each one's
 * capacity; capacities never shrink, so alloc IS the high water.
 * (NB: the first wording of this comment tripped a latent cpp bug:
 * inside a false #ifdef, an odd count of hyphens made the lexer
 * hit EOF early - repro preserved in the session scratchpad) */
#define NREG 40
static void *bufreg[NREG];
static char bufkind[NREG];
static int nbufreg;

void
bufdump(void)
{
	int i;

	for (i = 0; i < nbufreg; i++) {
		if (bufkind[i] == 't') {
			struct tokarray *a = (struct tokarray *)bufreg[i];
			fdprintf(2, "  tarr %d alloc=%d\n", i, a->alloc);
		} else {
			struct pendbuf *p = (struct pendbuf *)bufreg[i];
			fdprintf(2, "  pend %d size=%d\n", i, p->size);
		}
	}
}

static void
bufregister(void *p, char kind)
{
	if (nbufreg < NREG) {
		bufreg[nbufreg] = p;
		bufkind[nbufreg] = kind;
		nbufreg++;
	}
}

static void
bufacct(long d)
{
	fbufB += d;
	if (fbufB > fbufPk)
		fbufPk = fbufB;
}
#define BUFACCT(d) bufacct(d)
#else
#define BUFACCT(d)
#endif

/*
 * Check if token is a type (keyword or typedef name)
 */
unsigned char
is_type_tok(struct token *t)
{
	/* the source layer dissolved every typedef name, so a type
	 * is recognisable from its leading keyword alone */
	return (token_props[t->type] & TF_TYPE) != 0;
}

/*
 * Is the last buffered token a struct/union keyword?  (The SYM that
 * follows is then a tag, part of the type, not a name.)
 */
unsigned char
tokhas(struct tokarray *a, unsigned char type)
{
	register struct token *tp = a->buf;
	int n = a->count;

	while (n--) {
		if (tp->type == type)
			return 1;
		tp++;
	}
	return 0;
}

unsigned char
tag_pending(struct tokarray *a)
{
	if (a->count == 0)
		return 0;
	return (token_props[a->buf[a->count - 1].type] & TF_AGG);
}

/*
 * Pending buffer operations - dynamic growth
 */
void
pend_init(struct pendbuf *p, unsigned char initial)
{
	p->buf = (struct token *)xalloc(initial * sizeof(struct token));
	BUFACCT(initial * sizeof(struct token));
#ifdef DEBUG
	bufregister(p, 'p');
#endif
	p->size = initial;
	p->rd = p->wr = 0;
}

void
pend_push(struct pendbuf *p, struct token *t)
{
	int i, n;

	if (p->wr >= p->size) {
		if (p->rd) {
			n = p->wr - p->rd;
			for (i = 0; i < n; i++)
				tokcpy(&p->buf[i], &p->buf[i + p->rd]);
			p->wr = n;
			p->rd = 0;
		} else {
			struct token *newbuf;
			int newmax = p->size + GROWSTEP;

			/*
			 * A step, not a doubling.  These queues are
			 * bounded by how deep a construct nests and how
			 * long one expression is, not by the size of the
			 * input, so doubling never amortised anything
			 * and overshot whenever it fired.  Compact before
			 * growing so freed front cells are reused.
			 */
			BUFACCT(GROWSTEP * sizeof(struct token));
			newbuf = (struct token *)realloc(p->buf,
			    newmax * sizeof(struct token));
			if (!newbuf)
				xnomem();
			p->buf = newbuf;
			p->size = newmax;
		}
	}
	tokcpy(&p->buf[p->wr], t);
	p->wr++;
}

unsigned char
pend_has(struct pendbuf *p)
{
	return p->rd != p->wr;
}

void
pend_pop(struct pendbuf *p, struct token *out)
{
	tokcpy(out, &p->buf[p->rd++]);
	if (p->rd == p->wr)
		p->rd = p->wr = 0;
}

static struct token ptok;

void
pend_tok(struct pendbuf *p, unsigned char type)
{
	toksynth(&ptok, type);
	pend_push(p, &ptok);
}

/*
 * Push array of tokens to pending buffer
 */
void
pend_buf(struct pendbuf *p, struct token *buf, int len)
{
	while (len--)
		pend_push(p, buf++);
}

/*
 * Dynamic token array - linear growable array
 */
void
tarr_init(struct tokarray *a, unsigned char initial)
{
	a->buf = (struct token *)xalloc(initial * sizeof(struct token));
	BUFACCT(initial * sizeof(struct token));
#ifdef DEBUG
	bufregister(a, 't');
#endif
	a->count = 0;
	a->alloc = initial;
}

void
tarr_push(struct tokarray *a, struct token *t)
{
	if (a->count >= a->alloc) {
		struct token *newbuf;
		int newcap = a->alloc + GROWSTEP;	/* see pend_grow */

		BUFACCT(GROWSTEP * sizeof(struct token));
		newbuf = (struct token *)realloc(a->buf,
		    newcap * sizeof(struct token));
		if (!newbuf)
			xnomem();
		a->buf = newbuf;
		a->alloc = newcap;
	}
	tokcpy(&a->buf[a->count++], t);
}

void
tarr_reset(struct tokarray *a)
{
	a->count = 0;
}
