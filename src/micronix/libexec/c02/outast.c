/*
 * AST serialization for second pass - binary format
 */
#include "p1null.h"
#include "p1core.h"
#include "lexeme.h"
#include "astuse.h"
#include "p1expr.h"
#include "p1type.h"
#include "p1namedef.h"
#include "p1stmt.h"
#include "p1lex.h"
#include "p1outh.h"

/* Forward declarations */
extern int analyzeFunc(struct name *func);  /* regalloc.c */
extern int frameSaveBase;                   /* regalloc.c */
extern unsigned short intern(char *name);   /* util.c */

/*
 * The name kinds a SYM carries.  Only the function-scope static is a
 * compound name (_@func.N) and needs interning; the others are already
 * the unique id, so they ride the 2-byte payload directly and c1 spells
 * them from the kind.  NK_* must match c1's expr.h.
 */
#define NK_GLOBAL   0	/* _@id   global / extern / file-scope static */
#define NK_STATIC   1	/* _@func.N  function-scope static (interned) */
#define NK_LABEL    2	/* L%d */
#define NK_STRING   3	/* str%d */
#define NK_LOCAL    4	/* @id */

/* Current function's locals from phase 1 - for frm_off/reg lookup */
struct local *curFuncLocals = NULL;

/*
 * The function being emitted, for naming its statics.  A static in a
 * function is qualified by the function it is in - that is what makes
 * it unique inside the file, and it is what the source says about it.
 */
unsigned short curFuncId = 0;

/*
 * Set while emitting the lvalue of an assignment, and consumed by the
 * first node emitted after that - see the DEREF case in emitExpr.
 */
static char inLvalue;




static void
emitLvalue(struct expr *left)
{
	inLvalue = 1;
	emitChild(left);
}

static void
emitSym(unsigned char k, unsigned short id)
{
	emit1(SYM);
	emit1(k);
	emit2(id);
}

static unsigned char
use_home(struct type *t)
{
	if (!t || t->size == 0)
		return AST_RES_NONE;
	if (isaddr(t))
		return AST_USE_HL | AST_RES_HL;
	if (t->size == 1)
		return AST_USE_A | AST_RES_A;
	return AST_USE_HL | AST_RES_HL;
}

static unsigned char
use_result_only(struct type *t)
{
	return (unsigned char)(use_home(t) & AST_RES_MASK);
}

static unsigned char
isconst(struct expr *e)
{
	return e && e->op == CONST;
}

static unsigned char
pow2const(struct expr *e)
{
	unsigned long v;

	if (!e || e->op != CONST)
		return 0;
	v = e->v;
	return v > 0 && (v & (v - 1)) == 0;
}

static unsigned char
isbcregvalue(struct expr *e)
{
	char r;

	if (!e)
		return 0;
	if (e->op == SYM) {
		r = isRegvar(e);
		return r == REG_BC || r == REG_B || r == REG_C;
	}
	if (e->op == DEREF)
		return isbcregvalue(e->left);
	return 0;
}

/*
 * A frame slot beyond the (iy+d) window is an address the tree has
 * to form with 16-bit arithmetic, which takes both HL and DE.  A
 * nearer slot stays an addressing mode and writes no register of
 * its own, so only the far case adds clobbers.
 */
static unsigned char
sym_use(struct expr *e)
{
	struct name *np;
	struct local *local;
	char reg;
	short off;

	if (!e || e->op != SYM)
		return 0;
	np = (struct name *)e->var;
	if (np->level <= 1 ||
	    (np->sclass & (SC_EXTERN | SC_STATIC)))
		return 0;
	local = findInLocals(np);
	reg = local ? local->reg : np->w.r.reg;
	off = local ? local->frm_off : np->w.r.frm_off;
	if (!reg && (off < -126 || off > 124))
		return AST_USE_HL | AST_USE_DE;
	return 0;
}

/*
 * Can CPW's memory modes name this operand's address?  Only what CPW
 * can actually spell: absolute addresses and (ix+d)/(iy+d) through a
 * pointer in an index register.  A frame slot is SP-relative on the
 * Z280 and CPW has no SP mode, and a pointer kept in memory is a
 * second fetch CPW cannot do.
 */
static int
cpw_abssym(struct expr *e)
{
	struct name *np;

	if (!e || e->op != SYM || isRegvar(e))
		return 0;
	np = (struct name *)e->var;
	return np->level <= 1 || (np->sclass & (SC_EXTERN | SC_STATIC));
}

static int
cpw_ptrreg(struct expr *e)
{
	char r;

	if (!e || e->op != SYM)
		return 0;
	r = isRegvar(e);
	return r == REG_IX || r == REG_IY;
}

