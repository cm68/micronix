#include <stdlib.h>
#include "p1core.h"
#include "p1expr.h"
#include "p1type.h"
#include "p1name.h"
#include "p1lex.h"

struct type *redeclOld;	/* the type a reused entry already had */
struct dnode;
#define D_ABSTRACT 0
#define D_DECLARE  1
#define D_PARAM    2
static struct dnode *dparse(int, unsigned short *, struct name **, int,
    struct type *);
static struct type *dapply(struct type *, struct dnode *, struct name **);
static void dfree(struct dnode *, struct name *);

/*
 * Create function parameter name entry for type signature
 *
 * Allocates and initializes a name structure to represent a function parameter
 * in the function type's elem list. These entries serve dual purposes:
 *   1. Store parameter types in function type signature
 *   2. Provide names for parsefunc() to create namespace entries
 *
 * Parameter name handling:
 *   - Always duplicates name string to prevent dangling pointers
 *   - Anonymous parameters get empty string "" (not NULL)
 *   - compatFnTyp() ignores names when comparing signatures
 *
 * Level and scope:
 *   - Sets level to lexlevel+1 (function body scope)
 *   - Parameters become visible when parsefunc() processes function body
 *   - Temporary entries in type->elem, real namespace entries created later
 *
 * Parameters:
 *   name - Parameter name (can be NULL for anonymous, will be duplicated)
 *   type - Parameter type
 *
 * Returns:
 *   Newly allocated name entry with funarg kind
 *
 * Side effects:
 *   - Allocates memory for name structure and duplicates name string
 */
struct name *
createPrmEnt(unsigned short id, struct type *type)
{
    struct name *arg = (struct name *)galloc(sizeof(*arg));
    arg->id = id;
    arg->type = type;
    arg->level = lexlevel + 1;
    arg->is_tag = 0;
    arg->kind = kfunarg;
    return arg;
}

/*
 * A function type is its signature: the return type, the parameter
 * types in order, and whether it is variadic.  Parameter names are
 * not part of it - they belong to the declaration that names them,
 * which is where parsefunc and the emitters bind them.
 *
 * Every function type is interned here, so two functions of one
 * signature are the same type node.  That is not bookkeeping: the
 * calling convention is in the signature.  The first argument is
 * passed in A when the prototype says it is an 8-bit scalar, and the
 * return value comes back in A or HL depending on its type.  Two
 * signatures that disagree are two conventions, and a call through
 * the wrong one is wrong code.
 *
 * The named entries are kept beside the type until the declaration
 * is known not to be a definition; a definition's body binds them.
 */
static struct type *fntypes;

static void
freeNameList(struct name *p)
{
    struct name *next;

    while (p) {
        next = p->next;
        free(p);
        p = next;
    }
}

static int
fargsSame(struct farg *a, struct farg *b)
{
    while (a && b) {
        if (a->type != b->type)
            return 0;
        a = a->next;
        b = b->next;
    }
    return a == b;
}

static struct type *
fnAlloc(struct type *ret, struct farg *params, unsigned char variadic)
{
    struct type *t;
    unsigned char vf;

    vf = variadic ? TF_VARIADIC : 0;
    for (t = fntypes; t; t = t->next)
        if (t->sub == ret && (t->flags & TF_VARIADIC) == vf &&
            fargsSame((struct farg *)t->elem, params))
            return t;
    t = (struct type *)permalloc(sizeof(*t));
    t->flags = TF_FUNC | vf;
    t->sub = ret;
    t->count = 1;               /* elem is a farg list */
    t->elem = (struct name *)params;
    t->next = fntypes;
    fntypes = t;
    return t;
}

/*
 * The canonical type for a signature spelled as a parameter name
 * list.  The table is searched first, so a repeated signature does
 * not allocate its farg list only to throw it away.
 */
