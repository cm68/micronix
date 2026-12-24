/*
 * norm.c - unified statement normalizer
 *
 * One recursive walker replacing the filtdecl -> filtbrace -> filtctrl
 * tail of the filter pipeline.  It pulls tokens from upstream (filtknr)
 * and pushes the normalized stream straight to emit - the C call stack
 * carries what the three filters kept in hand-rolled continuations:
 * context stacks, saved tokens, redispatch states, and the malloc'd
 * copy of an outer for's increment.
 *
 * The transformations are unchanged:
 *   - local declaration initializers split into assignments (statics
 *     and arrays keep theirs inline)
 *   - unbraced control-structure bodies get synthetic braces
 *   - loops lower to labels and gotos, switch gains its break label,
 *     break/continue become gotos to the innermost matching target
 *
 * Output-byte fidelity: .x line markers derive from per-token line
 * stamps, and synthesized tokens stamp the lexer's current position -
 * so every synthesis here happens at the same stream offset as in the
 * filters it replaces (a synthetic { is emitted only after the body's
 * first token has been pulled, a loop header only after the condition's
 * closing paren, a deferred if-} only after the else-check token).
 * Buffering boundaries match for the same reason: a for's three
 * clauses are collected fully and emitted at the final paren, exactly
 * as filtctrl did.
 */
#include "sys.h"
#include "cpp.h"
#include "lexeme.h"
#include "flt.h"

/* cpp.c: the lexer wrapper the source layer draws from */
extern void lex_get(struct token *);

/* the cooked-token source: lexer + enum lowering + typedef expansion */
void srcget(struct token *);

/* one-token pushback: the else-check and statement-end lookaheads */
static struct token backtok;
static unsigned char haveback;

static int next_label;

/*
 * break/continue targets of the innermost enclosing construct.
 * pfx 0 = no target (the keyword passes through raw).  Loops set
 * both; switch sets only the break target, so a continue inside a
 * switch still reaches the enclosing loop.  Nesting saves and
 * restores these in the recursion's locals.
 */
static char brkpfx;
static int brknum;
static char cntpfx;
static int cntnum;
static char cntsfx;

static unsigned char bdepth;	/* statement-block brace depth */
unsigned char inagg;	/* file scope: struct/union/enum head seen */

/* control-clause buffers; only a for's increment outlives a body,
 * and that one lives in do_for's frame */
static struct tokarray cond_a;
static struct tokarray init_a;


static void stmt(struct token *t);
static void exprstmt(struct token *t);
void normdecl_reset(void);
int normdecl_begin(struct token *t);
void nd_scan_reset(void);
int decl(struct token *t);
void fp_reset(void);
void mpush(char *tag, unsigned char isu);

extern unsigned char cfprio(unsigned char t);

/*
 * Token I/O
 */
struct token szq[SZQ_MAX];
unsigned char szqr, szqw;
unsigned char cfprev;	/* last token type delivered by pull */
unsigned char cflimit;	/* how much may fold here: after a
				 * binary op only tighter operators
				 * may - folding "3 + 2" inside
				 * "x - 3 + 2" would reassociate */
unsigned char incf;

void
pull(struct token *t)
{
	if (haveback) {
		haveback = 0;
		tokcpy(t, &backtok);
		goto track;
	}
	if (flt_pull(t))
		goto track;
	if (szqr < szqw) {
		/* replaying: no re-interception, but the context
		 * still advances - a stale one once turned a binary
		 * plus into a unary one */
		tokcpy(t, &szq[szqr++]);
		if (szqr == szqw)
			szqr = szqw = 0;
		goto track;
	}
	srcget(t);
	if (!incf && !fltguard && !(token_props[t->type] & TF_LINE)) {
		unsigned char opnd = 1;

		switch (cfprev) {
		case SYM:
		case RPAR:
		case RBRACK:
		case NUMBER:
		case INUMBER:
		case FNUMBER:
		case LNUMBER:
		case STRING:
		case INCR:
		case DECR:
			opnd = 0;
			break;
		}
		/*
		 * The paren after if/while/for/switch is structure the
		 * walker parses, not an expression's - folding
		 * "while (1)" to "while 1" dismantled the loop.
		 */
		if ((token_props[t->type] & TF_CFOLD) && opnd &&
		    !(t->type == LPAR && (token_props[cfprev] & TF_COND)))
			dofold(t);
		if (flt_active && opnd &&
		    (!flt_decl_guard || cfprev == ASSIGN) &&
		    cfprev != DOT && cfprev != ARROW)
			flt_try(t);
	}
track:
	if (!incf && !fltguard && !(token_props[t->type] & TF_LINE)) {
		cfprev = t->type;
		if (t->type == QUES || t->type == COLON)
			cflimit = 12;
		else {
			unsigned char p = cfprio(t->type);

			cflimit = p ? p - 1 : 13;
		}
	}
}