static int
cpwaddr_ast(struct expr *a)
{
	if (!a)
		return 0;
	if (a->op == SYM)
		return cpw_abssym(a);
	if (a->op == CONST)
		return 1;
	/* *p with p in IX/IY: the value of p is DEREF(DEREF(SYM p)) */
	if (a->op == DEREF && a->left && a->left->op == SYM)
		return cpw_ptrreg(a->left);
	/* a global with an offset, or a member through a register pointer */
	if (a->op == PLUS || a->op == MINUS) {
		if (!a->left || !a->right || a->right->op != CONST)
			return 0;
		if (a->left->op == SYM)
			return cpw_abssym(a->left) || cpw_ptrreg(a->left);
		if (a->left->op == DEREF && a->left->left &&
		    a->left->left->op == SYM)
			return cpw_ptrreg(a->left->left);
	}
	return 0;
}

static int
cpwmem_ast(struct expr *e)
{
	return e && e->op == DEREF && cpwaddr_ast(e->left);
}

/*
 * A word comparison whose right operand CPW can read from memory.
 * GT/GE are swapped to LT/LE the way emitExpr swaps them, and ordered
 * pointer comparisons become unsigned there too, so this matches what
 * c1 will be handed.
 */
static int
cpwcmp_ast(struct expr *e)
{
	struct expr *l, *r;
	unsigned char op;

	if (!e || !e->left || !e->right)
		return 0;
	op = e->op;
	l = e->left;
	r = e->right;
	if (op == GT || op == GE) {
		struct expr *t = l;

		l = r;
		r = t;
		op = op == GT ? LT : LE;
	}
	/*
	 * c1 moves constants to the right before lowering.  When that puts
	 * the memory operand on the left, the comparison becomes an
	 * immediate one and never uses CPW's memory mode, so follow the
	 * same move here instead of claiming DE is free for a form c1
	 * will not emit.
	 */
	if (l->op == CONST && r->op != CONST) {
		struct expr *t = l;

		l = r;
		r = t;
		if (op == LT)
			op = GT;
		else if (op == LE)
			op = GE;
		else if (op == GT)
			op = LT;
		else if (op == GE)
			op = LE;
	}
	if (op != EQ && op != NEQ && op != LT && op != LE && op != GT &&
	    op != GE)
		return 0;
	if (!l->type || !r->type || l->type->size != 2 || r->type->size != 2)
		return 0;
	if (!cpwmem_ast(r))
		return 0;
	if (op == EQ || op == NEQ)
		return 1;
	return isaddr(l->type) || (l->type->flags & TF_UNSIGNED);
}

/*
 * What registers evaluating this expression may write, and where its
 * result naturally lands.  c0 knows the source shape and width; emit
 * this byte after every expression's type suffix so c1 does not have
 * to rediscover it while lowering.  Unknown shapes stay conservative.
 */
