/*
 * constant folding.
 *
 * Split from expr.c: the biggest source in the tree was the one
 * source cpp could no longer fit next to on the 64K machine, and
 * this is the half with a scheduled exit - folding moves into cpp
 * wholesale once sizeof lives there, and then this file simply
 * goes away.
 */
#include <stdlib.h>
#include <string.h>
#include "p1core.h"
#include "p1expr.h"
#include "p1type.h"
#include "p1name.h"

extern void freeNode(struct expr *e);


/*
 * A folded value is held in the host's wider arithmetic.  Cut it to
 * the width of its type and sign-extend, which is the same discipline
 * the unary and binary folds both need; keeping one copy here is what
 * stops them drifting apart.
 */
static void
wrapconst(struct expr *n)
{
    if (!n->type || (n->type->flags & (TF_POINTER | TF_ARRAY | TF_FUNC)))
        return;
    if (n->type->size == 1) {
        n->v &= 0xff;
        if (!(n->type->flags & TF_UNSIGNED) && (n->v & 0x80))
            n->v |= 0xffffff00L;
    } else if (n->type->size == 2) {
        n->v &= 0xffff;
        if (!(n->type->flags & TF_UNSIGNED) && (n->v & 0x8000L))
            n->v |= 0xffff0000L;
    }
}

/*
 * Finish a fold: turn the left node into the constant, carry the
 * argument chain across, and release the operator and its right
 * subtree.  Every fold path does the same bookkeeping, so it lives
 * here once.
 */
static struct expr *
foldconst(struct expr *e, struct expr *left, unsigned long v,
    struct type *type)
{
    left->op = CONST;
    left->v = v;
    left->type = type;
    wrapconst(left);
    left->flags = E_CONST | (e->flags & E_FUNARG);
    left->next = e->next;
    left->left = NULL;
    left->right = NULL;
    FreeExpr(e->right);
    e->left = NULL;
    e->next = NULL;
    e->right = NULL;
    freeNode(e);
    return left;
}

/*
 * Fold a single node if both operands are constants.
 * Returns folded CONST expr, or original expr if not foldable.
 */