void
pushb(struct token *t)
{
	tokcpy(&backtok, t);
	haveback = 1;
}

void
out(struct token *t)
{
	emitStructTok(t);
}

/* synthesized tokens are built in one leaf scratch: out() consumes the
 * token immediately, so nothing can still be looking at the last one */
static struct token ntok;

static void
ntout(void)
{
	out(&ntok);
}
static struct token runtok;
static struct token utok;
static struct token etok;
static struct token dotok;
static struct token fortok;
static struct token eltok;
static struct token iftok;
static struct token btok;
static struct token gctok;
static struct token cctok;
static char lbuf[16];

/* synthesize at the lexer's current position - stamp parity with
 * the old filters requires calling this at matching stream offsets */
void
outt(unsigned char type)
{
	toksynth(&ntok, type);
	ntout();
}

void
outtsemi(void)
{
	outt(SEMI);
}

static void
outtend(void)
{
	outt(END);
}

static void
outtbeg(void)
{
	outt(BEGIN);
}

static void
outtlpar(void)
{
	outt(LPAR);
}

static void
outtrpar(void)
{
	outt(RPAR);
}

static unsigned char
pullif(void)
{
	pull(&iftok);
	return iftok.type;
}

static void
pullfor(void)
{
	pull(&fortok);
}

static void
etout(void)
{
	out(&etok);
}

static unsigned char
etpull(void)
{
	pull(&etok);
	return etok.type;
}

static void
stmtetok(void)
{
	stmt(&etok);
}

static unsigned char
pullutok(void)
{
	pull(&utok);
	return utok.type;
}

void
outat(unsigned char type, struct token *ref)
{
	ntok.type = type;
	ntok.v.numeric = 0;
	ntok.lineno = ref->lineno;
	ntok.filename = ref->filename;
	ntout();
}

void
outsym(char *name, struct token *ref)
{
	ntok.type = SYM;
	ntok.v.name = name;
	ntok.lineno = ref->lineno;
	ntok.filename = ref->filename;
	ntout();
}

void
outarr(struct tokarray *a)
{
	int i;

	for (i = 0; i < a->count; i++)
		out(&a->buf[i]);
}

/* __XnS: - label plus the semicolon that makes it a statement */
void
outlab(char pfx, int num, char sfx)
{
	fmtstr(lbuf, "__%c%d%c", pfx, num, sfx);
	toksynthnam(&ntok, LABEL, intern(lbuf));
	ntout();
	outtsemi();
}

void
outgoto(char pfx, int num, char sfx)
{
	outt(GOTO);
	fmtstr(lbuf, "__%c%d%c", pfx, num, sfx);
	toksynthnam(&ntok, SYM, intern(lbuf));
	ntout();
}

/*
 * Control lowering (from filtbrace + filtctrl)
 */

/* stream a ( cond ) verbatim - if and switch keep their conditions */
static void
copycond(void)
{
	unsigned char d = 0;

	for (;;) {
		pull(&cctok);
		if (cctok.type == E_O_F)
			return;
		if (cctok.type == LPAR)
			d++;
		else if (cctok.type == RPAR)
			d--;
		out(&cctok);
		if (d <= 0)
			return;
	}
}

/*
 * Collect the tokens inside ( ... ) into a buffer, outer parens
 * dropped.  Nothing is emitted: the caller re-emits the buffer inside
 * the construct it is lowering, which is why stamps ride along on the
 * buffered tokens themselves.
 */