static unsigned char
expr_use(struct expr *e)
{
	unsigned char u, l, r;

	if (!e)
		return AST_USE_UNKNOWN;
	switch (e->op) {
	case SYM:
		return sym_use(e);
	case CONST:
	case STRING:
		return AST_RES_NONE;
	case DEREF:
		u = expr_use(e->left);
		return (unsigned char)((u & AST_USE_CLOB) | use_home(e->type));
	case NARROW:
	case WIDEN:
	case SEXT:
		u = expr_use(e->left);
		return (unsigned char)((u & AST_USE_CLOB) | use_home(e->type));
	case BANG:
	case NEG:
	case NOT:
		u = expr_use(e->left);
		if (e->op == BANG)
			return (unsigned char)((u & AST_USE_CLOB) |
			    AST_USE_A | AST_RES_A);
		return (unsigned char)((u & AST_USE_CLOB) |
		    use_home(e->type));
	case CALL:
		return (unsigned char)(AST_USE_HL | AST_USE_DE |
		    AST_USE_A | use_result_only(e->type));
	case COMMA:
		l = expr_use(e->left);
		r = expr_use(e->right);
		return (unsigned char)(((l | r) & AST_USE_CLOB) |
		    (r & AST_RES_MASK));
	case ASSIGN:
		l = expr_use(e->left);
		r = expr_use(e->right);
		return (unsigned char)(((l | r) & AST_USE_CLOB) |
		    use_home(e->type));
	case RSHIFT:
	case LSHIFT:
	case URSHIFT:
		l = expr_use(e->left);
		r = expr_use(e->right);
		u = (unsigned char)((l | r) & AST_USE_CLOB);
		if (!(e->right && e->right->op == CONST &&
		    e->type && e->type->size < 4))
			u |= AST_USE_DE;
		return (unsigned char)(u | use_home(e->type));
	case PLUS:
	case MINUS:
		l = expr_use(e->left);
		r = expr_use(e->right);
		u = (unsigned char)((l | r) & AST_USE_CLOB);
		/*
		 * Only the immediate inc/dec forms for a small step avoid DE.
		 * Anything else - including a pointer plus a larger offset -
		 * loads the constant into DE and adds or subtracts the pair.
		 * Byte arithmetic stays in A and is immediate all the way.
		 * A constant on the left of PLUS is swapped right by c1, so
		 * the same test covers it.
		 */
		/*
		 * Z280 LDA adds or subtracts an immediate in place without
		 * touching DE.  The Z80 split between small and large constants
		 * is not needed here; subtraction still has to exclude a BC
		 * register value, whose rule uses DE.  Pointer registers in
		 * IX/IY use LDA as well, so only BC is excluded.
		 */
		if (!(e->type &&
		    ((e->type->size == 1 &&
		      (isconst(e->right) ||
		       (e->op == PLUS && isconst(e->left)))) ||
		     (e->type->size == 2 &&
		      ((e->op == PLUS &&
			(isconst(e->right) || isconst(e->left))) ||
		       (e->op == MINUS && isconst(e->right) &&
			!isbcregvalue(e->left)))))))
			u |= AST_USE_DE;
		/* The same shapes are one-register LDA operations in c1. */
		if (e->type && e->type->size == 2 &&
		    ((e->op == PLUS &&
		      (isconst(e->right) || isconst(e->left))) ||
		     (e->op == MINUS && isconst(e->right) &&
		      !isbcregvalue(e->left))))
			u |= AST_USE_IMM;
		return (unsigned char)(u | use_home(e->type));
	case STAR:
	case TIMES:
		l = expr_use(e->left);
		r = expr_use(e->right);
		u = (unsigned char)((l | r) & AST_USE_CLOB);
		/*
		 * A power of two becomes a shift by that log, and the word
		 * shift repeats add hl,hl - no DE either way.  c1 swaps a
		 * constant left operand to the right.
		 */
		if (!(e->type && !isaddr(e->type) && e->type->size == 2 &&
		    (pow2const(e->right) || pow2const(e->left))))
			u |= AST_USE_DE;
		return (unsigned char)(u | use_home(e->type));
	case DIV:
	case MOD:
		l = expr_use(e->left);
		r = expr_use(e->right);
		u = (unsigned char)((l | r) & AST_USE_CLOB);
		if (!(e->type && !isaddr(e->type) && e->type->size == 1 &&
		    isconst(e->right)))
			u |= AST_USE_DE;
		return (unsigned char)(u | use_home(e->type));
	case AND:
	case OR:
	case XOR:
		l = expr_use(e->left);
		r = expr_use(e->right);
		u = (unsigned char)((l | r) & AST_USE_CLOB);
		/*
		 * Word bitwise ops against a constant work a byte at a time
		 * through A and HL, so neither needs DE; other rvalues go
		 * through HL/DE.  Commutative, so either side may hold the
		 * constant.
		 */
		if (!(e->type && !isaddr(e->type) &&
		    (e->type->size == 1 || e->type->size == 2) &&
		    (isconst(e->right) || isconst(e->left))))
			u |= AST_USE_DE;
		return (unsigned char)(u | use_home(e->type));
	case PLUSEQ:
	case SUBEQ:
	case MULTEQ:
	case DIVEQ:
	case MODEQ:
	case RSHIFTEQ:
	case LSHIFTEQ:
	case ANDEQ:
	case OREQ:
	case XOREQ:
		l = expr_use(e->left);
		r = expr_use(e->right);
		return (unsigned char)(((l | r) & AST_USE_CLOB) |
		    AST_USE_HL | AST_USE_DE | use_home(e->type));
	case INCR:
	case DECR:
		u = (unsigned char)(expr_use(e->left) & AST_USE_CLOB);
		if (e->left && e->left->op == DEREF)
			u |= AST_USE_HL | AST_USE_DE;
		else
			u |= AST_USE_HL;
		if (e->left && e->left->op == SYM && e->type &&
		    e->type->size == 2) {
			char r = isRegvar(e->left);

			/* A struct pointer step is LDA IX/IY,(IX/IY+dd). */
			if (r == REG_IX || r == REG_IY)
				u |= AST_USE_IMM;
		}
		return (unsigned char)(u | use_home(e->type));
	case LAND:
	case LOR:
		l = expr_use(e->left);
		r = expr_use(e->right);
		return (unsigned char)(((l | r) & AST_USE_CLOB) |
		    AST_USE_A | AST_RES_A);
	case QUES:
		l = expr_use(e->left);
		r = expr_use(e->right);
		return (unsigned char)(((l | r) & AST_USE_CLOB) |
		    use_home(e->type));
	case GT:
	case GE:
	case LT:
	case LE:
	case EQ:
	case NEQ:
		l = expr_use(e->left);
		r = expr_use(e->right);
		u = (unsigned char)((l | r) & AST_USE_CLOB);
		/*
		 * Byte comparisons live in A, with the right byte in E
		 * unless it is a constant (cp n) or a byte register
		 * home (cp b/c).  Neither case needs HL, and only the
		 * non-immediate/non-home form touches DE.
		 */
		if (e->left && e->right && e->left->type &&
		    e->right->type && !isaddr(e->left->type) &&
		    !isaddr(e->right->type) &&
		    e->left->type->size == 1 &&
		    e->right->type->size == 1) {
			u |= AST_USE_A | AST_RES_A;
			if (e->right->op != CONST &&
			    !(e->right->op == SYM &&
			      isRegvar(e->right)))
				u |= AST_USE_DE;
			return (unsigned char)u;
		}
		/*
		 * Signed word comparisons against zero use only the sign
		 * or zero test in A/HL; unsigned ones fall to the sbc
		 * form and still need DE.  EQ/NEQ value results need DE
		 * too, so only the ordered signed-zero shapes drop it.
		 */
		if (e->op == LT || e->op == LE || e->op == GT ||
		    e->op == GE) {
			struct expr *v;
			struct type *t;

			v = e->right;
			t = e->left ? e->left->type : 0;
			if (v && v->op == CONST && v->v == 0) {
				/* left is the non-constant operand */
			} else if (e->left && e->left->op == CONST &&
			    e->left->v == 0) {
				v = e->left;
				t = e->right ? e->right->type : 0;
			} else
				v = 0;
			if (v && t && !isaddr(t) && t->size == 2 &&
			    !(t->flags & TF_UNSIGNED)) {
				u |= AST_USE_A | AST_RES_A;
				return (unsigned char)u;
			}
		}
		/*
		 * CPW can read the right operand straight from memory, so
		 * this comparison needs neither DE nor the right operand's
		 * own load; only the left side and the flag result cost
		 * registers.  c1 makes the same decision and emits the
		 * memory form, so the use byte has to agree with it.
		 */
		if (cpwcmp_ast(e)) {
			struct expr *el = e->left;

			if (e->op == GT || e->op == GE)
				el = e->right;
			l = expr_use(el);
			return (unsigned char)((l & AST_USE_CLOB) |
			    AST_USE_HL | AST_USE_A | AST_RES_A);
		}
		return (unsigned char)(u | AST_USE_HL |
		    AST_USE_DE | AST_USE_A | AST_RES_A);
	case BFEXTRACT:
	case BFASSIGN:
		return (unsigned char)(AST_USE_HL | AST_USE_DE |
		    AST_USE_A | use_result_only(e->type));
	}
	return AST_USE_UNKNOWN;
}

