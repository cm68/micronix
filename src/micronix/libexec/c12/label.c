/*
 * label.c - Sethi-Ullman labels and target-register assignment.
 *
 * Split from rewrite.c: these walk the finished tree and decide how
 * many registers each node needs and where its result goes.  The rule
 * engine in rewrite.c only calls them through lower.c, so the two
 * halves do not need each other's tables.
 */
#include "pass2.h"
#include "expr.h"
#include "opcodes.h"
#include "lexeme.h"
#include "match.h"
#include "label.h"

unsigned char baseop(unsigned char op);
unsigned char islocdesc(Expr *e);
unsigned char isdestreg(Expr *e);
unsigned char cpwmemcmp(Expr *e);

/*
 * Does the AST demand mark this node as Z280 immediate arithmetic?
 * Synthetic nodes carry AST_USE_UNKNOWN, whose all-ones value would
 * otherwise look like every flag at once.
 */
unsigned char
z280imm(Expr *e)
{
	return e && e->use != AST_USE_UNKNOWN && (e->use & AST_USE_IMM);
}

/*
 * Sethi-Ullman labeling: compute registers needed for each node
 * With only HL and DE available:
 *   0 = already in register (INHL, INDE, some REGVAR)
 *   1 = needs one register
 *   2 = needs both HL and DE
 *   3+ = needs spill to stack
 */
static unsigned char
use_cost(Expr *e)
{
	unsigned char u, c;

	if (!e)
		return 0xff;
	u = e->use;
	if (u == AST_USE_UNKNOWN)
		return 0xff;
	c = u & AST_USE_CLOB;
	if ((c & (AST_USE_HL | AST_USE_DE)) == (AST_USE_HL | AST_USE_DE))
		return 2;
	if (c || (u & AST_RES_MASK))
		return 1;
	return 0;
}