static void
grabcond(void)
{
	unsigned char d = 0;

	tarr_reset(&cond_a);
	for (;;) {
		pull(&gctok);
		if (gctok.type == E_O_F)
			return;
		if (gctok.type == LPAR) {
			d++;
			if (d == 1)
				continue;
		} else if (gctok.type == RPAR) {
			d--;
			if (d == 0)
				return;
		}
		if (d > 0)
			tarr_push(&cond_a, &gctok);
	}
}

/* if ( ! ( cond ) ) { goto __XnB ; } - the loop's entry test */
static void
outcondjmp(char pfx, int n)
{
	outt(IF);
	outtlpar();
	outt(BANG);
	outtlpar();
	outarr(&cond_a);
	outtrpar();
	outtrpar();
	outtbeg();
	outgoto(pfx, n, 'B');
	outtsemi();
	outtend();
}

/*
 * A loop or switch body: brace-normalized, one statement or a block.
 * The synthetic { is emitted only after the first body token is in
 * hand (stamp parity), the } right after the statement completes.
 */
static void
body(void)
{

	pull(&btok);
	if (btok.type == E_O_F)
		return;
	scopedep++;
	if (btok.type == BEGIN) {
		stmt(&btok);
	} else {
		outtbeg();
		stmt(&btok);
		outtend();
	}
	scopedep--;
	vpop();
}

static void do_else(void);

/*
 * if: condition passes through; an unbraced body gets braces, but its
 * closing } waits until the token after the body shows whether an
 * else follows - the } must precede the else either way, and it is
 * synthesized only after that token is pulled.
 */
static void
do_if(struct token *t0)
{
	unsigned char ct;

	out(t0);
	copycond();
	ct = pullif();
	if (ct == E_O_F)
		return;
	if (ct == BEGIN) {
		stmt(&iftok);
		ct = pullif();
		if (ct == ELSE) {
			out(&iftok);
			do_else();
			return;
		}
		if (ct != E_O_F)
			pushb(&iftok);
		return;
	}
	outtbeg();
	stmt(&iftok);
	ct = pullif();
	if (ct == ELSE) {
		outtend();
		out(&iftok);
		do_else();
		return;
	}
	outtend();
	if (ct != E_O_F)
		pushb(&iftok);
}

/* else body; else-if chains continue without an extra brace level */
static void
do_else(void)
{

	pull(&eltok);
	if (eltok.type == E_O_F)
		return;
	if (eltok.type == IF) {
		do_if(&eltok);
		return;
	}
	if (eltok.type == BEGIN) {
		stmt(&eltok);
		return;
	}
	outtbeg();
	stmt(&eltok);
	outtend();
}

/*
 * while (cond) body ->
 *	__WnT: ; if (!(cond)) { goto __WnB ; } body goto __WnT ; __WnB: ;
 */
static void
do_while(void)
{
	int n = next_label++;
	char obp = brkpfx, ocp = cntpfx, ocs = cntsfx;
	int obn = brknum, ocn = cntnum;

	grabcond();
	outlab('W', n, 'T');
	if (cond_a.count)
		outcondjmp('W', n);

	brkpfx = 'W'; brknum = n;
	cntpfx = 'W'; cntnum = n; cntsfx = 'T';
	body();
	brkpfx = obp; brknum = obn;
	cntpfx = ocp; cntnum = ocn; cntsfx = ocs;

	outgoto('W', n, 'T');
	outtsemi();
	outlab('W', n, 'B');
}

/*
 * for (init; cond; incr) body ->
 *	init ; __FnT: ; if (!(cond)) { goto __FnB ; } body
 *	__FnC: ; incr ; goto __FnT ; __FnB: ;
 * All three clauses are collected before anything is emitted, as
 * filtctrl did; only the increment outlives the body, in this frame.
 */
