/*
 * match.c - the rule pattern matcher.
 *
 * Split from rewrite.c: the matcher is a closed set of questions -
 * does this node answer to this pattern letter, to this width, with
 * this destination - and the rule engine in rewrite.c does not need
 * its tables in the same translation unit.
 */
#include "pass2.h"
#include "expr.h"
#include "opcodes.h"
#include "rules.h"
#include "lexeme.h"
#include "match.h"
#include "null.h"

static int pnode(unsigned char pat, unsigned char w, Expr *e);

/*
 * Check if expression matches any preserve pattern.
 * Returns 1 if should be preserved (not reduced).
 */
unsigned char
shouldpres(Expr *e)
{
	unsigned char *pp;
	if (!e) return 0;
	for (pp = preserve; *pp; pp++) {
		if (pnode(*pp, 0, e))
			return 1;
	}
	return 0;
}
/*
 * Is n a power of two?  Return its exponent plus one, or 0 if n is not
 * one.  The bias is the point: the exponent of 1 is 0, and the callers
 * read the answer as a boolean, so a plain exponent says no to the mask
 * 1 - which is bit 0, a perfectly good bit to test.  Everything that
 * wants the bit number subtracts the one (the RF_POW2 transform and the
 * SET/RES emitters in lower.c).
 */
#ifdef CCC
/*
 * Native build: the long arrives in HL':HL and the biased answer goes
 * back in A.  Shifting in registers avoids a qshr call per bit; the
 * body only uses E besides the argument and flags, so BC and the index
 * registers survive as the calling convention requires.
 */
asm {
	.text
_ispow2::
	.abi	_ispow2,2
	ld	a,h
	or	l
	exx
	or	h
	or	l
	exx
	ret	z		; n == 0, and A is already 0
	ld	e,1		; exponent+1 for n == 1
isp2loop:
	bit	0,l
	jr	nz,isp2one
	exx
	srl	h
	rr	l
	exx
	rr	h
	rr	l
	inc	e
	jr	isp2loop
isp2one:
	ld	a,l
	cp	1
	jr	nz,isp2fail
	ld	a,h
	or	a
	jr	nz,isp2fail
	exx
	ld	a,h
	or	l
	exx
	jr	nz,isp2fail
	ld	a,e
	ret
isp2fail:
	xor	a
	ret
}
#else
unsigned char
ispow2(unsigned long n)
{
	int i;
	/*
	 * Host build: divide down rather than shift up: a constant shifted
	 * by the loop counter has twice now found untested corners of this
	 * compiler's own shift lowering, and this predicate must agree
	 * between the host build and the self-hosted one before either
	 * can be trusted.  Right shift by constant 1 is the dullest long
	 * operation there is.
	 */
	if (n == 0) return 0;
	for (i = 1; n != 1; i++) {
		if (n & 1)
			return 0;
		n >>= 1;
	}
	return i;
}
#endif
/*
 * Match pattern byte against expression
 */
static int
opmatch(unsigned char pat, Expr *e)
{
	/* indexed by pat-238: P_MUL40 (238) up through P_MUL3 (250) */
	static unsigned char multab[] = {
		40, 24, 20, 15, 14, 12, 11, 10, 9, 7, 6, 5, 3
	};

	if (pat == P_ANY) return 1;
	if (pat == P_NULL) return e == NULL;
	/*
	 * Every pattern below this line names a node, so say once that
	 * there has to be one.
	 */
	if (!e) return 0;
	if (pat < P_EIGHT) return e->op == pat;
	if (e->op != NUMBER) return 0;
	if (pat == P_NUM) return 1;
	if (pat == P_POS) return (e->u.val & 0x8000) == 0;
	if (pat == P_POW2) return ispow2(e->u.val) > 0;
	if (pat == P_ZERO) return e->u.val == 0;
	if (pat == P_SMALL) return e->u.val >= 1 && e->u.val <= 4;
	if (pat == P_EIGHT) return e->u.val == 8;
	if (pat >= P_MUL40 && pat <= P_MUL3)
		return e->u.val == multab[pat-238];
	return 0;
}

/*
 * Does one node answer to a pattern letter, and to a width if the
 * pattern named one?
 *
 * A missing node passes the width test and fails a dest test, which is
 * what the string form did when it walked off the end of a tree: the
 * width comparison was guarded by the node existing and the dest
 * comparisons were not.  Kept exactly, because rules rely on both.
 */
static int
pnode(unsigned char pat, unsigned char w, Expr *e)
{
	static char wchar[5] = { 0, 'b', 's', 'l', 'p' };

	if (!opmatch(pat, e))
		return 0;
	if (w && e && (e->width | 0x20) != (wchar[w] | 0x20))
		return 0;
	return 1;
}
/*
 * Match a rule's pattern against a tree.
 *
 * This was a recursive walk over the pattern as it is written -
 * "=(D(H),N):s" - re-reading the punctuation on every attempt against
 * every node, six hundred times a step.  The shape is in the rule now:
 * an operator, up to two operands, at most one level under either.
 */
int
pmatch(struct rule *rp, Expr *e)
{
	unsigned char d, lop, sfx, paths, sub;
	Expr *k;

	sfx = rp->sfx;
	if (!pnode(e->op, SFX_W(sfx), e))
		return 0;
	d = SFX_D(sfx);
	lop = RLOP(rp);
	if (d) {
		if (!e)
			return 0;
		if (d == PD_F && e->dest != DEST_FLAGS)
			return 0;
		if (d == PD_V && e->dest != DEST_VALUE)
			return 0;
		if (d == PD_S && e->dest != DEST_NONE)
			return 0;
	}
	/*
	 * A store whose value is wanted must not match a store that
	 * produces none.  The plain forms say nothing about dest, which
	 * made them match value-context assigns ahead of their V twins -
	 * or in place of twins that did not exist - and the consumer
	 * then read a register the rule never loaded: "gs = *pb = 5"
	 * stored 5 and handed gs the POINTER, sign extended.  Refusing
	 * here either finds the V form further down or leaves the tree
	 * unreduced, and unreduced is a marker instead of a wrong
	 * number.  Transforms (a null template) still match: they
	 * rebuild the tree and the result is matched again.
	 */
	if (e->op == ASSIGN && e->dest == DEST_VALUE &&
	    RDEST(rp) == 0 && rp->asmtpl != NULL)
		return 0;
	if (!lop)
		return 1;
	paths = rp->paths;
	sub = RSUBOP(rp);
	k = e->left;
	if (!pnode(lop, SFX_LW(sfx), k))
		return 0;
	if (!(paths & RP_SUBR) && sub &&
	    !pnode(sub, 0, k ? k->left : (Expr *)0))
		return 0;
	if (!rp->rop)
		return 1;
	k = e->right;
	if (!pnode(rp->rop, 0, k))
		return 0;
	if ((paths & RP_SUBR) && sub &&
	    !pnode(sub, 0, k ? k->left : (Expr *)0))
		return 0;
	return 1;
}