struct type *
fnType(struct type *ret, struct name *params, unsigned char variadic)
{
    struct type *t;
    struct name *p;
    struct farg *fa, *tail;
    unsigned char vf;

    vf = variadic ? TF_VARIADIC : 0;
    for (t = fntypes; t; t = t->next) {
        if (t->sub != ret || (t->flags & TF_VARIADIC) != vf)
            continue;
        fa = (struct farg *)t->elem;
        p = params;
        while (fa && p && fa->type == p->type) {
            fa = fa->next;
            p = p->next;
        }
        if (!fa && !p)
            return t;
    }
    fa = tail = NULL;
    for (p = params; p; p = p->next) {
        struct farg *f = (struct farg *)permalloc(sizeof(*f));
        f->type = p->type;
        f->next = NULL;
        if (tail)
            tail->next = f;
        else
            fa = f;
        tail = f;
    }
    return fnAlloc(ret, fa, vf);
}

/*
 * The parameter names of a definition, kept from the declarator until
 * the body has been emitted.  Keyed by the name entry: a file-scope
 * declarator is walked twice and both walks reach the same entry.
 */
struct fnparams {
    struct name *func;
    struct name *params;
    struct fnparams *next;
};
static struct fnparams *fnplist;

static void
fnparamsSet(struct name *func, struct name *params)
{
    struct fnparams *p;

    for (p = fnplist; p; p = p->next)
        if (p->func == func) {
            freeNameList(p->params);
            p->params = params;
            return;
        }
    p = (struct fnparams *)galloc(sizeof(*p));
    p->func = func;
    p->params = params;
    p->next = fnplist;
    fnplist = p;
}

struct name *
fnparamsGet(struct name *func)
{
    struct fnparams *p;

    for (p = fnplist; p; p = p->next)
        if (p->func == func)
            return p->params;
    return 0;
}

void
fnparamsFree(struct name *func)
{
    struct fnparams *p, **pp;

    for (pp = &fnplist; (p = *pp); pp = &p->next)
        if (p->func == func) {
            *pp = p->next;
            freeNameList(p->params);
            free(p);
            return;
        }
}

/*
 * declare()'s phases, one worker apiece.  It was the largest single
 * function in c0 - seventeen hundred instructions - and this compiler
 * does no lifetime analysis, by design: locals of phases that can
 * never overlap still shared one frame and two registers.  The
 * function boundary is the lifetime analysis.
 */

/*
 * The name being declared: struct member, redeclaration, shadow or
 * new entry, plus the bitfield width if one follows.  cur is on the
 * SYM coming in and past the bitfield (if any) going out.
 */
struct name *
symDecl(struct type *prefix, unsigned char struct_elem)
{
    struct name *nm;

    redeclOld = NULL;

    if (struct_elem) {
        /*
         * struct members: create name but DON'T add to
         * global names[] array
         */
        nm = (struct name *)galloc(sizeof(*nm));
        nm->id = cur.v.id;
        nm->type = prefix;
        nm->level = lexlevel;
        nm->is_tag = 0;
        nm->kind = kelem;  /* will be struct/union member */
        nm->w.m.offset = 0;
        nm->w.m.width = 0;
        nm->w.m.bitoff = 0;
        nm->next = 0;
        nm->u.init = 0;
#ifdef DEBUG
        if (VERBOSE(V_SYM)) {
            fdprintf(2, "struct_elem: %s (not added to names[])\n",
                     nameOf(nm->id));
        }
#endif
    } else {
        /* normal variable: add to global names[] array */
        /* Check if this name already exists at this scope */
        struct name *existing = findName(cur.v.id, 0);
        if (existing && existing->level == lexlevel) {
            /*
             * Name exists at current scope - check if it's a
             * function prototype
             */
            /*
             * A name can reach here with no type when an earlier
             * declaration was malformed - the entry was made and
             * then abandoned.  Treat it as a redeclaration rather
             * than dereferencing the missing type.
             */
            if (existing->type &&
                (existing->type->flags & TF_FUNC) && !existing->u.locals) {
                /* Reuse existing function declaration (prototype) */
                nm = existing;
                redeclOld = existing->type;
                /*
                 * Update type to the new one (definition may have
                 * full param list)
                 */
                /* But keep the existing name structure */
            } else if (lexlevel == 1 && existing->type &&
                       !existing->is_tag && existing->kind == kvar) {
                /*
                 * A file-scope variable declared again.  C allows it:
                 * one of them may say how big it is and the other need
                 * not, which is how an array is declared ahead of the
                 * definition that sizes it -
                 *
                 *	char foo[];
                 *	char foo[20];
                 *
                 * Reuse the entry as the function case above does and
                 * let the declarator finish; the two types are weighed
                 * against each other at the end, where both are known.
                 * Before this the second declaration made a second
                 * name and the tree said "dup name".
                 */
                nm = existing;
                redeclOld = existing->type;
            } else {
                /* Not a redeclaration we know how to merge */
                nm = newName(cur.v.id, kvar, prefix, 0);
            }
        } else if (existing && existing->level < lexlevel) {
            /*
             * Name exists at outer scope - this is shadowing.
             * Assign static_id so cc2 can distinguish variables.
             * Emitted as L<id> (not S<id> which is for statics).
             */
            nm = newName(cur.v.id, kvar, prefix, 0);
            nm->static_id = ++shadowCtr;
        } else {
            /* New name - create it */
            nm = newName(cur.v.id, kvar, prefix, 0);
            /*
             * Anything declared inside a nested block gets a
             * distinct name too, shadowing or not.  All of a
             * function's locals are hoisted into one list, and two
             * sibling blocks each declaring "b" would arrive there
             * as the same name - pass2 binds by name and would give
             * both the first one's slot.
             */
            if (lexlevel > 2 && !nm->is_tag)
                nm->static_id = ++shadowCtr;
        }
    }
    if (nm && lexlevel >= 2)
        nm->w.r.blkid = curblk();
    gettoken();

    if (cur.type == COLON) {    // check for bitfield
        gettoken();
        if (cur.type != NUMBER && cur.type != LNUMBER) {
            gripe(ER_D_BD);
        } else if (cur.v.numeric > MAXBITS) {
            gripe(ER_D_BM);
        } else {
            nm->kind = kbitfield;
            nm->w.m.width = cur.v.numeric;
        }
        gettoken();
    }
    return nm;
}

