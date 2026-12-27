/*
 * expr.c - expression tree builder and dumper
 */
#include "pass2.h"
#include "lexeme.h"
#include "expr.h"
#include "astops.h"
#include "opcodes.h"
#include "sys.h"

extern void errout(char *);
#ifdef DEBUG
#include <stdio.h>
#endif

#ifdef DEBUG
#include "debug.h"
#endif

/*
 * Per-function bump arena for Expr nodes and their symbol names.  A
 * general malloc fragments across the file's functions: a freed block is
 * only reusable when the next allocation is the same shape, so the break
 * ratchets up a block at a time and a file of many dense functions (dc.c)
 * exhausts the room between the break and the stack.  A bump arena has no
 * fragmentation - it grows to the biggest function's peak, and
 * arena_reset() at each function boundary puts the pointer back, so the
 * high-water is one function, not the whole file.  Names are interned so a
 * symbol referenced many times costs one spelling, not one per reference.
 */
#ifdef CCC
extern char *sbrk(int);
#endif

static char *arena_base;	/* first byte of the arena */
static char *arena_cur;		/* next free byte (the bump pointer) */
static char *arena_top;		/* one past the last byte sbrk granted */
#ifndef CCC
static char *arena_first_top;	/* end of the first host malloc chunk */
#endif
static Expr *freelist;		/* freed nodes, reused within the function */

#define	ARENA_CHUNK	256

static void
arena_oom(void)
{
	out("!OOM\n");
	exit(1);
}

/*
 * Get the arena another need bytes.  The Z80 build grows the break
 * with sbrk; the host build of these same sources (mxc1, for the
 * cross compiler) has no break to grow, so it just takes heap.
 */
static char *
arena_more(unsigned need)
{
#ifdef CCC
	char *p = sbrk(need);
#else
	char *p = malloc(need);
#endif

	if (p == 0 || p == (char *)-1)
		arena_oom();
	return p;
}

char *
arena_alloc(unsigned int n)
{
	char *p;

#ifndef CCC
	n += 3;
	n -= n & 3;			/* round up to 4: host pointers want it */
#endif
	/*
	 * The Z80 has no alignment requirement, so the native build takes
	 * the size as asked.  Rounding 14-byte nodes to 16 was two bytes
	 * per node - 12% of the arena high-water, which is exactly what a
	 * tight file like c0/declare.c cannot spare (measure: 3072 bytes
	 * of arena, gap 110 under usersim).
	 */
	if (arena_base == 0 || arena_cur + n > arena_top) {
		if (arena_base == 0) {
			unsigned int need = n > ARENA_CHUNK ? n : ARENA_CHUNK;

			arena_base = arena_more(need);
			arena_cur = arena_base;
			arena_top = arena_base + need;
#ifndef CCC
			arena_first_top = arena_top;
#endif
		} else {
			unsigned int need = (arena_cur + n) - arena_top;
			char *nb;

			if (need < ARENA_CHUNK)
				need = ARENA_CHUNK;
			/*
			 * The new segment's base is not arena_top once
			 * arena_more hands back a non-contiguous chunk (the
			 * host's malloc); bump from the returned base.
			 */
			nb = arena_more(need);
			arena_cur = nb;
			arena_top = nb + need;
		}
	}
	p = arena_cur;
	arena_cur += n;
	return p;
}

void
arena_reset(void)
{
	if (arena_base) {
		arena_cur = arena_base;
#ifndef CCC
		/*
		 * Host chunks are separate malloc blocks; rewind to the end
		 * of the first one, not the end of a later chunk.  On the
		 * Z80, sbrk chunks are contiguous and reuse the whole break.
		 */
		arena_top = arena_first_top;
#endif
	}
	freelist = 0;
}

/*
 * Grab a raw Expr node: reuse one freed earlier in this function, or
 * bump the arena for a fresh one.  node_alloc is raw - alloc() and
 * dupexpr() both overwrite every field themselves.
 */
static Expr *
node_alloc(void)
{
	Expr *e;

	if (freelist) {
		e = freelist;
		freelist = (Expr *)e->u.name;	/* the free list rides u */
	} else {
		e = (Expr *)arena_alloc(sizeof(Expr));
	}
	return e;
}