struct expr *
foldNode(struct expr *e)
{
    unsigned long lv, rv;
    int rel = 0;
    int lsz, rsz, luns, runs, cuns;
    long sl, sr;
    unsigned char op;
    struct expr *left, *right, *result;

    if (!e)
        return e;

    /*
     * A unary operator on a constant.  Only the parser folded these,
     * and it looks at the operand before the operand's own subtree
     * has been folded - so "~7" became a number where "~(A|B|C)" did
     * not, the three macros still being an OR tree at that moment.
     * pass2 has no form for the complement of a constant, so
     *
     *	f->_flag &= ~(_IOREAD|_IOWRT|_IONBF);
     *
     * in fclose emitted no code at all and every stream kept the
     * flags it was closed with.  The width discipline is the binary
     * fold's below: wrap to the result type, and leave longs alone.
     *
     * A width change is one of these.  The cast code relabels a
     * constant rather than wrapping it, but it asks the same question
     * at the same too-early moment: "(char)(799 & 0x7f)" was still an
     * AND tree when the cast looked, so it got a NARROW - and by the
     * time the AND folded, the NARROW was around a literal, which no
     * rule in pass2 names.  Nothing was emitted and the destination
     * kept whatever it held.  The wrap below IS the conversion, so
     * these need no arithmetic of their own.
     */
    if (e->left && !e->right && e->left->op == CONST &&
        (e->left->flags & E_CONST) &&
        (e->op == NEG || e->op == NOT || e->op == BANG ||
         e->op == NARROW || e->op == WIDEN || e->op == SEXT) &&
        e->type->size > 0 &&
        (e->type->size <= 2 ||
         (e->type->size == 4 && (e->op == NEG || e->op == NOT ||
                                  e->op == WIDEN || e->op == SEXT))) &&
        !(e->type->flags & (TF_POINTER | TF_ARRAY | TF_FUNC))) {
        unsigned long uv;

        left = e->left;
        uv = left->v;
        if (e->op == NEG) uv = -uv;
        else if (e->op == NOT) uv = ~uv;
        else if (e->op == BANG) uv = !uv;
        left->type = e->type;
        left->v = uv;
        wrapconst(left);
        left->flags = E_CONST | (e->flags & E_FUNARG);
        left->next = e->next;
        left->left = NULL;
        left->right = NULL;
        e->left = NULL;
        e->next = NULL;
        freeNode(e);
        return left;
    }

    if (!e->left || !e->right)
        return e;

    left = e->left;
    right = e->right;
    op = e->op;

    /*
     * x + (-y) is x - y, and saying so here saves pass2 from ever
     * meeting the other shape.  It has rules for subtracting a
     * register from another and none for adding a negated one, so
     *
     *	(-x) + (-y)
     *
     * was an expression it could not build - and in a longer sum,
     * where the association put a plain term on the left, it built
     * PART of it and dropped the negated term without a word:
     * "(-x) + (-y) + (-(x+y))" compiled clean and came out three
     * short.  Turning the add into a subtract costs nothing, removes
     * the negation entirely, and is what the machine would want in
     * any case: hl - de is one instruction sequence, hl + (0 - de)
     * is two.
     */
    if (op == PLUS && right && right->op == NEG && right->left) {
        struct expr *neg = right;

        e->op = MINUS;
        e->right = right = neg->left;
        neg->left = NULL;
        freeNode(neg);
        op = MINUS;
    }

    /*
     * (x + c1) - c2, and the rest of that family: put the constants
     * together so what reaches pass2 is one offset from x.  Written
     * out, "ybuf+256-5" arrived as a subtract of five from an add of
     * two hundred and fifty six, and no rule spells an address
     * computed that way against a register variable - while
     * "ybuf+251", the same address, compiles.  grep's -y guard is
     * written the long way.
     *
     * Only when the inner constant is on the right, which is where
     * the parser puts it for these, and only for the two operators
     * that reassociate: x - (y - c) is not x - y - c.
     */
    if ((op == PLUS || op == MINUS) && right && (right->flags & E_CONST) &&
        left && (left->op == PLUS || left->op == MINUS) &&
        left->right && (left->right->flags & E_CONST) &&
        left->left && left->left->type) {
        long c1 = (long)left->right->v;
        long c2 = (long)right->v;
        struct expr *inner = left;

        if (inner->op == MINUS)
            c1 = -c1;
        if (op == MINUS)
            c2 = -c2;
        e->op = PLUS;
        e->left = inner->left;
        right->v = (unsigned long)(c1 + c2);
        inner->left = NULL;
        FreeExpr(inner->right);
        inner->right = NULL;
        freeNode(inner);
        left = e->left;
        op = PLUS;
    }

    /*
     * A conditional whose test is constant is one of its arms.  This
     * was missing entirely, and nothing said so: a static initializer
     * is required to be constant, so an unfolded ?: left the whole
     * expression non-constant and the initializer quietly emitted
     * zero.  The preprocessor's folder hides it for short spellings -
     * it answers them before pass1 ever sees them - so it only showed
     * when an expression grew past the folder's save buffer and came
     * back here to be folded:
     *
     *	(l) | ((r) << 2) | ((d) << 4) | ((rlo) ? RP_SUBR : 0)
     *
     * in pass2's rule table, where every packed path byte came out
     * nought and the self-built compiler matched rules that were not
     * there.  The arms are already folded - foldTree works upwards -
     * so the answer is whichever one the test picks.
     */
    if (op == QUES && (left->flags & E_CONST) && right->op == COLON &&
        right->left && right->right) {
        struct expr *dead;

        if (left->v) {
            result = right->left;
            dead = right->right;
        } else {
            result = right->right;
            dead = right->left;
        }
        right->left = right->right = NULL;
        result->next = e->next;
        result->flags |= (e->flags & E_FUNARG);
        e->left = e->right = NULL;
        e->next = NULL;
        FreeExpr(left);
        FreeExpr(dead);
        freeNode(right);
        freeNode(e);
        return result;
    }

    /* Identity folding: x + 0 -> x, x * 1 -> x, etc. */
    if (right->flags & E_CONST) {
        rv = right->v;
        result = NULL;
        switch (op) {
        case PLUS:
        case MINUS:
        case OR:
        case XOR:
        case LSHIFT:
        case RSHIFT:
            if (rv == 0) result = left;  /* x +/- 0 -> x */
            break;
        case STAR:
        case DIV:
            if (rv == 1) result = left;  /* x * 1 -> x */
            break;
        case AND:
            /* identity only at word width: a LONG keeps its high
             * half, and dropping the mask handed it back whole -
             * "(long)v & 0xffff" simply vanished */
            if (rv == 0xffff && e->type->size <= 2)
                result = left;
            break;
        }
        if (result) {
            /*
             * The node being dropped may be one of a chain.  next is
             * how an argument list is threaded, and E_FUNARG is what
             * says a node is on one, so both have to come across to
             * whatever replaces it:
             *
             *	strncpy(n->name, name, 15);
             *
             * n->name is the first member, so its offset is zero,
             * "base + 0" folds to base - and the arguments after it
             * went out with the node that had been holding them.  The
             * call was emitted with one argument and the other two
             * were never pushed, so strncpy read its length from
             * whatever was on the stack and wrote that many bytes.
             */
            result->next = e->next;
            result->flags |= (e->flags & E_FUNARG);
            e->left = NULL;
            e->next = NULL;
            FreeExpr(right);
            e->right = NULL;
            freeNode(e);
            return result;
        }
    }

    /*
     * A string literal is not a constant of the kind this folds.
     *
     * It carries E_CONST because it is a constant address, but the
     * address is a label emitted later - strN - and kept in e->var;
     * e->v is zero and always was.  So folding arithmetic on one read
     * a number that was never the address, and the label went with it:
     *
     *	"MWDL"[1]	ld a,(1)	an absolute address of one
     *	"MWDL"[0]	ld a,(str1)	right, and only because adding
     *					zero returns the operand above
     *
     * Indexing at a variable, or through a pointer, never came here
     * and was always right, which is what kept this rare.  The boot
     * loader comparing a disk label against DL_MAGIC is where it was
     * found.
     */
    if (left->op == STRING || right->op == STRING)
        return e;

    /*
     * A short-circuit whose left operand already settles the answer.
     * C does not evaluate the right operand then, and pass2 cannot
     * express that: it compiles both sides and branches around the
     * test afterwards, so "0 && f()" still called f().  The result is
     * an int whatever was tested.  Dropping the right subtree is the
     * semantics, not an optimisation - nothing in it may run.
     */
    if ((op == LAND || op == LOR) && (left->flags & E_CONST) &&
        (op == LAND ? left->v == 0 : left->v != 0)) {
        left->op = CONST;
        left->v = (op == LOR);
        left->type = inttype;
        left->flags = E_CONST | (e->flags & E_FUNARG);
        left->next = e->next;
        left->left = NULL;
        left->right = NULL;
        FreeExpr(right);
        e->left = NULL;
        e->next = NULL;
        e->right = NULL;
        freeNode(e);
        return left;
    }

    /* Both operands must be constants for full folding */
    if (!(left->flags & E_CONST) || !(right->flags & E_CONST))
        return e;

    lv = left->v;
    rv = right->v;

    /*
     * A relation between constants is folded here even when an
     * operand is long.  The narrow path below cannot see the high
     * half, and pass2 has no rule for comparing two constant longs:
     * a static initialiser "65535L == 65535" was emitted as zero.
     * The operand values already carry their own width - a signed
     * char or short was sign-extended when it was folded - so a
     * 32-bit compare of the two bit patterns is the promoted
     * comparison.  The result is int, as a relation always is.
     */
    if ((op == EQ || op == NEQ || op == LT || op == GT || op == LE ||
         op == GE) &&
        ((left->type && left->type->size > 2 &&
          !(left->type->flags & (TF_POINTER | TF_ARRAY | TF_FUNC))) ||
         (right->type && right->type->size > 2 &&
          !(right->type->flags & (TF_POINTER | TF_ARRAY | TF_FUNC))))) {
        int c, u;

        u = (left->type && left->type->size > 2 &&
             (left->type->flags & TF_UNSIGNED)) ||
            (right->type && right->type->size > 2 &&
             (right->type->flags & TF_UNSIGNED));
        if (u)
            c = lv < rv ? -1 : (lv != rv);
        else
            c = (long)lv < (long)rv ? -1 : (lv != rv);
        if (op == EQ) lv = (c == 0);
        else if (op == NEQ) lv = (c != 0);
        else if (op == LT) lv = (c < 0);
        else if (op == GT) lv = (c > 0);
        else if (op == LE) lv = (c <= 0);
        else lv = (c >= 0);
        return foldconst(e, left, lv, inttype);
    }

    /*
     * The narrow path cannot see the high half.  Leave any other
     * long operand or result to the pass0 folder, which folds it in
     * 32 bits, or to pass2, which places the constant directly.
     * Folding it here with truncated operands is how "1L+2L == 3L"
     * came out false before relations were folded above.  The result
     * type matters too, so the test is on the operands as well as
     * the result.
     */
    if ((left->type && left->type->size > 2) ||
        (right->type && right->type->size > 2) ||
        (e->type && e->type->size > 2))
        return e;

    /*
     * Integer promotions and the usual arithmetic conversions, as far
     * as this machine's types go.  A char promotes to int; an
     * unsigned short promotes to unsigned int because int cannot hold
     * it; long is wider than both.  Treating an unsigned char as
     * unsigned is how "(unsigned char)255 > (char)-1" came out false;
     * treating an unsigned short as signed is how the reverse case
     * did.
     */
    lsz = (left->type && left->type->size > 1) ? left->type->size : 2;
    rsz = (right->type && right->type->size > 1) ? right->type->size : 2;
    luns = left->type && left->type->size > 1 &&
        (left->type->flags & TF_UNSIGNED);
    runs = right->type && right->type->size > 1 &&
        (right->type->flags & TF_UNSIGNED);
    if (lsz == rsz)
        cuns = luns || runs;
    else if (lsz > rsz)
        cuns = luns;
    else
        cuns = runs;

    switch (op) {
    case PLUS:   lv += rv; break;
    case MINUS:  lv -= rv; break;
    case STAR:   lv *= rv; break;
    case DIV:
    case MOD:
        /*
         * The two operands fit a signed long after promotion: an
         * unsigned 16-bit value is 0..65535, and a signed one is
         * -32768..32767.  Both orders are the same as signed long
         * order in that range, so one division does for both.
         */
        if (cuns) {
            sl = (long)(lv & 0xffff);
            sr = (long)(rv & 0xffff);
        } else {
            sl = (short)lv;
            sr = (short)rv;
        }
        if (sr == 0)
            return e;
        if (op == DIV)
            lv = (unsigned long)(sl / sr);
        else
            lv = (unsigned long)(sl % sr);
        break;
    case LSHIFT: lv <<= rv; break;
    case RSHIFT:
        if (luns) {
            lv &= 0xffff;
            lv >>= rv;
        } else {
            sl = (short)lv;
            lv = (unsigned long)(sl >> rv);
        }
        break;
    case AND:    lv &= rv; break;
    case OR:     lv |= rv; break;
    case XOR:    lv ^= rv; break;
    /*
     * Relations fold too, and have to: a comparison of two constants
     * reaches pass2 as a comparison of two constants, which matches no
     * rule and emits nothing.  The result is an int, not the type of
     * what was compared, so the type is fixed up below.
     */
    case EQ:
    case NEQ:
    case LT:
    case GT:
    case LE:
    case GE:
        /*
         * As with division: after promotion both operands fit a
         * signed long, and the signed order matches the unsigned
         * 16-bit order because the unsigned values are non-negative.
         */
        if (cuns) {
            sl = (long)(lv & 0xffff);
            sr = (long)(rv & 0xffff);
        } else {
            sl = (short)lv;
            sr = (short)rv;
        }
        if (op == EQ) lv = (sl == sr);
        else if (op == NEQ) lv = (sl != sr);
        else if (op == LT) lv = (sl < sr);
        else if (op == GT) lv = (sl > sr);
        else if (op == LE) lv = (sl <= sr);
        else lv = (sl >= sr);
        rel = 1;
        break;
    /*
     * && and || of two constants.  Folding them is worth a branch and
     * two labels, but the reason they are here is that pass2 could not
     * do anything with them: an operand that is still a NUMBER sets no
     * flags, so the short-circuit branched on whatever the previous
     * instruction left.  Like the relations, the answer is an int
     * whatever was tested.
     */
    case LAND:   lv = (left->v != 0 && right->v != 0); rel = 1; break;
    case LOR:    lv = (left->v != 0 || right->v != 0); rel = 1; break;
    default:
        return e;
    }

    /*
     * Folding runs in the host's arithmetic, which is wider than the
     * target's: without the wrap, 3115*31 kept bits sixteen and up
     * that no Z80 int ever holds, and a later cast or comparison read
     * them as real.  It is also what makes a host-built c0 and a
     * self-hosted one fold identically.
     */
    return foldconst(e, left, lv, rel ? inttype : e->type);
}

/*
 * Walk expression tree bottom-up and fold constants.
 * Called before emitting to AST.
 */
struct expr *
foldTree(struct expr *e)
{
    struct expr **pp;

    if (!e)
        return NULL;
    e->left = foldTree(e->left);
    /* Walk right child and any next chain (function arguments) */
    for (pp = &e->right; *pp; pp = &(*pp)->next)
        *pp = foldTree(*pp);
    return foldNode(e);
}