void
label(Expr *e)
{
	unsigned char l, r, uc;

	if (!e) return;

	/* Label children first (post-order) */
	label(e->left);
	label(e->right);

	/*
	 * What the children cost is wanted by most of what follows, and
	 * every case used to fetch it again through the pointer it had
	 * just finished testing.  Once, here.  A child that is not there
	 * costs one: the operand still has to be loaded from somewhere.
	 */
	l = e->left ? e->left->regs : 1;
	r = e->right ? e->right->regs : 1;
	uc = use_cost(e);

	switch (e->op) {
	/* Already in register: 0 */
	case INHL:
	case INDE:
	case INA:
	case INBC:
	case INE:
	case CODE:
		e->regs = 0;
		return;

	/* REGVAR: 0 if HL/DE, 1 if BC/IX (needs move) */
	case REGVAR:
		if (e->u.var.reg == R_HL || e->u.var.reg == R_DE)
			e->regs = 0;
		else
			e->regs = 1;
		return;

	/* A frame slot is a leaf whatever its offset: SR mode takes a
	 * 16-bit displacement, so no address arithmetic is ever needed */
	case LOCALVAR:
		e->regs = 1;
		return;

	/* Leaves that need loading: 1 */
	case NUMBER:
	case SYM:
	case SYMREF:
	case INDEX:
		e->regs = 1;
		return;

	/* BFEXTRACT: the address, then the same shape as a deref */
	case BFEXTRACT:
	/* DEREF: depends on address complexity */
	case DEREF:
		e->regs = l > 1 ? l : 1;
		if (e->op == BFEXTRACT)
			return;
		/*
		 * A load through anything the tree has to work out goes
		 * through HL: the machine has no ld de,(de), so the walk
		 * is HL's whatever register the value was aimed at.  Cost
		 * it like a call, which is bound the same way - the number
		 * is what decides that it goes first, before an operand is
		 * sitting in HL to be clobbered.  "g + *p" reduced g and
		 * then walked p through the register g was in.
		 *
		 * A location descriptor is exempt - the fused load rules
		 * read those in place - and so are the pre-reduced nodes
		 * a driver expansion leaves, and a constant address.
		 */
		if (e->left && !islocdesc(e->left) && !isdestreg(e->left) &&
		    e->left->op != NUMBER && e->regs < 2)
			e->regs = 2;
		return;

	/*
	 * ASSIGN: the rvalue's cost, or the lvalue's if the address
	 * costs more.
	 *
	 * The lvalue really is free when the store names its address -
	 * a global, a register pointer, (ix+d).  It is not free when
	 * the address is arithmetic, and counting it free put the two
	 * in the wrong order:
	 *
	 *	if ((rep->ad2 = p) > reend)
	 *
	 * loaded reend into hl, worked rep->ad2 out on top of it, and
	 * left both sides of the comparison claiming hl - which no rule
	 * builds code for, rightly.  Taking the larger side makes the
	 * assignment outrank the operand beside it, so it goes first
	 * and reend is loaded afterwards, into the register the store
	 * did not want.  DEREF carries the same guard, three cases up.
	 *
	 * It has to come from the child's own label.  Asking about the
	 * address's shape here does not work: label() runs through the
	 * reduction, not once ahead of it, and by the time an ASSIGN is
	 * labeled its address has often reduced to INHL already - which
	 * honestly costs nothing, the work having been done.
	 */
	case BFASSIGN:
	case ASSIGN:
		e->regs = r ? r : 1;
		if (l > e->regs)
			e->regs = l;
		return;

	/*
	 * CALL: the result comes back in HL and nowhere else - the ABI
	 * leaves no choice - so a call cannot be evaluated into DE the
	 * way a loadable operand can.  Costing it two makes two of them
	 * add up to three, which takes the spill path and puts the first
	 * result on the stack instead of letting the second call
	 * overwrite it.
	 */
	case CALL:
		e->regs = 2;
		return;

	/* ARGNODE: each arg independent, pushed to stack */
	case ARGNODE:
		e->regs = l;
		return;

	/*
	 * Short-circuit: sides evaluated separately.  Ternary likewise:
	 * condition, then and else are all separate.
	 *
	 * Separate, but not free.  Each of these evaluates a condition
	 * into hl and branches on it, so whatever an operator above had
	 * already put in hl is gone by the time the answer arrives -
	 * and the answer arrives in hl too.  That is a call's shape,
	 * and it takes a call's cost, which is what says go first:
	 *
	 *	newcol + (state ? ue_width : 0) > sc_width
	 *
	 * loaded newcol into hl, read state into hl on top of it, and
	 * added the ternary to whatever ex de,hl turned up.
	 */
	case LAND:
	case LOR:
	case QUES:
	case TERNBRANCH:
		e->regs = l > r ? l : r;
		if (e->regs < 2)
			e->regs = 2;
		return;

	/* Unary ops: same as child, min 1 */
	case BANG:
	case NEG:
	case NOT:
		e->regs = l ? l : 1;
		if (e->op == NOT && z280imm(e->left) && e->regs < 2)
			e->regs = 2;
		return;

	/*
	 * A step whose rules can only put the answer in HL costs two, the
	 * same as a call and for the same reason.  This number is what
	 * chooses which side is worked out first, and an operand that
	 * cannot be held in DE has to go before whatever is going to sit
	 * there - saying it costs one is how the spill gets avoided by
	 * accident instead of on purpose.
	 *
	 * Costed one, "buf[pos++]" put the array's address in HL and then
	 * the step on top of it, and "i <= ++j" over a register variable
	 * did the same.
	 *
	 * A frame slot is the exception, and the table says so: those
	 * templates write through $t and $T and so land wherever they
	 * were asked to.  Everything else - a global, a register variable
	 * - names l and h outright.
	 *
	 * But the $t/$T forms only step by one.  A step by more than one
	 * - a pointer to anything wider than a byte - has no such rule:
	 * it is lowered to a compound assignment, which loads through HL
	 * whatever register it was asked for.  Costing that two, the same
	 * as the non-frame forms above, stops a parent from leaving its
	 * own operand in HL for the load to walk over.
	 */
	case PREINC:
	case POSTINC:
	case PREDEC:
	case POSTDEC:
		/* A struct pointer step in IX/IY is LDA IX/IY,(IX/IY+dd)
		 * and needs no second register. */
		e->regs = l;
		if (e->regs < 2 &&
		    (e->u.incdec.amt != 1 ||
		     (!z280imm(e) &&
		      e->left->op != LOCALVAR && e->left->op != INDEX)))
			e->regs = 2;
		if (!e->regs)
			e->regs = 1;
		return;

	/*
	 * A pointer register plus a constant is a leaf: it becomes the
	 * (ix+d) or (iy+d) operand of whatever dereferences it, and X
	 * mode takes a 16-bit displacement, so no offset is out of
	 * reach.  Costs what a leaf costs.  (A word variable in BC is
	 * not a pointer register and stays on the Sethi-Ullman rule.)
	 *
	 * Immediate arithmetic on the Z280 is also a one-register
	 * operation: LDA adds or subtracts the literal in HL, so the
	 * literal does not occupy DE and two such operands combine in
	 * two registers rather than three.  The left operand's own
	 * demand is kept; a call or computed load still costs two.
	 */
	case MINUS:
		if (!z280imm(e))
			goto binary;
		/* fall through */
	case PLUS:
		if (z280imm(e) && !(e->left &&
		    (e->left->op == SYM || e->left->op == SYMREF))) {
			e->regs = l ? l : 1;
			return;
		}
		if (e->left && e->left->op == REGVAR &&
		    (e->left->u.var.reg == R_IX ||
		     e->left->u.var.reg == R_IY) &&
		    e->right && e->right->op == NUMBER) {
			e->regs = 1;
			return;
		}
		/* fall through */
	/* Binary ops: Sethi-Ullman formula */
	default:
		/*
		 * A CPW memory comparison leaves its right operand in
		 * memory, so it costs only what the left side does; it
		 * does not need DE and must not be charged for it.
		 */
		if (cpwmemcmp(e)) {
			e->regs = l ? l : 1;
			return;
		}
binary:
		if (l == r)
			e->regs = l + 1;
		else
			e->regs = l > r ? l : r;
		/*
		 * A compound assignment holds the location while it works
		 * out the value, so it needs two whatever its operands cost
		 * - the expansion puts the address in HL and the value in
		 * DE, and the side-effecting form keeps the address on the
		 * stack and uses both on the way back.  Scoring it as one
		 * would let a parent believe a register survives it.
		 */
		if (uc != 0xff && uc > e->regs)
			e->regs = uc;
		if (baseop(e->op) && e->regs < 2)
			e->regs = 2;
		/*
		 * A right operand whose answer must land in HL rather than
		 * DE takes the spill block's scheduling when the left side
		 * would otherwise need DE or more than one register; its
		 * fast paths keep the result off the stack when one side
		 * leaves DE alone.
		 */
		if (e->left && e->right && z280imm(e->right) &&
		    ((e->left->use & AST_USE_DE) || e->left->regs > 1))
			e->regs = 3;
		return;
	}
}
/*
 * The comparisons, which read their operands as values.
 */