Expr *
alloc(void)
{
	Expr *e = node_alloc();
	e->op = 0;
	e->width = 0;
	e->dest = DEST_NONE;
	e->regs = 0;
	e->tgt = 0;
	/*
	 * Every field, and this one is why.  Nodes are freed with free()
	 * and come back from malloc holding whatever the last occupant
	 * left, so a node that had once been the right operand of a byte
	 * comparison passed its "nored" on to whatever was allocated at
	 * that address next.  Inherited by a child, it means the child is
	 * never reduced: the shape that reaches the rules is the one that
	 * was read in, and nothing matches it.
	 *
	 * Which nodes that happens to depends on the whole allocation
	 * history of the file, so the same function compiled clean on its
	 * own and left a marker in the file it came from.
	 */
	e->nored = 0;
	e->use = AST_USE_UNKNOWN;
	e->left = NULL;
	e->right = NULL;
	e->u.val = 0;
	return e;
}

Expr *
mkconst(char width, long val)
{
	Expr *e = alloc();
	e->op = NUMBER;
	e->width = width;
	e->u.val = val;
	return e;
}

Expr *
mksym(int kind, char *name)
{
	Expr *e = alloc();
	e->op = SYM;
	e->width = 'p';
	/* name is a .nam id carried in the char* field, not a string;
	 * the kind rides nored's high bits, and c1 spells both back at
	 * output with symname() */
	e->u.name = name;
	setnamekind(e, kind);
	return e;
}

Expr *
mklocalvar(char width, char reg, int off)
{
	Expr *e = alloc();
	e->op = LOCALVAR;
	e->width = width;
	e->u.var.reg = reg;
	e->u.var.off = off;
	return e;
}

Expr *
mkregvar(char width, char reg)
{
	Expr *e = alloc();
	e->op = REGVAR;
	e->width = width;
	e->u.var.reg = reg;
	return e;
}

Expr *
mkindex(char width, char reg, int off)
{
	Expr *e = alloc();
	e->op = INDEX;
	e->width = width;
	e->u.var.reg = reg;
	e->u.var.off = off;
	return e;
}




Expr *
mkunary(int op, char width, Expr *child)
{
	Expr *e = alloc();
	e->op = op;
	e->width = width;
	e->left = child;
	return e;
}

Expr *
mkbinary(int op, char width, Expr *left, Expr *right)
{
	Expr *e = alloc();
	e->op = op;
	e->width = width;
	e->left = left;
	e->right = right;
#ifdef DEBUG
	/*
	 * A binary node has two children, and the rest of this pass is
	 * written as though that were true: it reads e->left->op with
	 * no guard in one line and guards it in the next.  Measured
	 * over a self-compile and the whole runtime suite, thirty-two
	 * of the thirty-eight guards never saw a null - so the guards
	 * came out and the invariant is stated here instead, where it
	 * is made.  Loud in the build that can afford to be, free in
	 * the one that has to fit.
	 */
	if (!left || !right)
		{ errout("mkbinary: binary node missing a child\n"); exit(1); }
#endif
	return e;
}

Expr *
mkcall(char width, int argc, Expr *func, Expr *args)
{
	Expr *e = alloc();
	e->op = CALL;
	e->width = width;
	e->u.call.argc = argc;
	e->left = func;
	e->right = args;
	return e;
}

Expr *
mkarg(Expr *expr)
{
	Expr *e = alloc();
	e->op = ARGNODE;
	e->width = expr ? expr->width : 'v';
	e->left = expr;
	if (expr)
		expr->dest = DEST_STACK;
	return e;
}

Expr *
mkincdec(int op, char width, Expr *child, int amt)
{
	Expr *e = alloc();
	e->op = op;
	e->width = width;
	e->left = child;
	e->u.incdec.amt = amt;
	return e;
}

Expr *
mkbfext(char off, char wid, char wtype, Expr *addr)
{
	Expr *e = alloc();
	e->op = BFEXTRACT;
	e->width = wtype;	/* the member's own type, so the parent agrees */
	e->u.bf.off = off;
	e->u.bf.wid = wid;
	e->left = addr;
	return e;
}

