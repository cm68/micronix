/*
 * AST-writer helpers, split from outast.c so no single translation
 * unit carries both the emitters and their support machinery.
 */

#include "p1null.h"
#include "p1core.h"
#include "lexeme.h"
#include "p1exprdef.h"
#include "p1outh.h"
#include "p1emit.h"
#include "p1type.h"
#include "p1namedef.h"
#include "p1stmt.h"
#include "p1lex.h"

extern struct local *curFuncLocals;

/*
 * Look up a local variable in phase 1's captured locals, to get the
 * frame offset and register decided there.
 *
 * By name is not enough.  Every local of a function is in one list
 * now, so a name declared in a nested block sits beside the one it
 * shadows and both answer to the same string - the L<n> renaming is
 * for what gets emitted, not for what is looked up.  Matching on the
 * name alone returned whichever came first, so
 *
 *	short v; v = 1; { short v; v = 100; } return v;
 *
 * put both of them in the outer one's register.
 *
 * The level and the block say which is which: two variables of the
 * same name cannot be declared in the same block.
 */
struct local *
findInLocals(struct name *want)
{
	struct local *n;
	for (n = curFuncLocals; n; n = n->next) {
		if (n->id == want->id &&
		    n->level == want->level &&
		    n->blkid == want->w.r.blkid)
			return n;
	}
	return NULL;
}

/*
 * Check if expression is a SYM that maps to a REGVAR.
 * Returns the register number if so, 0 otherwise.
 */
char
isRegvar(struct expr *e)
{
	struct name *np;
	struct local *local;
	if (!e || e->op != SYM)
		return 0;
	np = (struct name *)e->var;
	/* a static is never in a register - see canAlloc */
	if (np->level > 1 && !(np->sclass & (SC_EXTERN | SC_STATIC))) {
		local = findInLocals(np);
		return local ? local->reg : np->w.r.reg;
	}
	return 0;
}

/*
 * Does this chain of DEREFs stand on a register variable?
 *
 * The lvalue flag has to ride down the WHOLE spine, not one level:
 * "*(*h)->p = c" with h in a register is three fetches deep, and
 * keeping only the first left its spelling identical to the
 * two-deep "*q->p = c" - pass2 stored one indirection short, at the
 * struct base.  Every DEREF on a register-rooted spine keeps itself,
 * so depth is depth.
 */
char
dchainreg(struct expr *e)
{
	while (e->op == DEREF)
		e = e->left;
	return isRegvar(e);
}

/*
 * Can this subtree be computed in 'size' bytes without changing the
 * low 'size' bytes of its value?
 */
char
candemote(struct expr *e, int size)
{
	if (!e)
		return 1;
	if (e->type->size <= size)
		return 1;
	if (e->op == CONST)
		return 1;
	if (e->op == DEREF) {
		/*
		 * A narrower read takes the low bytes at the object's own
		 * address.  Inside a word they are the ones there, so a
		 * short read a byte wide is still free.
		 *
		 * A long is not: it keeps its HIGH word at the lower address
		 * (QLONG.md, NUXI), so the low half is two bytes along and a
		 * narrow read of one would take the wrong end.  "val & 0xff"
		 * on a long parameter used to come out as ld a,(iy+d) and
		 * now has to load the long and mask it.
		 *
		 * Not for a register variable either - it is emitted as the
		 * whole register, with no addressable low part.
		 */
		if (e->type && e->type->size > 2)
			return 0;
		return !(e->left->op == SYM && isRegvar(e->left));
	}
	switch (e->op) {
	case PLUS:
	case MINUS:
	case AND:
	case OR:
	case XOR:
	case LSHIFT:
	case NEG:
	case NOT:
	case WIDEN:
	case SEXT:
		break;
	default:
		return 0;
	}
	/* a shift count keeps its own width; only the value narrows */
	if (e->op == LSHIFT)
		return candemote(e->left, size);
	return candemote(e->left, size) && candemote(e->right, size);
}

/*
 * Does this expression provably fit in an unsigned byte?  Not the
 * same question as candemote(), which only asks whether the low
 * bytes may be taken: a long compared against zero passes that and
 * compares false one byte wide.  Everything here is exact - an
 * unsigned byte value, a constant that fits one, or a mask or
 * merge of those - so an equality test between two of them means
 * the same thing at either width, whatever the promotions did.
 */
char
bytevalued(struct expr *e)
{
	if (!e)
		return 0;
	if (e->op == CONST)
		return e->v <= 0xffL;
	if (e->op == WIDEN)
		return e->left->type &&
		    e->left->type->size == 1 &&
		    (e->left->type->flags & TF_UNSIGNED);
	if (e->op == AND)
		return bytevalued(e->left) || bytevalued(e->right);
	if (e->op == OR || e->op == XOR)
		return bytevalued(e->left) && bytevalued(e->right);
	return e->type->size == 1 &&
	    (e->type->flags & TF_UNSIGNED);
}

/*
 * Retype a subtree that candemote() has approved.
 */
