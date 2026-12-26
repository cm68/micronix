/*
 * declparse.c - the declaration statement parser.
 *
 * Split from decl.c: the storage-class and declaration grammar is a
 * self-contained unit.  decl.c keeps parsefunc and the top-level
 * driver; this file keeps the list of globals the declaration built.
 */
#include "p1mem.h"
#include "p1core.h"
#include "lexeme.h"
#include "error.h"
#include "p1exprs.h"
#include "p1emit.h"
#include "p1type.h"
#include "p1name.h"
#include "p1stmt.h"
#include "p1lex.h"
#include "p1pblk.h"

/* List of global declarations built during parsing */
static struct name *global = 0;

void parsefunc(struct name *f);

unsigned char
parseSclass()
{
	static unsigned char sc_bit[] = {
		SC_TYPEDEF, SC_AUTO, SC_EXTERN, SC_STATIC, SC_REGISTER
	};
	unsigned char ret = 0;
	unsigned char bit;

	while (cur.type >= SCLASS_MIN && cur.type <= SCLASS_MAX &&
	    (bit = sc_bit[cur.type - SCLASS_MIN]) != 0) {
		if (ret & bit)
			gripe(ER_P_SC);
		ret |= bit;
		gettoken();
	}
	/* bogosity checks: conflicting storage classes */
	if ((ret & SC_EXTERN) && (ret & (SC_STATIC|SC_AUTO|SC_REGISTER)))
		gripe(ER_P_SC);
	if ((ret & SC_REGISTER) && (ret & SC_STATIC))
		gripe(ER_P_SC);
	if ((ret & SC_STATIC) && (ret & SC_AUTO))
		gripe(ER_P_SC);
	return ret;
}
/*
 * Parse a complete declaration statement
 *
 * Handles variable and function declarations at global or local scope.
 * A declaration consists of a storage class (optional), base type, and
 * one or more declarators separated by commas.
 *
 * Declaration forms:
 *   - Variables:    int x, *p, arr[10];
 *   - Functions:    int foo(int x);
 *   - Typedefs:     typedef int* intptr;
 *   - Initializers: int x = 10, arr[] = {1, 2, 3};
 *
 * Processing:
 *   1. Parse storage class keywords (extern, static, typedef, etc.)
 *   2. Parse base type once (shared across all declarators)
 *   3. For each declarator:
 *      - Parse declarator (name, pointers, arrays, functions)
 *      - Handle initializers (= expr or = { ... })
 *      - Apply storage class
 *      - Emit to AST if global or static
 *      - If function body present ({ ... }), parse function
 *
 * Typedef handling:
 *   - Changes name kind from var to tdef
 *   - Typedefs cannot have initializers or function bodies
 *   - Creates type alias in current scope
 *
 * Function definitions:
 *   - Detected by BEGIN token after function declarator
 *   - Calls parsefunc() to parse body
 *   - Statement tree freed after emission
 *
 * Local variable initializers:
 *   - Added to declInits list for conversion to assignments
 *   - Static locals are initialized in data section, not converted
 *
 * Array size inference:
 *   - char[] = "string" infers size from string length
 *   - int[] = {1, 2, 3} infers size from initializer count
 */