Expr *
mkbfass(char off, char wid, char wtype, Expr *addr, Expr *val)
{
	Expr *e = alloc();
	e->op = BFASSIGN;
	e->width = wtype;
	e->u.bf.off = off;
	e->u.bf.wid = wid;
	e->left = addr;
	e->right = val;
	return e;
}

Expr *
mksymref(int kind, char *name, short off)
{
	Expr *e = alloc();
	e->op = SYMREF;
	e->width = 'p';
	e->u.symref.name = name;	/* a .nam id, as in mksym */
	e->u.symref.off = off;
	setnamekind(e, kind);
	return e;
}

Expr *
mkcode(char width, char reg)
{
	Expr *e = alloc();
	e->op = CODE;
	e->width = width;
	e->u.var.reg = reg;
	return e;
}

void
setdest(Expr *e, char dest)
{
	if (!e) return;
	e->dest = dest;

	/* Propagate flag context to logical/comparison ops */
	if (dest == DEST_FLAGS) {
		switch (e->op) {
		case LAND: case LOR:
			setdest(e->left, DEST_FLAGS);
			setdest(e->right, DEST_FLAGS);
			break;
		case BANG:
			setdest(e->left, DEST_FLAGS);
			break;
		}
	}
}

Expr *
dupexpr(Expr *e)
{
	Expr *n;
	if (!e)
		return NULL;
	n = node_alloc();
	{
		unsigned char *d = (unsigned char *)n;
		unsigned char *s = (unsigned char *)e;
		int k = sizeof(Expr);

		while (k--)
			*d++ = *s++;
	}
	n->left = dupexpr(e->left);
	n->right = dupexpr(e->right);
	/*
	 * The name is shared, not copied: a spelling is interned in the
	 * arena and never written, so the duplicate can point at the same
	 * bytes.  freeexpr() must therefore not free it - the arena owns
	 * it and arena_reset() reclaims the whole of it.
	 */
	return n;
}

void
freeexpr(Expr *e)
{
	/*
	 * The node goes back on the per-function free list.  The link
	 * rides u, not left/right: a freed node is still reached by its
	 * live parent, and label()/rewrite() walk the tree through
	 * left/right - so those two must keep the old child, or a later
	 * walk follows the free-list chain.  u is only read for a
	 * SYM/SYMREF spelling, after the walk, so it is free to borrow.
	 * The name is not freed: it is interned in the arena (see dupexpr)
	 * and reclaimed whole at the function boundary.
	 */
	if (!e)
		return;
	freeexpr(e->left);
	freeexpr(e->right);
	e->u.name = (char *)freelist;
	freelist = e;
}

/* check if op is binary */
unsigned char
isbinary(int op)
{
	/*
	 * The table lives in astops.h so that astpp reads the stream
	 * with the same one.  A reader that disagrees about arity does
	 * not misprint a node, it loses sync and turns everything after
	 * it into noise - which is what astpp did for years.
	 */
	return astBinary(op);
}