void
emitOT(unsigned char op, struct type *t, unsigned char use)
{
	emit1(op);
	emit1(typeSfx(t));
	emit1(use);
}

/*
 * Emit an operand of an operator that works at width t, widening it
 * first if it is narrower.  Signed sources sign-extend and unsigned
 * ones zero-extend, which is precisely why the tree has to carry the
 * conversion rather than leaving pass2 to guess: the instructions
 * differ, and the node type is the only thing that knows which.
 */
void
emitOperand(struct expr *e, struct type *t)
{
	unsigned char u;

	if (!e)
		return;
	/*
	 * Pointers, arrays, and functions keep their width: their value
	 * is an address, whatever their element size says.  An array
	 * member returned from a function otherwise picked up a SEXT of
	 * its first element's width, and pass2 dutifully loaded the two
	 * bytes the address pointed at instead of the address - which is
	 * how cpp's intern() returned the spelling's first characters as
	 * the canonical pointer.
	 */
	if (t && e->type->size < t->size &&
	    !isaddr(e->type)) {
		if (e->op == CONST) {
			/*
			 * A constant is the same value at any width, so it
			 * just gets the wider type - wrapping it would break
			 * every rule that wants a literal operand.
			 */
			e->type = t;
		} else {
			u = (unsigned char)((expr_use(e) & AST_USE_CLOB) |
			    use_home(t));
			emitOT((e->type->flags & TF_UNSIGNED) ? WIDEN : SEXT,
			    t, u);
		}
	}
	emitExpr(e);
}

/*
 * Emit the right hand side of an assignment, narrowed to what is being
 * assigned to.
 *
 * emitOperand() converts one way only - it widens, and an operand wider
 * than the target was emitted at its own width and left there.  Nothing
 * noticed while the only wide type arrived through a DEREF, because the
 * assignment path narrowed those itself: candemote() said the low bytes
 * were the ones lying at the object's own address and demote() retyped
 * the tree to take them, which costs no code.
 *
 * That stopped being true of a long when the high word moved to the
 * lower address (QLONG.md, NUXI).  The low half is two bytes along, so
 * candemote() refuses now, and with nothing else to catch it
 *
 *	f->_cnt -= roffs;	int -= long
 *	f->_ptr += roffs;	char * += long
 *
 * in libcpm's fseek reached pass2 as a short SUB with a long operand
 * under it.  No rule matches that shape, so no code was emitted for
 * either statement - the compiler said so, but only in a count that
 * the rule-coverage corpus was throwing away.
 *
 * NARROW is the honest spelling and costs nothing: a long is held in
 * HL':HL with its low word in HL, which is where a short already is.
 *
 * This is deliberately not in emitOperand().  That is called on lvalues
 * too, where the node carries the type of the object rather than of a
 * value being converted - "&lv + 2" over a long lv arrives as an INDEX
 * of type long that is really an address, and narrowing it there put a
 * NARROW around addresses in twelve of the runtime tests.
 */