void
declaration()
{
	unsigned char sclass;
	struct type *basetype;
	struct name *v;

#ifdef DEBUG
	if (VERBOSE(V_PHASE1) && phase == 1)
		fdprintf(2, "P1 decl start: cur.type=%d\n", cur.type);
#endif
	/* Parse storage class and base type once at the beginning */
	sclass = parseSclass();
	/* Initialize once, then shared across comma-separated declarators */
	basetype = 0;

	/*
	 * K&R implicit int, after a storage class.
	 *
	 *	extern _exit();		extern foo;		static bar;
	 *
	 * all mean int, and the Bell Labs headers are written that way.
	 * Our own stdio.h declares _exit and exit like this, so every
	 * program that included it failed - silently, with nothing said,
	 * because the parse gave up before anything could report.
	 *
	 * Without a storage class the same spelling never comes here: a
	 * leading SYM is dispatched as an expression statement, so
	 * "foo();" parses as a call and always worked.  It is the storage
	 * class that brings it down this path with no type to work from.
	 *
	 * The test is what follows rather than what is missing.  A
	 * declarator starts with a name, a star or a parenthesis, and any
	 * of those means the type was left out; anything else - struct,
	 * union, unsigned, a type keyword - is left to getbasetype(),
	 * which is the one place that should know what a type looks like.
	 *
	 * Not a typedef name, which this used to claim.  getbasetype()
	 * cannot resolve one and never could: parsebasic() has no case
	 * for SYM and there is no name-to-type lookup in this pass at
	 * all.  It does not need one - cpp dissolves every typedef before
	 * the stream gets here, so a name arriving where a type belongs
	 * is a declarator and nothing else.  That is what makes the test
	 * above safe, and reading it the other way is what makes the
	 * SYM case look dangerous when it is not.  A typedef that does
	 * reach this pass is a pipeline fault and is reported as one -
	 * see the SC_TYPEDEF gripe below.
	 */
	if (sclass && (cur.type == SYM || cur.type == STAR ||
	    cur.type == LPAR))
		basetype = inttype;

	while (1) {
        v = declare(&basetype, 0);
#ifdef DEBUG
	if (VERBOSE(V_PHASE1) && phase == 1 && v)
		fdprintf(2, "P1 decl after declare(%s): cur.type=%d\n",
		         nameOf(v->id), cur.type);
#endif

        /* error recovery: if declare failed, skip to next ; or , */
        if (!v) {
            while (cur.type != SEMI && cur.type != COMMA && cur.type != E_O_F) {
                gettoken();
            }
            goto next_decl;
        }

        /*
         * A typedef reaching this pass is a pipeline fault: cpp
         * dissolves every one.  Loud, and the declarator carries
         * on as a variable so the error does not cascade.
         */
        if (sclass & SC_TYPEDEF)
            gripe(ER_T_TD);

        if (v->type->flags & TF_FUNC) {
#ifdef DEBUG
            if ((VERBOSE(V_PHASE1) && phase == 1) || (VERBOSE(V_PHASE2) && phase == 2))
                fdprintf(2, "P%d func %s: cur.type=%d (BEGIN=%d)\n",
                         phase, nameOf(v->id), cur.type, BEGIN);
#endif
            if (cur.type == BEGIN) {
                /*
                 * A static definition of a name already declared
                 * extern, which a call above it will have done
                 * implicitly - K&R says an undeclared name called as
                 * a function is extern int, and pfx.c obliges.
                 *
                 * The two halves of the file then disagree about what
                 * the name means, and the calls are not revisited:
                 * phase 1 and phase 2 run per function, so everything
                 * above here has been emitted already, calling _g,
                 * while everything below calls the local label.  One
                 * name, one file, two functions.
                 *
                 * It is only a link error when nothing else in the
                 * program defines that global - and the names that
                 * get made static are the ordinary ones, expand,
                 * compare, lookup, getline.  Let another file define
                 * one of those and it links, quietly, wrong.  So say
                 * so here, where the file has not been written yet;
                 * the source wants the forward declaration that K&R
                 * requires, and then both halves agree.
                 */
                if ((sclass & SC_STATIC) && (v->sclass & SC_EXTERN))
                    gripe(ER_D_RD);
                /* Assign storage class BEFORE parsing function body
                 * so it's available when emitting the AST */
                if (sclass & SC_STATIC) {
                    v->sclass = SC_STATIC;
                    /* Static functions get static_id for S<id> naming */
                    if (!v->static_id)
                        v->static_id = ++staticCtr;
                } else if (sclass & SC_EXTERN) {
                    v->sclass = SC_EXTERN;
                }

                parsefunc(v);

                v->next = global;
                global = v;
                break;
            }
        }

        /*
         * Not a function definition: the parameter names parked by
         * the declarator are not needed.  The type is the canonical
         * signature already and carries no names.
         *
         * Never free a definition's entries here, though: in phase 2
         * a prototype can resolve to the phase 1 fdef entry while
         * that body is being emitted, and the body is binding the
         * names.
         */
        if (v->kind != kfdef)
            fnparamsFree(v);

        /*
         * Assign storage class for variables (non-functions or
         * function prototypes)
         */
        if (sclass & SC_STATIC) {
            v->sclass = SC_STATIC;
            /*
             * All statics get static_id for S<id> naming, and it has
             * to be minted HERE, from staticCtr.
             *
             * symDecl hands any name declared in a nested block an id
             * of its own out of shadowCtr, so that two sibling blocks
             * each declaring "b" do not arrive in the hoisted locals
             * list as one name.  Those are spelled L<n>.  But a
             * static is spelled S<n>, and shadowCtr restarts at zero
             * for every function while staticCtr runs the length of
             * the file - so a static declared inside a block took a
             * per-function number into a file-wide namespace:
             *
             *	S1:	.ds 2		counter()'s  static int n
             *	S1:	.ds 16		nested()'s   static char ibuf[16]
             *
             * One label, two variables, sharing storage and writing
             * over each other.  Nothing said a word.
             *
             * Only at block scope: a file-scope static that already
             * carries an id is a redeclaration merged onto the
             * existing name, and it has to keep the number it was
             * emitted against.
             */
            if (!v->static_id || v->level > 1)
                v->static_id = ++staticCtr;
        } else if (sclass & SC_EXTERN) {
            v->sclass = SC_EXTERN;
        } else if (sclass & SC_REGISTER) {
            v->sclass = SC_REGISTER;
        } else if (v->type->flags & TF_FUNC) {
            /*
             * A function declared and not defined has external
             * linkage, whatever scope it was written in - C says so,
             * and there is nowhere else it could live.
             *
             * Falling into the clear below instead left a block-scope
             * one looking like an ordinary local: emitted as a bare
             * name rather than _name, it addressed a frame slot, and
             * the call became "push iy / pop hl / add hl,de / call
             * tramp" - an indirect jump through whatever the frame
             * happened to hold.  "char *file, *s_getmsg(), msg[80];"
             * is how K&R names a routine returning other than int,
             * and the call to it went nowhere.
             */
            v->sclass |= SC_EXTERN;
        } else {
            /* Clear extern flag if this is a definition (not extern decl) */
            v->sclass &= ~SC_EXTERN;
        }

        if (cur.type == ASSIGN) {
            /* Auto initializers only for scalars - cpp splits them into decl + assign.
             * Aggregate auto init (arrays, structs) is not supported. */
            if (lexlevel > 1 && !(sclass & SC_STATIC) &&
                (v->type->flags & (TF_AGGREGATE | TF_ARRAY))) {
                gripe(ER_D_AI);
                /* skip the initializer */
                while (cur.type != SEMI && cur.type != COMMA && cur.type != E_O_F)
                    gettoken();
                goto next_decl;
            }
            doInitlzr(v);
            v->emitted = 1;
            goto next_decl;
        }

		/* Emit global variables and static locals immediately */
		/*
		 * Emit if: (global scope OR static storage) AND not
		 * typedef AND not function def AND not extern declaration
		 * Extern declarations don't define storage - they just
		 * reference symbols defined elsewhere.
		 * Skip if already emitted via streaming (v->emitted).
		 */
		if ((lexlevel == 1 || (sclass & SC_STATIC)) &&
		    v->kind != kfdef &&
		    !(sclass & SC_EXTERN) && !v->emitted) {
			/* Skip function declarations - only emit actual variables */
			if (!(v->type->flags & TF_FUNC)) {
				emitGv(v);
				/* Free initializer after emission to avoid memory buildup */
				if (v->u.init) {
					FreeExpr(v->u.init);
					v->u.init = NULL;
				}
			}
		}

		/*
		 * A declaration nothing refers to.
		 *
		 * cpp scores every name by how often the stream mentions
		 * it, and one mention means the only one is this
		 * declaration: nothing in the file can refer to it, now or
		 * later, so remembering it buys nothing.  Headers are
		 * almost entirely this - pass1's outast.c reaches here
		 * with 258 file-scope names and refers to 36 - and at 37
		 * bytes each they were the bulk of what c0 ran out of.
		 *
		 * Only for declarations that put nothing in the object: a
		 * prototype, or an extern that names storage defined
		 * elsewhere.  A definition is reached by another path (a
		 * function body breaks out of this loop above) or has
		 * already emitted by the time we are here, and its name
		 * has to stay to be emitted against.  Statics stay too,
		 * whatever their score: their S<n> numbering is minted as
		 * they are seen, and a name dropped in one phase and
		 * re-minted in the other would number them differently.
		 */
		if (lexlevel == 1 && !(sclass & SC_STATIC) && !v->static_id &&
		    !v->emitted && v->kind != kfdef && idOnce(v->id) &&
		    ((v->type->flags & TF_FUNC) || (sclass & SC_EXTERN))) {
			dropName(v);
			v = 0;
		}

next_decl:
		if (cur.type == COMMA) {
			gettoken();
			continue;
		}
		if (cur.type == SEMI) {
			gettoken();
			break;
		}
		/* Error recovery: unexpected token, break out of loop */
		break;
	}
}
