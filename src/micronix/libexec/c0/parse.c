/*
 * statement parsing
 */

#include "p1mem.h"
#include "p1core.h"
#include "lexeme.h"
#include "error.h"
#include "p1expr.h"
#include "p1namedef.h"
#include "p1scope.h"
#include "p1pblk.h"
#include "p1stmt.h"
#include "p1lex.h"

/* Switch statement table tracking (phase 1) - dynamically allocated */
struct swtab *swList = 0;           /* dynamically allocated switch array */
unsigned char swCount = 0;          /* number of switches in function */
unsigned char swCapacity = 0;       /* allocated size of swList */
unsigned char swStack[MAX_SWDEPTH]; /* nesting stack (indices into swList) */
unsigned char swDepth = 0;          /* nesting depth */
char spanStop;			/* set when a function definition ends */

/*
 * If/else tracking: bitmap of has_else flags, one bit per if statement.
 *
 * The count runs for the whole file, not for one function.  Phase 1
 * walks every function before phase 2 walks any of them, so the bit
 * phase 1 records for an if has to still be there when phase 2 reaches
 * it, and a per-function reset would have the next function's phase 1
 * overwrite it.
 *
 * A bit apiece, so the limit is cheap to be generous with, and cpp
 * lowers every while and for into an if - a source spends them much
 * faster than its ifs alone suggest.  256 was not enough for a
 * 2900-line one.
 */

#ifdef DEBUG
#endif

static void
skipCond(void)
{
    gettoken();
    expect(LPAR, ER_S_NP);
    parseExpr(PRI_ALL);
    expect(RPAR, ER_S_NP);
}