struct name *
prmDecl(void)
{
    unsigned short nameid;
    struct type *basetype, *param_type;
    unsigned char psclass;
    struct name *arg;
    struct dnode *ops;

    nameid = 0;

    psclass = parseSclass();

    /*
     * K&R implicit int, after a storage class - the same rule decl()
     * applies at file scope, at the one other place a storage class
     * can arrive with no type behind it:
     *
     *	f(a) register a; { }		f(a, b) register a; char *b; { }
     *
     * cpp's K&R pass turns those into "int f(register a)", which is
     * the ANSI spelling of the same thing and is what arrives here.
     * Without this the parameter had no base type, the list was
     * called malformed, and the parse gave up at the top of the
     * function - so a file lost every diagnostic after its first such
     * definition and reported thirty cascades instead.
     *
     * The test is what follows rather than what is missing, exactly
     * as at file scope: a declarator starts with a name, a star or a
     * parenthesis, and any of those means the type was left out.
     * Anything else is getbasetype()'s business.
     */
    basetype = 0;
    if (psclass && (cur.type == SYM || cur.type == STAR ||
        cur.type == LPAR))
        basetype = inttype;
    if (!basetype)
        basetype = getbasetype();
    if (!basetype) {
        gripe(ER_D_FA);
        return NULL;
    }

    ops = dparse(D_PARAM, &nameid, (struct name **)0, 0, basetype);
    param_type = dapply(basetype, ops, (struct name **)0);
    dfree(ops, (struct name *)0);

    /*
     * A parameter's array is adjusted to a pointer to its element,
     * and a parameter's function to a pointer to that function.  The
     * outermost one is the one adjusted; whatever is under it stays.
     * "int a[3][4]" is a pointer to an array of 4, and "int f()" is a
     * pointer to a function returning int.
     */
    if (param_type->flags & TF_ARRAY)
        param_type = getType(TF_POINTER, param_type->sub, 0);
    else if (param_type->flags & TF_FUNC)
        param_type = getType(TF_POINTER, param_type, 0);

    arg = createPrmEnt(nameid, param_type);
    if (psclass & SC_REGISTER)
        arg->sclass = SC_REGISTER;
    return arg;
}

/*
 * Parse a parameter list, cur just past the opening LPAR, through the
 * closing RPAR.  It builds the parameter entries and the variadic
 * flag, but not the function type: the declarator engine does not know
 * the return type until its operators have been applied.
 */