static void
emitAssignRHS(unsigned char op, struct expr *e, struct type *t)
{
	unsigned char u;

	/*
	 * Plain assignment is not the case: pass2 stores a long into a
	 * short by storing the half it wants, and has rules that say so.
	 * It is the ten compound forms that break, because pass2 takes
	 * "a += b" apart into an assignment of "a + b" and that inner
	 * operator is the one left holding operands of two widths.
	 * Narrowing a plain one instead put a NARROW around a long local
	 * that pass2 was reading perfectly well.
	 */
	if (op == ASSIGN)
		return emitOperand(e, t);

	/*
	 * Folded first because the constant may not be one yet - a
	 * character literal arrives as a cast around a number and only
	 * becomes 115 further down, and wrapping that in a NARROW made a
	 * shape with no rule where retyping the literal costs nothing.
	 */
	if (e)
		e = foldTree(e);

	if (e && t && e->type->size > t->size &&
	    !isaddr(e->type)) {
		if (e->op == CONST || (e->flags & E_CONST)) {
			e->type = t;
		} else {
			u = (unsigned char)((expr_use(e) & AST_USE_CLOB) |
			    use_home(t));
			emitOT(NARROW, t, u);
			emitExpr(e);
			return;
		}
	}
	emitOperand(e, t);
}


static void
emitSymRef(struct name *np, struct type *type, unsigned char use)
{
	char fullname[32];

	/*
	 * Local variables: emit LOCALVAR/REGVAR directly.
	 *
	 * Not a static one.  It is inside a function, so its level
	 * is above one, but it is not in the frame: its storage is
	 * emitted with the globals under an S<n> label, which the
	 * name path below produces.
	 */
	if (np->level > 1 && !(np->sclass & (SC_EXTERN | SC_STATIC))) {
		struct local *local = findInLocals(np);
		char reg = local ? local->reg : np->w.r.reg;
		short off = local ? local->frm_off : np->w.r.frm_off;

		use = (unsigned char)(use_result_only(type) |
		    (use & AST_USE_CLOB));
		if (reg) {
			emitOT(REGVAR, type, use);
			emit1(reg);
		} else {
			emitOT(LOCALVAR, type, use);
			emit2((unsigned short)off);
		}
		return;
	}
	/* extern/global/file-static: _@id, the id already unique */
	if ((np->sclass & SC_EXTERN) ||
	    (np->level == 1 && !(np->sclass & SC_STATIC))) {
		emitSym(NK_GLOBAL, np->id);
	} else if (np->sclass & SC_STATIC) {
		if (np->level > 1) {
			staticName(fullname, np->id, curFuncId,
			    np->static_id);
			emitSym(NK_STATIC, intern(fullname));
		} else {
			emitSym(NK_GLOBAL, np->id);
		}
	} else if (np->static_id) {
		emitSym(NK_LABEL, np->static_id - 1);
	} else {
		emitSym(NK_LOCAL, np->id);
	}
}

/*
 * Output an expression in paren-free format
 * Constants: just the value (hex with dot)
 * Symbols: $name
 * Binary ops: op width left right
 * Unary ops: op width operand
 * Memory ops annotated with size: Mb expr, =l lvalue rvalue
 * Empty/null expression: _
 */