static void
do_for(void)
{
	int n = next_label++;
	unsigned char d = 0;
	struct tokarray incr;
	char obp = brkpfx, ocp = cntpfx, ocs = cntsfx;
	int obn = brknum, ocn = cntnum;

	/* init: up to the ; at paren depth 1 */
	tarr_reset(&init_a);
	for (;;) {
		pullfor();
		if (fortok.type == E_O_F)
			return;
		if (fortok.type == LPAR) {
			d++;
			if (d == 1)
				continue;
		} else if (fortok.type == RPAR) {
			d--;
		} else if (fortok.type == SEMI && d == 1) {
			break;
		}
		if (d > 0)
			tarr_push(&init_a, &fortok);
	}

	/* cond: up to the next ; */
	tarr_reset(&cond_a);
	for (;;) {
		pullfor();
		if (fortok.type == E_O_F)
			return;
		if (fortok.type == SEMI)
			break;
		tarr_push(&cond_a, &fortok);
	}

	/* incr: up to the ) that closes the header */
	tarr_init(&incr, 16);
	for (;;) {
		pullfor();
		if (fortok.type == E_O_F) {
			free(incr.buf);
			return;
		}
		if (fortok.type == RPAR) {
			if (--d == 0)
				break;
		} else if (fortok.type == LPAR) {
			d++;
		}
		tarr_push(&incr, &fortok);
	}

	if (init_a.count) {
		outarr(&init_a);
		outtsemi();
	}
	outlab('F', n, 'T');
	if (cond_a.count)
		outcondjmp('F', n);

	brkpfx = 'F'; brknum = n;
	cntpfx = 'F'; cntnum = n; cntsfx = 'C';
	body();
	brkpfx = obp; brknum = obn;
	cntpfx = ocp; cntnum = ocn; cntsfx = ocs;

	outlab('F', n, 'C');
	if (incr.count) {
		outarr(&incr);
		outtsemi();
	}
	outgoto('F', n, 'T');
	outtsemi();
	outlab('F', n, 'B');
	free(incr.buf);
}

/*
 * do body while (cond); ->
 *	__DnT: ; body __DnC: ; if (cond) { goto __DnT ; } __DnB: ;
 * __DnC precedes the test so continue re-tests it (C semantics).
 */
static void
do_do(void)
{
	int n = next_label++;
	char obp = brkpfx, ocp = cntpfx, ocs = cntsfx;
	int obn = brknum, ocn = cntnum;

	outlab('D', n, 'T');

	brkpfx = 'D'; brknum = n;
	cntpfx = 'D'; cntnum = n; cntsfx = 'C';
	body();
	brkpfx = obp; brknum = obn;
	cntpfx = ocp; cntnum = ocn; cntsfx = ocs;

	pull(&dotok);
	if (dotok.type == E_O_F)
		return;
	if (dotok.type != WHILE) {
		/* not the trailing while: close the loop and step aside */
		pushb(&dotok);
		outlab('D', n, 'C');
		outlab('D', n, 'B');
		return;
	}
	grabcond();
	outlab('D', n, 'C');
	if (cond_a.count) {
		outt(IF);
		outtlpar();
		outarr(&cond_a);
		outtrpar();
		outtbeg();
		outgoto('D', n, 'T');
		outtsemi();
		outtend();
	}
	outlab('D', n, 'B');
	/* the source's trailing ; is the loop's own now */
	pull(&dotok);
	if (dotok.type != E_O_F && dotok.type != SEMI)
		out(&dotok);
}

/* switch passes through; it just gains its break label at the end */
static void
do_switch(struct token *t0)
{
	int n = next_label++;
	char obp = brkpfx;
	int obn = brknum;

	out(t0);
	copycond();

	brkpfx = 'S'; brknum = n;
	body();
	brkpfx = obp; brknum = obn;

	outlab('S', n, 'B');
}

/*
 * An expression statement (or a label, case, goto, return...):
 * tokens stream through to the semicolon.  A colon hands the rest
 * back to stmt() - what follows a label is a statement of its own,
 * and after a ternary's colon the dispatch is a no-op.  A type
 * keyword hands off to decl(), which either takes the declaration
 * or flushes a cast's tokens through unchanged.
 */
