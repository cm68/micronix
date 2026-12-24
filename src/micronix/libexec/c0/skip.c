/*
 * skip.c - phase-1 expression skipping.
 *
 * skipExpr walks the token stream the way parseExpr walks the tree,
 * without building one.  It is a self-contained walker with its own
 * static skip-depth; split from eutil.c so the expression utilities
 * do not carry it in every unit that only builds nodes.
 */
#include "p1null.h"
#include "p1core.h"
#include "lexeme.h"
#include "error.h"
#include "p1expr.h"
#include "p1type.h"
#include "p1name.h"
#include "p1lex.h"
#include "libutil.h"

extern unsigned char hlShut;
extern unsigned short hlArgSym;
extern unsigned short globalStrCtr;
void hlArg(unsigned short id);

/* cur is just past '('; consume the type or expression and its ')'.
 * Return 1 when it was a cast type, 0 for a parenthesized expression. */
static char
skipParenTail(void)
{
    if (isCastStart()) {
        parseTypeName();
        expect(RPAR, ER_E_SP);
        return 1;
    }
    skipExpr(0);
    expect(RPAR, ER_E_SP);
    return 0;
}

/*
 * Skip an expression without building a tree (phase 1)
 * Consumes tokens to stay synchronized with the lexer.
 * Mirrors parseExpr structure but doesn't allocate.
 */
void
skipExpr(unsigned char pri)
{
    static unsigned char szskip;
    unsigned char p, is_assign;
    struct name *np = NULL;
    char namebuf[32];

    /* Handle prefix/primary */
    switch (cur.type) {
    case NUMBER:
    case INUMBER:
    case LNUMBER:
        gettoken();
        break;

    case STRING:
        /* Phase 1: emit string literal data */
        strLabel(namebuf);
        emitStrData(namebuf, cur.v.str);
        gettoken();
        while (cur.type == STRING)
            gettoken();
        break;

    case SYM:
        np = findName(cur.v.id, 0);
        if (np && np->kind == kfunarg)
            hlArg(cur.v.id);
        if (np && np->level > 1 && np->kind != kelem && !szskip &&
            !(np->type->flags & (TF_FUNC|TF_ARRAY))) {
            if (np->w.r.ref_count < 255)
                np->w.r.ref_count++;
        }
        gettoken();
        break;

    case LPAR:
        gettoken();
        if (skipParenTail())
            skipExpr(OP_PRI_MULT - 1);
        break;

    case AND:
        /*
         * Address-of, in the pass that decides which locals get a
         * register.  A variable whose address is taken cannot live in
         * one, and phase 2 finds that out too late: allocation happens
         * as the function header is emitted, before a statement has
         * been looked at.  So the flag is set here, where it is still
         * in time to be believed - "p = &v" used to leave v in BC and
         * compile as "p = v".
         *
         * Explicitly register is not a thing to work around but a
         * thing to refuse: it has no address to take.
         */
        gettoken();
        if (cur.type == SYM &&
            next.type != ARROW && next.type != LBRACK) {
            /*
             * Only a bare &v pins v itself.  "&fc->name[8]" is the
             * address of something fc points AT - fc is merely read,
             * and refusing it broke every K&R source that walks a
             * register struct pointer the day parameters started
             * honoring the keyword.  "&s.x" stays strict: the dot
             * means the object's own storage.
             */
            np = findName(cur.v.id, 0);
            /*
             * An undeclared name has none, and this is phase 1 - it
             * runs before the phase that says so, so dereferencing
             * the answer here turned "&undeclared" into a segfault
             * with no diagnostic from anything.  Nothing to pin if
             * there is no object; leave it to phase 2 to report.
             */
            if (np && np->level > 1) {
                if (np->sclass & SC_REGISTER)
                    gripe(ER_E_RA);
                else
                    np->w.r.addr_taken = 1;
            }
        }
        skipExpr(OP_PRI_MULT - 1);
        break;

    case MINUS:
    case TWIDDLE:
    case BANG:
    case STAR:
    case INCR:
    case DECR:
        gettoken();
        skipExpr(OP_PRI_MULT - 1);
        break;

    case SIZEOF:
        /*
         * The operand is never evaluated, so a name inside it is
         * not a reference the register allocator should weigh.
         * The preprocessor folds most of these away entirely, and
         * an allocation that depends on whether a sizeof survived
         * to this pass would flap.
         */
        gettoken();
        szskip++;
        if (cur.type == LPAR) {
            gettoken();
            skipParenTail();
        } else {
            skipExpr(OP_PRI_MULT - 1);
        }
        szskip--;
        break;

    default:
        return;
    }

    /* Handle postfix operators */
    while (cur.type == LPAR || cur.type == LBRACK || cur.type == DOT ||
           cur.type == ARROW || cur.type == INCR || cur.type == DECR) {
        if (cur.type == LBRACK) {
            gettoken();
            skipExpr(0);
            expect(RBRACK, ER_E_SP);
        } else if (cur.type == LPAR) {
            gettoken();
            if (cur.type != RPAR) {
                skipExpr(OP_PRI_COMMA);
                while (cur.type == COMMA) {
                    gettoken();
                    skipExpr(OP_PRI_COMMA);
                }
            }
            expect(RPAR, ER_E_SP);
        } else if (cur.type == DOT || cur.type == ARROW) {
            /* Track aggregate ref for register allocation */
            if (np && np->level > 1 && np->w.r.agg_refs < 255)
                np->w.r.agg_refs++;
            gettoken();
            if (cur.type == SYM)
                gettoken();
        } else {
            gettoken();
        }
    }

    /* Handle binary operators */
    while (1) {
        p = binopPri(cur.type);
        if (p == 0 || (pri != 0 && p >= pri))
            break;
        if (cur.type == QUES) {
            gettoken();
            skipExpr(0);
            expect(COLON, ER_E_SP);
            /* as parseExpr: the false arm stops at a comma, and the
             * two phases have to walk the tokens the same way */
            skipExpr(OP_PRI_COMMA);
        } else {
            is_assign = isasgn(cur.type);
            gettoken();
            skipExpr(is_assign ? 0 : p);
        }
    }
}