Expr *
readexpr(void)
{
	unsigned char op, t, n, i, wc, aarg, use;
	unsigned long v;
	Expr *e, *args, *arg, *rhs;

	op = read1();

#ifdef DEBUG
	if (VERBOSE(V_EXPR))
		fprintf(stderr, "expr: op=%d '%c'\n", op, op);
#endif

	switch (op) {
	case AST_EMPTY:
#ifdef DEBUG
		if (VERBOSE(V_EXPR))
			fprintf(stderr, "  NULL expr\n");
#endif
		return NULL;

	case NUMBER:
		t = read1();
		use = read1();
		read4();
#ifdef DEBUG
		if (VERBOSE(V_EXPR))
			fprintf(stderr, "  CONST type=%c val=%lu\n", t, val4);
#endif
		e = mkconst(t, (long)val4);
		e->use = use;
		return e;

	case SYM: {
		unsigned char kind = read1();
		unsigned short id = read2();
#ifdef DEBUG
		if (VERBOSE(V_EXPR))
			fprintf(stderr, "  SYM k=%d @%d\n", kind, id);
#endif
		return mksym(kind, (char *)(int)id);
	}

	case LOCALVAR: {
		int off;
		t = read1();
		use = read1();
		off = (short)read2();
		/*
		 * The old frame helper saved IY between the scalar area and
		 * the return address.  With IY gone the locals move up one
		 * word, so their (negative) offsets shift toward zero; the
		 * parameters, above the return address, keep theirs.
		 */
		if (off < 0)
			off += 2;
#ifdef DEBUG
		if (VERBOSE(V_EXPR))
			fprintf(stderr, "  LOCALVAR type=%c off=%d\n", t, off);
#endif
		e = mklocalvar(t, 0, off);
		e->use = use;
		return e;
	}

	case REGVAR:
		t = read1();
		use = read1();
		n = read1();
#ifdef DEBUG
		if (VERBOSE(V_EXPR))
			fprintf(stderr, "  REGVAR type=%c reg=%d\n", t, n);
#endif
		e = mkregvar(t, n);
		e->use = use;
		return e;

	case CALL:
		t = read1();
		aarg = (t & 0x80) != 0;	/* first argument in A */
		t &= 0x7f;
		use = read1();
		n = read1();
#ifdef DEBUG
		if (VERBOSE(V_EXPR))
			fprintf(stderr, "  CALL type=%c argc=%d\n", t, n);
#endif
		e = readexpr();
		/* chain args in reverse order for C calling convention */
		args = NULL;
		for (i = 0; i < n; i++) {
			arg = mkarg(readexpr());
			arg->right = args;  /* prepend to chain */
			args = arg;
		}
		e = mkcall(t, n, e, args);
		e->use = use;
		if (aarg)
			e->nored |= NR_AARG;
		return e;

	case PREINC:
	case POSTINC:
	case PREDEC:
	case POSTDEC:
		t = read1();
		use = read1();
		e = readexpr();
		v = read2();
#ifdef DEBUG
		if (VERBOSE(V_EXPR))
			fprintf(stderr, "  INCDEC op=%d type=%c amt=%lu\n", op, t, v);
#endif
		e = mkincdec(op, t, e, v);
		e->use = use;
		return e;

	case BFEXTRACT:
		t = read1();
		n = read1();
		wc = read1();
		use = read1();
#ifdef DEBUG
		if (VERBOSE(V_EXPR))
			fprintf(stderr, "  BFEXTRACT off=%d wid=%d type=%c\n",
				t, n, wc);
#endif
		e = readexpr();
		e = mkbfext(t, n, wc, e);
		e->use = use;
		return e;

	case BFASSIGN:
		t = read1();
		n = read1();
		wc = read1();
		use = read1();
#ifdef DEBUG
		if (VERBOSE(V_EXPR))
			fprintf(stderr, "  BFASSIGN off=%d wid=%d type=%c\n",
				t, n, wc);
#endif
		e = readexpr();
		rhs = readexpr();
		e = mkbfass(t, n, wc, e, rhs);
		e->use = use;
		return e;

	case QUES:
		t = read1();
		use = read1();
#ifdef DEBUG
		if (VERBOSE(V_EXPR))
			fprintf(stderr, "  TERNARY type=%c\n", t);
#endif
		e = alloc();
		e->op = QUES;
		e->width = t;
		e->use = use;
		e->left = readexpr();
		{
			/*
			 * One read per statement.  These are two arguments to
			 * one call, and C does not say which order arguments
			 * are evaluated in - this compiler is built by one that
			 * takes them right to left, so the else arm was read
			 * out of the stream first and the two arms came back
			 * swapped.  Every ternary took the wrong branch.
			 */
			Expr *then, *els;

			then = readexpr();
			els = readexpr();
			e->right = mkbinary(TERNBRANCH, t, then, els);
		}
		return e;

	case BEGIN:
		n = read1();
#ifdef DEBUG
		if (VERBOSE(V_EXPR))
			fprintf(stderr, "  INITLIST (BEGIN) n=%d\n", n);
#endif
		e = alloc();
		e->op = INITLIST;
		e->width = 's';
		args = NULL;
		for (i = 0; i < n; i++) {
			arg = readexpr();
			if (!args)
				args = arg;
			else
				args = mkbinary(COMMA, 's', args, arg);
		}
		e->left = args;
		read1();
		return e;

	case LBRACK:
		t = read1();
		n = read1();
#ifdef DEBUG
		if (VERBOSE(V_EXPR))
			fprintf(stderr, "  INITLIST (LBRACK) type=%c n=%d\n", t, n);
#endif
		e = alloc();
		e->op = INITLIST;
		e->width = t;
		args = NULL;
		for (i = 0; i < n; i++) {
			arg = readexpr();
			if (!args)
				args = arg;
			else
				args = mkbinary(COMMA, t, args, arg);
		}
		e->left = args;
		read1();
		return e;

	default:
		t = read1();
		use = read1();
#ifdef DEBUG
		if (VERBOSE(V_EXPR))
			fprintf(stderr, "  OP %d type=%c binary=%d\n", op, t, isbinary(op));
#endif
		e = readexpr();
		if (isbinary(op)) {
			rhs = readexpr();
			e = mkbinary(op, t, e, rhs);
		} else {
			e = mkunary(op, t, e);
		}
		e->use = use;
		return e;
	}
}