static unsigned char
iscmpop(unsigned char op)
{
	return op >= EQ && op <= GT;
}
/*
 * Register assignment: top-down pass to set target registers
 * Most ops are HL-centric on Z80, so:
 *   - Binary ops: left→HL, right→DE
 *   - Unary ops: child inherits parent's target
 *   - Result may need move if parent wants different reg
 */
void
assign(Expr *e, unsigned char tgt)
{
	unsigned char cmp;

	if (!e) return;

	e->tgt = tgt;

	switch (e->op) {
	/* Already in register: no children */
	case INHL:
	case INDE:
	case INA:
	case INBC:
	case INE:
	case CODE:
	case NUMBER:
	case SYM:
	case SYMREF:
	case LOCALVAR:
	case INDEX:
	case REGVAR:
		return;

	/* BFEXTRACT: the address goes to HL, the value comes back in HL/A */
	case BFEXTRACT:
		assign(e->left, R_HL);
		return;

	/* Unary: child inherits target */
	case DEREF:
	case BANG:
	case NEG:
	case NOT:
	case PREINC:
	case POSTINC:
	case PREDEC:
	case POSTDEC:
		assign(e->left, tgt);
		return;

	/* BFASSIGN: the address has to be in HL, the value goes to tgt */
	case BFASSIGN:
		assign(e->left, R_HL);
		assign(e->right, tgt);
		return;

	/* ASSIGN: lvalue doesn't need target, rvalue→tgt */
	case ASSIGN:
		/*
		 * An lvalue that names a place needs no register.  One that
		 * dereferences is an address the tree has to work out, and
		 * the store rules want it in HL - saying no target left
		 * whatever computed it with nowhere to go, and a rule whose
		 * destination follows the target then produced a node with
		 * no register at all.  "*p++ = 0" stepped the pointer, left
		 * the old value in HL, and reported it as being nowhere.
		 *
		 * An assignment's left is a location, so "*p" as an lvalue is
		 * just p and "*p++" is just the step - there is no DEREF to
		 * look for, only the question of whether the location has to
		 * be worked out before it can be stored through.
		 */
		assign(e->left, islocdesc(e->left) ? 0 : R_HL);
		assign(e->right, tgt);
		return;

	/* CALL: args go to stack, result in HL */
	case CALL:
		assign(e->left, 0);  /* function address */
		/* args handled specially */
		return;

	/* ARGNODE: each arg evaluated to HL, then pushed */
	case ARGNODE:
		assign(e->left, R_HL);
		if (e->right)
			assign(e->right, R_HL);
		return;

	/* Short-circuit: each side independent, wants flags */
	case LAND:
	case LOR:
		assign(e->left, R_HL);
		assign(e->right, R_HL);
		return;

	/* Ternary: condition→flags, branches→tgt */
	case QUES:
		assign(e->left, R_HL);  /* condition */
		if (e->right) {
			assign(e->right->left, tgt);   /* then */
			assign(e->right->right, tgt);  /* else */
		}
		return;

	case TERNBRANCH:
		assign(e->left, tgt);
		assign(e->right, tgt);
		return;

	/* Binary ops: left→HL, right→DE (Z80 is HL-centric) */
	default:
		/*
		 * Z280 immediate arithmetic always works in HL: its
		 * template names hl and never $T, so asking the operands
		 * for DE puts the right-hand literal in DE and then
		 * clobbers HL with the answer.  Keep the operation's own
		 * children aimed at HL; if a parent really needs DE,
		 * rewrite1 moves the finished answer there.
		 */
		if (z280imm(e)) {
			e->tgt = R_HL;
			assign(e->left, R_HL);
			assign(e->right, R_HL);
			return;
		}
		/*
		 * A comparison reads its operands as VALUES, so an address
		 * among them has to be formed rather than left as a place
		 * to read through.  Marked here because rewrite runs bottom
		 * up: by the time the (ix+d) form is chosen the node no
		 * longer knows what asked for it.
		 */
		cmp = iscmpop(e->op);
		if (cmp) {
			if (e->left)
				e->left->nored |= NR_ADDR;
			if (e->right)
				e->right->nored |= NR_ADDR;
		}
		if (e->regs >= 3 &&
		    !(e->right && e->right->op == NUMBER)) {
			/* Need spill: both children compute to HL */
			assign(e->left, R_HL);
			assign(e->right, R_HL);
		} else if (e->regs >= 2) {
			/* Need both registers, or a constant on the right:
			 * a constant costs no register - the rule that names
			 * it writes it into the instruction - so however dear
			 * the other side is, there is nothing here to spill
			 * for.  Sending it to HL with the left made the spill
			 * path push the left operand, rewrite a bare constant
			 * to nothing at all, and pop back a copy of what it
			 * had just pushed: "(v & m) != 0" compared the result
			 * against itself and was always equal. */
			assign(e->left, R_HL);
			assign(e->right, R_DE);
			/*
			 * A byte comparison keeps its right operand whole so
			 * rules like Q(A,N):F can still see a literal.  Test
			 * the operand width, not the node's: a comparison
			 * yields ubyte whatever it compared, so keying off
			 * e->width preserved the right operand of every
			 * comparison and stranded the ones that needed
			 * reducing - a REGVAR never became INBC.
			 */
			if (e->regs == 2 && cmp && e->left &&
			    ISBYTE(e->left->width) &&
			    e->right && shouldpres(e->right)) {
				e->right->nored |= NR_NORED;
			}
		} else {
			/* Only need one, propagate target */
			assign(e->left, tgt);
			assign(e->right, tgt);
		}
		/* For ADD with NUMBER, preserve NUMBER for address rules */
		/* +(V,N)->I, +(S,N)->O, +(O,N)->O */
		if (e->op == PLUS && e->right->op == NUMBER &&
		    e->left && (e->left->op == REGVAR || e->left->op == SYM ||
		                e->left->op == SYMREF)) {
			e->right->nored |= NR_NORED;
		}
		return;
	}
}