static void
dparams(struct name **paramsp, unsigned char *variadic)
{
    struct name *arg, *param_tail;

    *paramsp = NULL;
    *variadic = 0;
    param_tail = NULL;
    while (cur.type != RPAR && cur.type != E_O_F) {
        if (cur.type == ELLIPSIS) {
            gettoken();
            *variadic = 1;
            break;
        }
        arg = prmDecl();
        if (!arg)
            break;
        arg->next = NULL;
        if (param_tail)
            param_tail->next = arg;
        else
            *paramsp = arg;
        param_tail = arg;

        if (cur.type == COMMA) {
            gettoken();
            continue;
        }
        if (cur.type != RPAR) {
            gripe(ER_D_FA);
            break;
        }
    }
    expect(RPAR, ER_D_FA);
}

struct name *
declare(struct type **btp, unsigned char struct_elem)
{
    struct type *t, *base, *final;
    struct name *nm;
    struct dnode *ops;
    struct name *outerparams, *keep;

    /*
     * this will be primitive, enum, struct/union
     */
    t = getbasetype();
    if (t && *btp) {
        gripe(ER_T_DT);
        t = 0;
    }
    if (t)
        *btp = t;
    base = *btp;
    if (!base)
        return 0;       /* an empty declaration, or the caller's error */

    nm = 0;
    outerparams = 0;
    ops = dparse(D_DECLARE, (unsigned short *)0, &nm, struct_elem, base);
    final = dapply(base, ops, &outerparams);

    /*
     * A declaration may name nothing - a struct or enum tag
     * definition, or a bare "int;" - and that is legal.  Anything
     * else after the declarator is not.
     */
    if (!nm || (cur.type != ASSIGN && cur.type != BEGIN &&
                cur.type != COMMA && cur.type != SEMI &&
                cur.type != RPAR)) {
        if (cur.type != ASSIGN && cur.type != BEGIN &&
            cur.type != COMMA && cur.type != SEMI && cur.type != RPAR)
            gripe(ER_D_UT);
        dfree(ops, (struct name *)0);
        return 0;
    }

    nm->type = final;

    /*
     * Phase 2 is a second walk of the same source.  A file-scope
     * entry already carries the type phase 1 settled, including
     * anonymous aggregates and array extents inferred from
     * initializers; rebuilding it here can only make a different
     * type node for the same declaration.  Keep phase 1's.
     */
    if (phase == 2 && lexlevel == 1 && redeclOld)
        nm->type = redeclOld;

    /*
     * A function declaration keeps its parameter names for the body,
     * if one follows.  Phase 2 already has them from phase 1.
     */
    keep = 0;
    if (phase == 1 && (final->flags & TF_FUNC) && outerparams) {
        fnparamsSet(nm, outerparams);
        keep = outerparams;
    }
    dfree(ops, keep);

    /*
     * Two declarations of a name.
     *
     * The return type was checked and the parameter list was not:
     * compatFnTyp compares both and was thought too strict, because a
     * K&R declaration names no parameters - "extern short adds();"
     * ahead of "short adds(a, b)" - and the two are meant to agree.
     * But silence is not disagreement.  fnCompatible() gives an empty
     * parameter list every signature and compares the stated ones; a
     * stated list that disagrees is a hard error, because the two
     * declarations choose different argument and return conventions.
     */
    if (redeclOld && nm->type) {
        if ((nm->type->flags & TF_FUNC) && (redeclOld->flags & TF_FUNC)) {
            /*
             * Two prototypes must state the same signature.  A
             * definition is compared on the return width alone: its
             * parameter list is the language's old-style spelling,
             * often with no type written at all, and the prototype
             * is the better statement of the contract.  The
             * function-pointer checks are a different question and
             * are made at the pointer, where the convention is
             * chosen.
             */
            if (cur.type == BEGIN) {
                if (!sameRet(redeclOld->sub, nm->type->sub))
                    gripe(ER_D_RD);
            } else if (!fnCompatible(redeclOld, nm->type)) {
                gripe(ER_D_RD);
            }
        } else if ((nm->type->flags & TF_ARRAY) &&
                   (redeclOld->flags & TF_ARRAY)) {
            /*
             * Two spellings of the same array.  They have to agree
             * about the element; about the extent, either may be
             * silent, and a stated one wins.  Two different stated
             * ones do not agree at all.
             */
            if (!sameType(redeclOld->sub, nm->type->sub))
                gripe(ER_D_RD);
            else if (nm->type->count <= 0 && redeclOld->count > 0)
                nm->type = redeclOld;
            else if (nm->type->count > 0 && redeclOld->count > 0 &&
                     nm->type->count != redeclOld->count)
                gripe(ER_D_RD);
        } else if (!sameType(redeclOld, nm->type)) {
            gripe(ER_D_RD);
        }
    }

    return nm;
}