struct expr *
demote(struct expr *e, struct type *t)
{
	if (!e || e->type->size <= t->size)
		return e;
	/*
	 * A WIDEN or SEXT is there to make its child wider.  Demote it
	 * to a width the child already has and it becomes a conversion
	 * to its own type - which no rule in pass2 matches, so the whole
	 * comparison it sat in emitted a marker and no code:
	 *
	 *	if ((long)uc == 0L)	(EQ:ubyte (WIDEN:ubyte uc) 0:ubyte)
	 *
	 * The byte test above it is right - a ubyte against zero really
	 * is one - and the cast was right when it was built.  It is
	 * demoting the cast along with everything else that leaves the
	 * node behind saying nothing.  Return the child instead: if it
	 * is narrower than the width we settled on, emitOperand puts a
	 * conversion back, at the width the operand is actually read at.
	 */
	if ((e->op == WIDEN || e->op == SEXT) && e->left &&
	    e->left->type->size <= t->size)
		return demote(e->left, t);
	e->type = t;
	if (e->op == CONST) {
		/* truncate to match, so the emitted value fits the width */
		if (t->size == 1)
			e->v &= 0xff;
		else if (t->size == 2)
			e->v &= 0xffff;
		return e;
	}
	if (e->op == DEREF)
		return e;		/* narrower load, address unchanged */
	e->left = demote(e->left, t);
	if (e->op != LSHIFT)
		e->right = demote(e->right, t);
	return e;
}

/*
 * The width an operator actually works at.  For most that is the node
 * type, but a comparison yields int whatever it compared, so its own
 * type says nothing about the operands - they meet at their common
 * width instead.
 */
/*
 * The width an operand's VALUE occupies - an array or function
 * compares as its address, not its extent.  A comparison against a
 * forty-byte array otherwise chose forty as the common width and
 * sign-extended the pointer beside it into a long.
 */
unsigned char
valwidth(struct type *t)
{
	if (!t || isaddr(t))
		return 2;
	return t->size;
}

struct type *
opwidth(struct expr *e)
{
	struct type *lt, *rt;
	struct expr *u;

	if (e->op != EQ && e->op != NEQ && e->op != LT &&
	    e->op != GT && e->op != LE && e->op != GE)
		return e->type;
	if (!e->left)
		return e->type;
	if (!e->right)
		return e->left->type;
	lt = e->left->type;
	rt = e->right->type;
	/*
	 * A byte against a byte of the other signedness is ambiguous at
	 * byte width, and the ordered comparison comes out backwards: a
	 * constant 128..255 is typed uchar, and as a signed byte that is
	 * negative, so "c < 128" reads "c < -128" and is false for every
	 * non-negative c.  C promotes both to int; follow it unless the
	 * unsigned side is a constant below 128, whose sign bit is clear
	 * and which therefore reads the same either way.
	 */
	if (valwidth(lt) == 1 && valwidth(rt) == 1 &&
	    (lt->flags & TF_UNSIGNED) != (rt->flags & TF_UNSIGNED)) {
		u = (e->right->type->flags & TF_UNSIGNED) ?
		    e->right : e->left;
		if (!(u->op == CONST && u->v < 128))
			return inttype;
	}
	return valwidth(lt) >= valwidth(rt) ? lt : rt;
}

/*
 * Get size suffix for memory operations based on type
 * Returns: 'b' (byte), 's' (short/int), 'l' (long),
 * 'f' (float), 'd' (double), 'v' (void)
 * Uppercase B/S/L for unsigned types
 * Pointers use 's' since they're 16-bit on Z80
 */
char
typeSfx(struct type *t)
{
	char c;
	if (!t)
		return 's';  /* default to short */

	if (isaddr(t))
		return 's';  /* address-valued: 16 bits, whatever the extent */

	/* Check primitive types by size */
	if (t->size == 0)
		return 'v';  /* void */
	c = 's';  /* short/int, and default */
	if (t->size == 1)
		c = 'b';  /* char/byte */
	else if (t->size == 4)
		c = 'l';  /* long */

	/* Uppercase for unsigned */
	if (t->flags & TF_UNSIGNED)
		c = c - 'a' + 'A';
	return c;
}

void emitExpr(struct expr *e);  /* forward decl */

/*
 * Count intermediate labels needed for short-circuit && and || in condition.
 * Each && or || that's not at the top of its kind needs a label.
 */
int
cntCondLbls(struct expr *e)
{
	unsigned char cnt = 0;
	if (!e) return 0;
	/* Count in children first */
	cnt += cntCondLbls(e->left);
	cnt += cntCondLbls(e->right);
	/* && and || each need one label for short-circuit */
	if (e->op >= LAND && e->op <= LOR)
		cnt++;
	return cnt;
}



/* moved from outast.c */
/*
 * Helper: emit child expression (if non-null)
 */
void
emitChild(struct expr *e)
{
	if (e)
		emitExpr(e);
}
/*
 * pass2 takes the signedness of a comparison from its operands' width
 * letters, and an address arrives there as a plain sixteen bit integer
 * - a signed one, because pointers have no type of their own that far
 * down.  Two addresses either side of 0x8000 then compare backwards.
 *
 * Only the comparison needs saying: a store or a load of an address
 * does not care which way it would have been signed, and retyping
 * those would just miss the rules that already match them.  So the
 * ordered comparisons retype their own operands here, and nothing else
 * changes.  See SIGNEDPOINTER.
 */
void
cmpunsigned(struct expr *e)
{
	if (e && isaddr(e->type))
		e->type = ushorttype;
}
/*
 * Does evaluating this subtree do anything besides produce a value?
 *
 * Asked of an lvalue that is about to be emitted a second time, so
 * the question is whether reading it twice is the same as reading it
 * once.  Anything that steps a variable, stores, or calls out is not,
 * and the answer has to be yes for the whole subtree - the address in
 * "*p++" is a plain DEREF at the top with the step underneath it.
 */
char
sideeffect(struct expr *e)
{
	if (!e)
		return 0;
	if (e->op == INCR || e->op == DECR || e->op == CALL ||
	    e->op == BFASSIGN || isasgn(e->op))
		return 1;
	return sideeffect(e->left) || sideeffect(e->right);
}