char
statement(void)
{
    unsigned char block = 1;
    char stmt_count = 0;       /* statements at this level, for the emitter */
    char cnt;                  /* a nested block's count */
    char *text;                /* Text pointer for ASM */
    struct swtab *sw;          /* CASE/DEFAULT: the switch up */
    struct expr *e1;           /* CASE: the value expression */

    while (block) {
#ifdef DEBUG
        if ((VERBOSE(V_PHASE1) && phase == 1) || (VERBOSE(V_PHASE2) && phase == 2))
            fdprintf(2, "stmt() P%d lev=%d cur.type=%d (%c)\n",
                     phase, lexlevel, cur.type, cur.type > 31 && cur.type < 127 ? cur.type : '?');
#endif

        /*
         * Phase 1: Skip statements, only track scope and declarations
         * This discovers local variables without building trees.
         * Also counts statements for streaming emission in phase 2.
         */
        if (phase == 1) {
#ifdef DEBUG
            if (VERBOSE(V_PHASE1) && cur.type == SWITCH)
                fdprintf(2, "P1 SWITCH at lexlevel=%d\n", lexlevel);
#endif
            switch (cur.type) {
            case END:
            case E_O_F:
                /* Push statement count for blocks */
#ifdef DEBUG
                if (VERBOSE(V_PHASE1))
                    fdprintf(2, "P1 END: lev=%d cnt=%d sw=%d\n",
                             lexlevel, stmt_count, swDepth);
#endif
                block = 0;
                break;
            case BEGIN:
                gettoken();
                pushScope();
                statement();  /* recurse for nested block */
                popScope();
                expect(END, ER_S_CC);
                goto counted;  /* BEGIN counts as one statement */
            /* Declarations - process for symbol table but don't count */
            case INT: case CHAR: case SHORT: case LONG:
            case VOID:
            case STRUCT: case UNION:
            case UNSIGNED:
            case STATIC: case REGISTER: case AUTO:
            case EXTERN:
                declaration();
                break;
            case SYM:
                /* Fall through to expression statement */
            case NUMBER: case INUMBER: case LNUMBER:
            case STRING: case LPAR:
            case STAR: case INCR: case DECR:
                parseExpr(PRI_ALL);
                expect(SEMI, ER_S_SN);
                goto counted;
            case LABEL:
                hlClose();      /* a loop's top is not a straight line */
                gettoken();
                goto counted;
            case IF:
            handle_if: {
                skipCond();
                parseBlock();
                if (cur.type == ELSE) {
                    gettoken();
                    if (cur.type == IF)
                        goto handle_if;  /* else if */
                    parseBlock();
                }
                goto counted;
            }
            /* WHILE/DO/FOR handled by cpp loop lowering */
            case SWITCH:
#ifdef DEBUG
                if (VERBOSE(V_PHASE1))
                    fdprintf(2, "P1 SWITCH: cur=%d line=%d\n", cur.type, lineno);
#endif
                skipCond();
                expect(BEGIN, ER_S_SB);
                statement();
                expect(END, ER_S_CC);
                goto counted;
            case CASE:
                gettoken();
                parseConst();
                expect(COLON, ER_S_NL);
                break;
            case DEFAULT:
                gettoken();
                expect(COLON, ER_S_NL);
                break;
            case BREAK:  /* only in switch - loop breaks handled by cpp */
                gettoken();
                expect(SEMI, ER_S_SN);
                goto counted;
            case RETURN:
                gettoken();
                if (cur.type != SEMI)
                    parseExpr(PRI_ALL);
                expect(SEMI, ER_S_SN);
                goto counted;
            case GOTO:
                gettoken();
                if (cur.type == SYM)
                    gettoken();
                expect(SEMI, ER_S_SN);
                goto counted;
            case ASM:
                text = getAsmText();
                free(text);
                goto counted;
            case SEMI:
                gettoken();
            counted:
                stmt_count++;
                break;
            default:
                gettoken();  /* skip unknown token */
                break;
            }
            continue;  /* phase 1: don't build statement tree */
        }

        /*
         * Phase 2: Normal statement parsing with tree building
         */
    	switch (cur.type) {

    	case END:   // end a block
    	case E_O_F: // end of file
            block = 0;
            break;

        case BEGIN:  // begin a block
            gettoken();
            pushScope();
            /* Emit block header; the count is patched when it ends */
            emit1(AST_BLOCK);
            emit1(0);  /* no decls - hoisted to function */
            {
                long cntoff = astTell();

                emit1(0);
                cnt = statement();
                astPut1(cntoff, (unsigned char)cnt);
            }
            popScope();
            expect(END, ER_S_CC);
            goto counted2;

        case IF:   /* if <condition> <statement> */
            stIf2();
            goto counted2;

        /* BREAK/CONTINUE handled by cpp - lowered to goto */

        case RETURN:
            stRet2();
            goto counted2;

        /* Local declarations - type keywords */
        case INT:
        case CHAR:
        case SHORT:
        case LONG:
        case VOID:
        case STRUCT:
        case UNION:
        case UNSIGNED:
        case STATIC:
        case REGISTER:
        case AUTO:
        case EXTERN:
            declaration();
            break;

        case LABEL:
            /* Label (from cpp) */
            emit1(LABEL);
            emitS(nameOf(cur.v.id));
            gettoken();
            goto counted2;

        case SYM:
            /* fall through to expression */
        case NUMBER: case INUMBER:    // numeric literals can start expression statements
        case LNUMBER:
        case STRING:    // string literals can start expression statements
        case LPAR:
        case STAR:
        case INCR:
        case DECR:
            stExpr2();
            goto counted2;

        /* FOR/WHILE/DO handled by cpp loop lowering - should not appear here */

        case ELSE:
            recover(SEMI, ER_S_OE);
            break;

        case SWITCH:  /* switch (<expr>) <block> ; */
            stSwitch2();
            goto counted2;

        case CASE:
        case DEFAULT:
            {
                unsigned char iscase = (cur.type == CASE);

                gettoken();
                e1 = 0;
                if (iscase)
                    e1 = parseExpr(13);  /* parse case value expression */
                expect(COLON, ER_S_NL);
                sw = &swList[swStack[swDepth - 1]];
                if (sw->count)
                    astPut1(sw->lastoff,
                        (unsigned char)(stmt_count - sw->lastbase));
                sw->lastbase = (unsigned char)stmt_count;
                sw->count++;
                if (iscase)
                    e1 = foldTree(e1);
                emit1(iscase ? CASE : DEFAULT);
                sw->lastoff = astTell();
                emit1(0);
                if (iscase) {
                    emitExpr(e1);
                    FreeExpr(e1);
                }
            }
            break;

        case GOTO:
            stGoto2();
            goto counted2;

        case SEMI:
            gettoken();
            emit1(SEMI);
        counted2:
            stmt_count++;
            break;

        case ASM:
            /* Get asm text and stream it as a statement */
            text = getAsmText();
            emitAsmStmt(text);
            free(text);
            goto counted2;

        default:
#ifdef DEBUG
            fdprintf(2, "bad op: %d\n", cur.type);
#endif
            gripe(ER_E_UO);
            break;
        }
    }

    return stmt_count;
}

/*
 * vim: tabstop=4 shiftwidth=4 expandtab:
 */