/*
 * Detect if current token starts a type cast expression
 *
 * Distinguishes between type casts and parenthesized expressions when
 * parsing '(' token. This is critical for correctly parsing cast expressions
 * vs. grouped expressions:
 *
 * Disambiguation examples:
 *   - (int)x      -> type cast (starts with type keyword)
 *   - (foo)x      -> type cast if foo is typedef, expression otherwise
 *   - (x + y)     -> parenthesized expression (starts with identifier/expression)
 *   - (int*)p     -> type cast (starts with type keyword)
 *
 * Detection strategy:
 *   1. Check for C type keywords (int, char, struct, etc.)
 *   2. Check if SYM token is a typedef name in symbol table
 *
 * Typedef handling:
 *   - Looks up identifier in names[] array
 *   - Checks if kind is tdef (typedef)
 *   - Enables casts with user-defined type names: (foo_t)x
 *
 * Used by:
 *   - Expression parser when encountering '(' to decide parse path
 *   - Cast expression parsing (parseTypeName)
 *
 * Returns:
 *   1 if current token could start a type cast
 *   0 if current token starts a parenthesized expression
 */
char
isCastStart(void)
{
    /* Check for type keywords */
    if (isTypeToken(cur.type)) {
        return 1;
    }

    /* typedef names cannot reach here: cpp dissolves them */
    return 0;
}

/*
 * The declarator engine.
 *
 * Named declarators (declare()) and abstract type names
 * (parseTypeName()) are the same grammar: a run of '*' prefixes, a
 * direct declarator, and a run of '[' and '(' suffixes.  The only
 * difference is that an abstract declarator has no identifier.
 *
 * Parse that grammar into a list of operators in the order they must
 * be applied to the base type.  Writing the operators down first,
 * rather than building types while the tokens are still arriving, is
 * what lets the two callers share one engine and what makes an
 * abstract declarator exact: (*)[10] is the same operator sequence as
 * (*p)[10], just without the p.
 *
 * The operator order is the one the declarator spells:
 *   - leading '*'s apply first, in source order;
 *   - a parenthesised direct declarator's outer suffixes apply before
 *     the operators inside the parentheses;
 *   - suffixes apply right to left, so int a[3][4] is 3 arrays of 4.
 * dapply() then walks the list once, wrapping the base type.
 */
#define D_PTR   1
#define D_ARY   2
#define D_FUN   3

struct dnode {
    unsigned char dop;
    unsigned char variadic;
    int dim;
    struct name *params;
    struct dnode *next;
};

static struct dnode *
dnew(unsigned char dop)
{
    struct dnode *n = (struct dnode *)galloc(sizeof(*n));
    n->dop = dop;
    return n;
}

static struct dnode *
dappend(struct dnode *head, struct dnode *tail)
{
    struct dnode *p;

    if (!head)
        return tail;
    if (!tail)
        return head;
    for (p = head; p->next; p = p->next)
        ;
    p->next = tail;
    return head;
}

/*
 * The suffixes of a declarator, right to left.  Cur is at the first
 * suffix token; the list is built by pushing each new node in front,
 * which is exactly the reverse of the source order dapply() wants.
 */
static struct dnode *
dsuffix(void)
{
    struct dnode *head = NULL;

    while (cur.type == LBRACK || cur.type == LPAR) {
        struct dnode *n;

        if (cur.type == LBRACK) {
            gettoken();
            n = dnew(D_ARY);
            if (cur.type == RBRACK)
                n->dim = -1;
            else {
                parseConst(RBRACK);
                n->dim = (int)constVal;
            }
            expect(RBRACK, ER_D_AD);
        } else {
            struct name *params;
            unsigned char variadic;

            gettoken();
            dparams(&params, &variadic);
            n = dnew(D_FUN);
            n->params = params;
            n->variadic = variadic;
        }
        n->next = head;
        head = n;
    }
    return head;
}