static void
exprstmt(struct token *t)
{
	register unsigned char ct;

	tokcpy(&etok, t);
	ct = etok.type;
	for (;;) {
		if (ct == E_O_F)
			return;
		if (ct == SEMI) {
			etout();
			return;
		}
		if (ct == END) {
			/* statement ran into its block's close */
			pushb(&etok);
			return;
		}
		if (ct == COLON) {
			etout();
			ct = etpull();
			if (ct == E_O_F)
				return;
			stmtetok();
			return;
		}
		if ((token_props[ct] & (TF_COND | TF_DO)) ||
		    ct == BREAK || ct == CONTINUE) {
			/*
			 * A control keyword mid-stream: after a LABEL
			 * token (ident: is one lexeme), or broken input.
			 * The filters engaged on these anywhere; so does
			 * the dispatch.
			 */
			stmtetok();
			return;
		}
		if (is_type_tok(&etok)) {
			if (decl(&etok))
				return;
			ct = etpull();
			continue;
		}
		if (ct == BEGIN) {
			/* a block: a labeled compound statement lands
			 * here; its contents are statements */
			stmtetok();
			return;
		}
		etout();
		ct = etpull();
	}
}

/*
 * One statement, t already pulled.  This is the dispatch the three
 * filters each re-derived per token; nesting is the call stack.
 */
static void
stmt(struct token *t)
{

	switch (t->type) {
	case BEGIN:
		out(t);
		bdepth++;
		scopedep++;
		for (;;) {
			if (pullutok() == E_O_F)
				return;
			if (utok.type == END) {
				bdepth--;
				scopedep--;
				vpop();
				out(&utok);
				return;
			}
			stmt(&utok);
		}

	case IF:
		do_if(t);
		return;

	case ELSE:
		/* a dangling else: emit and take its body normally */
		out(t);
		do_else();
		return;

	case WHILE:
		do_while();
		return;

	case FOR:
		do_for();
		return;

	case DO:
		do_do();
		return;

	case SWITCH:
		do_switch(t);
		return;

	case BREAK:
	case CONTINUE:
		/*
		 * The keyword becomes a goto (or passes through when
		 * there is no target); the statement's own ; follows
		 * in the stream and still ends it.
		 */
		if (t->type == BREAK && brkpfx)
			outgoto(brkpfx, brknum, 'B');
		else if (t->type == CONTINUE && cntpfx)
			outgoto(cntpfx, cntnum, cntsfx);
		else
			out(t);
		if (pullutok() != E_O_F)
			exprstmt(&utok);
		return;

	case SEMI:
		out(t);
		return;

	default:
		if (is_type_tok(t)) {
			if (decl(t))
				return;
			/* flushed mid-stream: the statement continues */
			if (pullutok() != E_O_F)
				exprstmt(&utok);
			return;
		}
		exprstmt(t);
		return;
	}
}

void
norm_init(void)
{
	haveback = 0;
	next_label = 1;
	brkpfx = 0;
	cntpfx = 0;
	bdepth = 0;
	inagg = 0;
	tarr_init(&cond_a, 8);
	tarr_init(&init_a, 8);
	knrinit();
	tdinit();
	reginit();
	fltinit();
	normdecl_reset();
	szqr = szqw = 0;
	cfprev = 0;
	incf = 0;
}

/*
 * File scope: everything streams through untouched - declarations
 * here keep their initializers - except that a struct/union body is
 * skipped verbatim (members are not statements) and a bare { opens
 * either a function body or a brace initializer, both of which the
 * statement machinery handles.
 */
void
norm_run(void)
{

	register unsigned char ct;

	for (;;) {
		pull(&runtok);
		ct = runtok.type;
		if (ct == E_O_F)
			return;
		/*
		 * A function's parameter list is followed by its body,
		 * or by a ; when it is only a prototype.  Anything but
		 * the body drops the pending parameters.
		 */
		if (flt_active && ct != BEGIN &&
		    !(token_props[ct] & TF_LINE))
			flt_pclear();
		if (ct == BEGIN) {
			if (normdecl_begin(&runtok))
				continue;
			stmt(&runtok);
			/* the next file-scope token starts a declaration */
			nd_scan_reset();
			continue;
		}
		if (ct == SYM || is_type_tok(&runtok)) {
			/* a declaration or K&R function head */
			knr(&runtok);
			continue;
		}
		kout(&runtok);
		if (ct == COMMA)
			dlist = 1;
		else if (ct == SEMI)
			dlist = 0;
	}
}