void
emitExpr(struct expr *e)
{
	/* Hoisted locals for stack reuse */
	struct name *np;
	struct expr *left, *right, *ep;
	struct type *type;
	unsigned char op, uc, use;
	char cbuf[4], c, lval;
	/*
	 * An argument count and an initializer count fit a byte, and
	 * emit1 writes one byte of them regardless.  An element size
	 * does not: it is what ++ steps a pointer by, the INCR case
	 * below writes it with emit2, and a struct is allowed to be
	 * bigger than 255 bytes.
	 *
	 *	struct buf { struct buf *next, *prev; long block;
	 *		     char data[1024]; };	- 1032 bytes
	 *	for (bp = &bufs[0]; bp < &bufs[n]; bp++)
	 *
	 * stepped bp by 8, which is 1032 with the top of it gone, so
	 * the loop wrote five buffers into the first forty bytes of
	 * the first one and ran off the end of the arena.
	 */
	unsigned short n;

	/* Fold constants before emitting */
	e = foldTree(e);

	if (!e) {
		emit1(AST_EMPTY);
		return;
	}

	op = e->op;
	left = e->left;
	right = e->right;
	type = e->type;
	use = expr_use(e);

	/* consume the lvalue flag: it applies to this node only */
	lval = inLvalue;
	inLvalue = 0;

	switch (op) {
	case CONST:
		emitOT(NUMBER, type, use);
#ifdef CCC
		*(unsigned long *)cbuf = e->v;
		outbytes(astFd, cbuf, 4);
#else
		{
			unsigned long l = e->v;

			cbuf[0] = (l >> 16) & 0xff;
			cbuf[1] = (l >> 24) & 0xff;
			cbuf[2] = l & 0xff;
			cbuf[3] = (l >> 8) & 0xff;
		}
		outbytes(astFd, cbuf, 4);
#endif
		break;

	case SYM:
		emitSymRef((struct name *)e->var, type, use);
		break;

	case STRING:
		/* String literals - reference by name (already emitted in phase 1) */
		np = (struct name *)e->var;
		emitSym(NK_STRING, np->id - SYNTH);
		break;

	case CALL:
		/* Function call: CALL type count func arg1 arg2 ... */
		uc = 0;
		c = typeSfx(type);
		/* Count arguments from the expression tree */
		for (ep = right; ep; ep = ep->next)
			uc++;
		emit1(CALL);
		emit1(c | ((e->flags & E_AARG) ? 0x80 : 0));
		emit1(use);
		emit1(uc);
		emitChild(left);
		for (ep = right; ep; ep = ep->next)
			emitChild(ep);
		break;


	case INCR:
	case DECR:
		/* Increment/decrement operators: emit with increment amount */
		/*
		 * mkIncDec settled the step when the node was built; the
		 * type here may have been rewritten since - see the note
		 * there, and cmpunsigned above.
		 */
		n = e->v;
		c = typeSfx(type);
		if (op == INCR)
			uc = (e->flags & E_POSTFIX) ? POSTINC : PREINC;
		else
			uc = (e->flags & E_POSTFIX) ? POSTDEC : PREDEC;
		emit1(uc);
		emit1(c);
		emit1(use);
		/*
		 * What a step steps is a location, exactly as an assignment's
		 * left side is, so the DEREF case below has to keep itself:
		 * without this "(*p)++" on a register variable dropped the
		 * DEREF and stepped the pointer instead of what it points at.
		 * Clean code, no marker, wrong answer - and at both widths.
		 */
		emitLvalue(left);
		emit2(n);
		break;

	case BFEXTRACT:
	case BFASSIGN:
		/* Bitfield: op offset width type addr [value] */
		np = (struct name *)e->var;
		emit1(op);
		emit1(np ? np->w.m.bitoff : 0);
		emit1(np ? np->w.m.width : 0);
		emit1(np ? typeSfx(np->type) : 's');
		emit1(use);
		emitChild(left);
		if (op == BFASSIGN)
			emitChild(right);
		break;

	case QUES:
		/* Ternary: QUES width cond then else - flatten the COLON node */
		emitOT(QUES, type, use);
		emitChild(left);
		emitChild(right->left);
		emitChild(right->right);
		break;

	case INITLIST:
		/* Nested initializer list - emit contents */
		uc = 0;
		for (ep = left; ep; ep = ep->next)
			uc++;
		emit1(BEGIN);
		emit1(uc);
		for (ep = left; ep; ep = ep->next)
			emitExpr(ep);
		emit1(END);
		break;

	case DEREF:
		/*
		 * DEREF(REGVAR) is just the value - skip the DEREF.
		 *
		 * Not on an assignment's lvalue though.  The assignment
		 * parser already unwrapped one DEREF to get the address, so
		 * what is left says "the register holds the address of the
		 * target".  Dropping it here emits the same REGVAR that
		 * "i = x" on a register variable emits, and pass2 then has no
		 * way to tell "*p = x" from "p = x".
		 */
		if (isRegvar(left) && !lval) {
			/*
			 * Carry this node's type down.  The name underneath
			 * is emitted in place of the DEREF, and it is
			 * emitted with its OWN type - so anything the DEREF
			 * had been relabelled with was thrown away.
			 *
			 * A cast is exactly that relabelling: "(unsigned
			 * int)p" on a register variable rewrites the DEREF
			 * and leaves the name alone, so the cast vanished
			 * and the comparison that followed ran signed.
			 * cpp's own null-pointer guard read a stack address
			 * as negative and took itself out that way.  The
			 * two types are the same whenever nothing was cast,
			 * which is nearly always, so this costs nothing.
			 */
			struct type *save = left->type;

			left->type = type;
			emitExpr(left);
			left->type = save;
			break;
		}
		/*
		 * A store through a pointer that is itself a member load:
		 * "*q->p = c" with p the first member.  The address here
		 * is DEREF(REGVAR) - load the word the register points at
		 * - and the child's DEREF has to survive, because bare
		 * "=(D(V))" is already taken: it is how "*q = c" spells
		 * "the register holds the address".  Without this the
		 * child collapsed to the same REGVAR a plain "*q" emits,
		 * and pass2 stored the character into the pointer member
		 * itself.  stdio's _flsbuf does exactly this - *f->_base
		 * = c - and every 513th byte through a buffered stream
		 * overwrote the buffer pointer's low byte instead of
		 * landing in the buffer.  dchainreg, not isRegvar: the
		 * flag rides the whole spine, so each level's DEREF makes
		 * the same choice and depth survives intact.
		 */
		if (lval && left->op == DEREF && dchainreg(left->left))
			inLvalue = 1;	/* the child DEREF keeps itself */
		/*
		 * Optimize: *++p -> (++p, *p) using comma operator
		 *
		 * The second half has to be the value at p, and that is two
		 * fetches from a variable in memory: read the pointer, then
		 * read what it points at.  One DEREF over the name is only
		 * the first of them - it is how a plain "p" is spelled - so
		 * what came out was "(++p, p)" and the address went on in
		 * place of the value.  Nothing reported it: the tree is
		 * well formed, every node reduces, and pass2 emitted exactly
		 * what it was handed.  v6 ls walks argv with *++argv and got
		 * &argv, printed the bytes of a pointer as a filename, and
		 * then spun in qsort over a list it never filled.
		 *
		 * A register variable is the exception, and the reason is
		 * the one at the top of this case: it has no address, the
		 * value is the register, so "*p" is a single DEREF over it
		 * and this was right for that case all along.
		 *
		 * An lvalue wants the same two fetches, which is not what
		 * you would guess.  "*++p = c" never arrives here - the
		 * assignment parser unwraps it into ASSIGN(PREINC ...) -
		 * but "**++g = c" does, with the outer store unwrapped and
		 * "*++g" left as the address to store through.  That
		 * address is one fetch past the pointer's value, the same
		 * as the rvalue case, so lval is not asked.
		 *
		 * The suffix underneath is always 's': what a step is
		 * applied to is a pointer or an array, and typeSfx calls
		 * everything address-valued 's' whatever it points at.
		 */
		if ((left->op == INCR || left->op == DECR) &&
		    !(left->flags & E_POSTFIX)) {
			emitOT(COMMA, type, use);
			emitExpr(left);
			emitOT(DEREF, type, (unsigned char)
			    ((isRegvar(left->left) ? 0 : AST_USE_HL) |
			    use_home(type)));
			if (!isRegvar(left->left)) {
				emit1(DEREF);
				emit1('s');
				emit1(AST_USE_HL | AST_RES_HL);
			}
			emitExpr(left->left);
			break;
		}
		/* fall through - standard unary */

	case NARROW:
	case WIDEN:
	case SEXT:
	case BANG:
	case NEG:
	case NOT:
		/* Unary operators */
		emitOT(op, type, use);
		/*
		 * Negation and complement are done at the promoted width, so
		 * what they are applied to has to get there too.  emitChild
		 * hands the operand over as it found it, which left the
		 * operator working at a width its operand was not: a byte in
		 * A under a short negation, which no rule names.
		 *
		 * Not "!", whose answer is an int however narrow the thing
		 * tested, and not DEREF, which falls through to here and
		 * whose operand is an address rather than a value.
		 */
		if (op == NEG || op == NOT)
			emitOperand(left, type);
		else
			emitChild(left);
		break;

	case GT:
	case GE:
		/* Normalize GT/GE to LT/LE by swapping operands.  Still has
		 * to convert them: swapping is not a reason to skip the
		 * promotion the comparison would otherwise get. */
		{
			struct type *w = opwidth(e);
			cmpunsigned(left);
			cmpunsigned(right);
			emitOT(op == GT ? LT : LE, type, use);
			emitOperand(right, w);
			emitOperand(left, w);
		}
		break;

	default:
		/*
		 * A chained assignment whose inner target is a dereference:
		 *
		 *	*p = *q = 0;
		 *
		 * pass2 has no rule for an assignment whose value is another
		 * assignment's, when that one stored through a pointer, and
		 * emitted no code at all for the statement - both stores
		 * gone, counted as an expression it could not build.  The
		 * inner target being a plain variable has a rule and is left
		 * alone; this is only the shape that has none.
		 *
		 * Emitted as the comma it is equivalent to, the same way
		 * "*++p" becomes "(++p, *p)" above:
		 *
		 *	(*q = 0, *p = *q)
		 *
		 * Reading the inner target back rather than reusing the
		 * value is what keeps the conversion right: the value of
		 * "y = z" is z converted to y's type, so a narrow y between
		 * two wide ones has to narrow.  Emitting z twice would store
		 * the unconverted value in the outer target.
		 *
		 * It costs a second load, so only where the load can be
		 * repeated, and BOTH halves of the inner assignment have to
		 * be still for that.  The target, because "*p++ = *q++ = 0"
		 * would step q twice.  And the value, because it runs first
		 * and can move the target out from under the re-read:
		 *
		 *	foo = *bar = kee();
		 *
		 * where kee() assigns to bar.  The store goes to the address
		 * bar held, and a re-read of "*bar" afterwards is a read of
		 * somewhere else entirely - so foo would get whatever lives
		 * at the new address instead of what was just stored.
		 *
		 * Neither is rewritten.  They are left exactly as they were
		 * for pass2 to refuse, which is a failed compile and not a
		 * quiet miscompile.
		 */
		/*
		 * A word only, which is to say an int or a pointer.
		 *
		 * The read this puts back has to be one pass2 can build, or
		 * the rewrite trades a shape it cannot build for another
		 * one.  A long lands as a long load through an address in a
		 * register and a byte lands in E, and there is no rule for
		 * either - so "gl = *pl = 7L" and "g1_b = *pb = 5" reduce as
		 * they stand and would stop if this touched them, while
		 * "*p = *q = 7L" and the byte form of it stay unbuilt.  That
		 * is the same trade refused twice, and refusing it leaves
		 * every width no worse than it was.
		 *
		 * The rules to close those two are the other half of this,
		 * and they belong in pass2 - but c1 is over its budget on
		 * both targets, so they wait for room rather than crowd it.
		 */
		if (op == ASSIGN && right && right->op == ASSIGN &&
		    right->left && right->left->op == DEREF &&
		    right->type && right->type->size <= inttype->size &&
		    !sideeffect(right->left) && !sideeffect(right->right)) {
			emitOT(COMMA, type, use);
			emitExpr(right);		/* the inner store */
			emitOT(ASSIGN, type, use);
			emitLvalue(left);
			/*
			 * Reading the inner target back means putting a DEREF
			 * on, not just emitting its node again.  The
			 * assignment parser has already taken one off to
			 * leave an address - what stands there says "the
			 * target is at this address", not "the value at it" -
			 * so emitting it as an operand stored the pointer
			 * itself: "*p = *q = 0" cleared *q and then set *p to
			 * q.  Clean code, no marker, wrong answer.
			 *
			 * The widening is what emitOperand would have done,
			 * done here because the DEREF has to go between it
			 * and the address.
			 */
			if (right->type && type &&
			    right->type->size < type->size &&
			    !isaddr(right->type)) {
				emit1((right->type->flags & TF_UNSIGNED) ?
				    WIDEN : SEXT);
				emit1(typeSfx(type));
				emit1((unsigned char)(AST_USE_HL |
				    use_home(type)));
			}
			emit1(DEREF);
			emit1(typeSfx(right->type));
			emit1((unsigned char)(AST_USE_HL |
			    use_home(right->type)));
			emitExpr(right->left);
			break;
		}
		/* All operators get width suffix */
		emitOT(op, type, use);
		if (isasgn(op)) {
			/*
			 * The result is about to be narrowed to the target, so
			 * compute it narrow where that cannot change the stored
			 * value.  This is the as-if rule standing in for the
			 * integer promotions: C says "c1 + c2" is int
			 * arithmetic, but if it lands in a char only the low
			 * byte was ever observable.
			 */
			if (right && candemote(right, type->size))
				right = demote(right, type);
			/* mark the lvalue so DEREF above knows to keep itself */
			emitLvalue(left);	/* a location, never widened */
			emitAssignRHS(op, right, type);	/* convert to the target */
		} else if (op >= LAND && op <= LOR) {
			/*
			 * The two sides of && and || are each tested against
			 * zero, separately, and short-circuited between - so
			 * there is no common width for them to meet at and
			 * nothing to convert them to.  The node's own type is
			 * uchar, because the answer is 0 or 1, and narrowing
			 * the operands to that drops exactly the bytes the
			 * zero test needs:
			 *
			 *	256 && 1	was false
			 *
			 * and a pointer whose low byte happened to be zero
			 * tested as null.  That last one is how it was found:
			 * cpp's conditional stack is a malloc'd list, and when
			 * the allocation landed on a 0x??00 address every
			 * "#if" in the file leaked its body.
			 */
			emitChild(left);
			emitChild(right);
		} else {
			struct type *w = opwidth(e);
			/* ordered comparisons of addresses go unsigned */
			if (op >= LE && op <= LT) {
				cmpunsigned(left);
				cmpunsigned(right);
			}
			/*
			 * An equality test between two byte-valued
			 * operands is a byte test.  The integer
			 * promotions make it int arithmetic - a byte is
			 * widened, masked sixteen bits wide against a
			 * constant with no high half, and compared with
			 * sbc hl,de - where "and n / cp m" says the same
			 * thing in a third of the bytes.  Equality is the
			 * safe half of this: it does not care which way
			 * either operand would have been signed, so long
			 * as both really fit in the byte.
			 *
			 * bytevalued() asks whether a value provably fits
			 * in an unsigned byte, which is not what
			 * candemote() asks - that one says only that the
			 * low bytes may be taken, and a long against zero
			 * passes it while comparing false as a byte.  The
			 * passes are written in flag tests over storage
			 * classes, type bits and rule flags, so this is
			 * worth better than a kilobyte.
			 */
			if (op >= EQ && op <= NEQ && w->size > 1 &&
			    bytevalued(left) && bytevalued(right))
				w = uchartype;
			/*
			 * emitOperand widens a narrow operand and leaves a wide
			 * one alone, which is right for everything except an
			 * operand wider than the operator itself works at.
			 * "buf[pos + i]" with pos a long adds a long to a
			 * pointer and the sum is a pointer: only the low word
			 * can reach the address, and pass2 has no rule for
			 * adding the two widths together - it emitted nothing.
			 *
			 * So narrow it here, on the same terms the assignment
			 * above narrows what it stores: only where the operator
			 * cannot carry anything down from the bytes being
			 * dropped.
			 */
			if (left->type->size > w->size &&
			    candemote(left, w->size))
				left = demote(left, w);
			if (right && op != LSHIFT && op != RSHIFT &&
			    right->type->size > w->size &&
			    candemote(right, w->size))
				right = demote(right, w);
			emitOperand(left, w);
			/* a shift count is promoted on its own, not to the
			 * width of the value being shifted */
			if (op == LSHIFT || op == RSHIFT)
				emitChild(right);
			else
				emitOperand(right, w);
		}
		break;
	}
}