/*
 * Parse a declarator, cur at its first token (after the base type).
 * Returns the operator list in application order and, for a named
 * declarator, the name entry symDecl() made at the identifier.
 * D_ABSTRACT suppresses the identifier and makes this the type-name
 * parser; D_PARAM captures a parameter name without a symbol-table entry.
 */
static struct dnode *
dparse(int namemode, unsigned short *nameid, struct name **namep,
    int struct_elem, struct type *base)
{
    struct dnode *head = NULL;
    struct type *t = base;

    while (cur.type == STAR) {
        gettoken();
        t = getType(TF_POINTER, t, 0);
        head = dappend(head, dnew(D_PTR));
    }

    if (cur.type == LPAR) {
        gettoken();
        if (cur.type == STAR || cur.type == LPAR ||
            (namemode != D_ABSTRACT && cur.type == SYM)) {
            struct dnode *inner, *suf;

            inner = dparse(namemode, nameid, namep, struct_elem, base);
            expect(RPAR, ER_D_DP);
            suf = dsuffix();
            head = dappend(head, suf);
            head = dappend(head, inner);
        } else {
            /*
             * An abstract function type with no direct declarator,
             * "int (void)".  The '(' is the function suffix; the
             * tokens after it are the parameter list.
             */
            struct name *params;
            unsigned char variadic;
            struct dnode *n;

            dparams(&params, &variadic);
            n = dnew(D_FUN);
            n->params = params;
            n->variadic = variadic;
            head = dappend(head, n);
            head = dappend(head, dsuffix());
        }
    } else if (cur.type == SYM) {
        if (namemode == D_ABSTRACT) {
            gripe(ER_D_UT);
            gettoken();
        } else if (namemode == D_PARAM) {
            *nameid = cur.v.id;
            gettoken();
        } else {
            *namep = symDecl(t, struct_elem);
        }
        head = dappend(head, dsuffix());
    } else {
        head = dappend(head, dsuffix());
    }
    return head;
}

/*
 * Apply the operator list to the base type.  The last function
 * operator is the one whose parameter names a definition's body can
 * bind; *outerparams returns it so the caller can keep or free it.
 */
static struct type *
dapply(struct type *base, struct dnode *ops, struct name **outerparams)
{
    struct type *t = base;
    struct name *last = NULL;

    for (; ops; ops = ops->next) {
        switch (ops->dop) {
        case D_PTR:
            t = getType(TF_POINTER, t, 0);
            break;
        case D_ARY:
            t = getType(TF_ARRAY | TF_POINTER, t, ops->dim);
            break;
        case D_FUN:
            t = fnType(t ? t : inttype, ops->params, ops->variadic);
            last = ops->params;
            break;
        }
    }
    if (outerparams)
        *outerparams = last;
    return t;
}

static void
dfree(struct dnode *ops, struct name *keep)
{
    struct dnode *next;

    while (ops) {
        next = ops->next;
        if (ops->dop == D_FUN && ops->params != keep)
            freeNameList(ops->params);
        free(ops);
        ops = next;
    }
}

/*
 * Parse an abstract type name: casts, sizeof, and the other places
 * that name a type without a variable.  The declarator engine is the
 * same one declare() uses, with the identifier suppressed; that is
 * what makes (*)[10], (*)(void) and their combinations work here.
 *
 * getbasetype() consumes the base type, dparse() the declarator
 * operators, and dapply() builds the type.  The closing ')' of a
 * cast is the caller's, not this function's.
 */
struct type *
parseTypeName(void)
{
    struct type *base_type, *result_type;
    struct dnode *ops;

    /* Parse base type (int, char, struct foo, etc.) */
    base_type = getbasetype();
    if (!base_type) {
        /* No type specified - default to int */
        base_type = inttype;
    }

    ops = dparse(D_ABSTRACT, (unsigned short *)0, (struct name **)0, 0,
        base_type);
    result_type = dapply(base_type, ops, (struct name **)0);
    dfree(ops, (struct name *)0);
    return result_type;
}

/*
 * vim: tabstop=4 shiftwidth=4 expandtab:
 */