#ifdef DEBUG

#include "format.h"

char *
destName(int d)
{
	switch (d) {
	case DEST_FLAGS: return "/f";
	case DEST_VALUE: return "/v";
	case DEST_STACK: return "/s";
	default: return "";
	}
}

void
dumpnode(Expr *e)
{
	char buf[64];
	Expr *n;

	if (!e) {
		out("_");
		return;
	}

	switch (e->op) {
	case NUMBER:
		sprintf(buf, "%ld:%s%s", e->u.val, widthName(e->width),
		        destName(e->dest));
		out(buf);
		if (e->regs) { sprintf(buf, "#%d", e->regs); out(buf); }
		if (e->tgt) { sprintf(buf, "->%s", regName(e->tgt)); out(buf); }
		return;
	case SYM:
		out("$");
		out(symname(namekind(e), e->u.name));
		return;
	case LOCALVAR:
		sprintf(buf, "(LOCALVAR:%s%s %s%+d", widthName(e->width),
		        destName(e->dest),
		        regName(e->u.var.reg ? e->u.var.reg : R_IY),
		        (int)e->u.var.off);
		out(buf);
		if (e->regs) { sprintf(buf, "#%d", e->regs); out(buf); }
		if (e->tgt) { sprintf(buf, "->%s", regName(e->tgt)); out(buf); }
		out(")");
		return;
	case REGVAR:
		sprintf(buf, "(REGVAR:%s%s %s", widthName(e->width),
		        destName(e->dest), regName(e->u.var.reg));
		out(buf);
		if (e->regs) { sprintf(buf, "#%d", e->regs); out(buf); }
		if (e->tgt) { sprintf(buf, "->%s", regName(e->tgt)); out(buf); }
		out(")");
		return;
	case INDEX:
		sprintf(buf, "(INDEX:%s%s %s%+d", widthName(e->width),
		        destName(e->dest), regName(e->u.var.reg),
		        (int)e->u.var.off);
		out(buf);
		if (e->regs) { sprintf(buf, "#%d", e->regs); out(buf); }
		if (e->tgt) { sprintf(buf, "->%s", regName(e->tgt)); out(buf); }
		out(")");
		return;
	case CALL:
		sprintf(buf, "(CALL:%s%s/%d", widthName(e->width),
		        destName(e->dest), e->u.call.argc);
		out(buf);
		if (e->regs) { sprintf(buf, "#%d", e->regs); out(buf); }
		if (e->tgt) { sprintf(buf, "->%s", regName(e->tgt)); out(buf); }
		out(" ");
		dumpnode(e->left);
		/* args are wrapped in ARGNODE, linked via right */
		for (n = e->right; n && n->op == ARGNODE; n = n->right) {
			out(" ");
			dumpnode(n->left);
		}
		out(")");
		return;
	case PREINC:
	case POSTINC:
	case PREDEC:
	case POSTDEC:
		sprintf(buf, "(%s:%s%s/%d", opName(e->op), widthName(e->width),
		        destName(e->dest), e->u.incdec.amt);
		out(buf);
		if (e->regs) { sprintf(buf, "#%d", e->regs); out(buf); }
		if (e->tgt) { sprintf(buf, "->%s", regName(e->tgt)); out(buf); }
		out(" ");
		dumpnode(e->left);
		out(")");
		return;
	case BFEXTRACT:
		sprintf(buf, "(BFEXT %d:%d ", e->u.bf.off, e->u.bf.wid);
		out(buf);
		dumpnode(e->left);
		out(")");
		return;
	case BFASSIGN:
		sprintf(buf, "(BFSET %d:%d ", e->u.bf.off, e->u.bf.wid);
		out(buf);
		dumpnode(e->left);
		out(" ");
		dumpnode(e->right);
		out(")");
		return;
	case SYMREF:
		sprintf(buf, "(SYMREF%s%s %s%+d", widthName(e->width),
		        destName(e->dest), symname(namekind(e), e->u.symref.name),
		        e->u.symref.off);
		out(buf);
		if (e->regs) { sprintf(buf, "#%d", e->regs); out(buf); }
		if (e->tgt) { sprintf(buf, "->%s", regName(e->tgt)); out(buf); }
		out(")");
		return;
	case CODE:
		sprintf(buf, "(CODE:%s%s @%s", widthName(e->width),
		        destName(e->dest), regName(e->u.var.reg));
		out(buf);
		if (e->regs) { sprintf(buf, "#%d", e->regs); out(buf); }
		if (e->tgt) { sprintf(buf, "->%s", regName(e->tgt)); out(buf); }
		out(")");
		return;
	case INHL:
		sprintf(buf, "(HL:%s%s", widthName(e->width), destName(e->dest));
		out(buf);
		if (e->regs) { sprintf(buf, "#%d", e->regs); out(buf); }
		if (e->tgt) { sprintf(buf, "->%s", regName(e->tgt)); out(buf); }
		out(")");
		return;
	case INDE:
		sprintf(buf, "(DE:%s%s", widthName(e->width), destName(e->dest));
		out(buf);
		if (e->regs) { sprintf(buf, "#%d", e->regs); out(buf); }
		if (e->tgt) { sprintf(buf, "->%s", regName(e->tgt)); out(buf); }
		out(")");
		return;
	case INBC:
		sprintf(buf, "(BC:%s%s", widthName(e->width), destName(e->dest));
		out(buf);
		if (e->regs) { sprintf(buf, "#%d", e->regs); out(buf); }
		if (e->tgt) { sprintf(buf, "->%s", regName(e->tgt)); out(buf); }
		out(")");
		return;
	case INA:
		sprintf(buf, "(A:%s%s", widthName(e->width), destName(e->dest));
		out(buf);
		if (e->regs) { sprintf(buf, "#%d", e->regs); out(buf); }
		if (e->tgt) { sprintf(buf, "->%s", regName(e->tgt)); out(buf); }
		out(")");
		return;
	case INE:
		sprintf(buf, "(E:%s%s", widthName(e->width), destName(e->dest));
		out(buf);
		if (e->regs) { sprintf(buf, "#%d", e->regs); out(buf); }
		if (e->tgt) { sprintf(buf, "->%s", regName(e->tgt)); out(buf); }
		out(")");
		return;
	case QUES:
		sprintf(buf, "(?:%s%s", widthName(e->width), destName(e->dest));
		out(buf);
		if (e->regs) { sprintf(buf, "#%d", e->regs); out(buf); }
		if (e->tgt) { sprintf(buf, "->%s", regName(e->tgt)); out(buf); }
		out(" ");
		dumpnode(e->left);
		out(" ");
		dumpnode(e->right->left);
		out(" ");
		dumpnode(e->right->right);
		out(")");
		return;
	}

	/* regular unary/binary ops */
	out("(");
	out(opName(e->op));
	out(":");
	out(widthName(e->width));
	out(destName(e->dest));
	if (e->regs) {
		sprintf(buf, "#%d", e->regs);
		out(buf);
	}
	if (e->tgt) {
		sprintf(buf, "->%s", regName(e->tgt));
		out(buf);
	}
	out(" ");
	dumpnode(e->left);
	if (e->right) {
		out(" ");
		dumpnode(e->right);
	}
	out(")");
}

void
dumpexpr(Expr *e)
{
	out("; ");
	dumpnode(e);
	out("\n");
}

#endif

/* vim: set tabstop=4 shiftwidth=4 noexpandtab: */
