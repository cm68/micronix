/*
 * declaration parsing and top-level parse driver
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

/*
 * Parse a function definition
 *
 * Processes the function body following a function declarator. This function:
 *   1. Sets up function context for static variable mangling
 *   2. Pushes a new scope for the function body
 *   3. Installs function parameters into level 2 scope
 *   4. Parses the function body statement tree
 *   5. Emits the AST for pass 2 (code generation)
 *   6. Pops the function scope and cleans up
 *
 * Two-phase operation:
 *   Phase 1: Parse body to discover locals, don't build expr trees, don't emit
 *   Phase 2: Parse body, build trees, emit AST
 *
 * Parameter handling:
 *   - Parameters are read from f->type->elem (function type signature)
 *   - New name entries are created at level 2 with funarg kind
 *   - This separates type signature (normalized, name-independent) from
 *     actual parameter symbols (visible in function body)
 *
 * Function-scoped static variables:
 *   - Mangled name format: <file>_<func>_<var>_<counter>
 *   - Allocated in global data section with proper scoping
 *
 * Debug assertions:
 *   - Verifies lexlevel returns to 1 (global) after parsing
 *   - Verifies no local names remain in symbol table
 *
 * Parameters:
 *   f - Function name entry with type signature in f->type
 */

void
parsefunc(struct name *f)
{
	struct name *param;
	struct name *declf;
	struct name *params;
	struct name *phase1_func = NULL;
	struct name *gravemark;
	char cnt;

	/*
	 * The parameter names come from the declaration, not from the
	 * type: the type is the signature, and a signature is shared by
	 * every function of that shape.  fnparamsGet() holds this
	 * declaration's entries until the body has been emitted.
	 */
	declf = f;

	/* In phase 2, lookup the function definition from phase 1 to get
	 * its u.locals which contains locals for register allocation.
	 * The 'f' from declare() might be a new entry without u.locals. */
	if (phase == 2) {
		phase1_func = findName(f->id, 0);
		if (phase1_func && phase1_func->kind != kfdef)
			phase1_func = NULL;
		if (phase1_func) {
			f = phase1_func;  /* Use the phase 1 version with u.locals */
		}
	}
	params = fnparamsGet(f);

#ifdef DEBUG
	if (phase == 2 && VERBOSE(V_PHASE2))
		fdprintf(2, "func %s: exprs=%d\n", nameOf(f->id), exprCurCnt);
#endif

	// Set current function context for static variable name mangling
	curFunc = f;
	// staticCtr is file-global, not reset per function
	shadowCtr = 0;

	/* Snapshot the graveyard: everything popScope parks above this
	 * point belongs to this function's scopes and dies with it. */
	gravemark = deadNames;

	// Push a new scope for the function body
	pushScope();

	// Install function parameters into the scope at level 2
	// Read the declaration's parameter entries but create NEW entries at level 2
	if (f->type->flags & TF_FUNC) {
		for (param = params; param; param = param->next) {
			// Only add parameters with actual names (skip anonymous ones)
			if (param->id) {
				// Create a NEW name entry at level 2 (don't reuse type->elem)
				struct name *pn;

				pn = newName(param->id, kfunarg, param->type, 0);
				/*
				 * register survives the copy.  The declarator kept it
				 * on the prototype entry; this is the entry the
				 * allocator walks, and dropping it here is where the
				 * keyword used to silently die.
				 */
				if (pn && (param->sclass & SC_REGISTER))
					pn->sclass = SC_REGISTER;
			}
		}
	}

	// Consume the function body's opening brace
	expect(BEGIN, ER_S_CC);

	if (phase == 1) {
		/* Phase 1: Skip statement parsing, but capture locals.
		 * Locals have ref_count populated during parseExpr. */
#ifdef DEBUG
		if (VERBOSE(V_PHASE1))
			fdprintf(2, "parsefunc phase1: %s entering statement()\n",
			         nameOf(f->id));
#endif
		hlOpen();     /* nothing has taken HL from the first argument */
		statement();  /* Skips through function body */
#ifdef DEBUG
		if (VERBOSE(V_PHASE1))
			fdprintf(2, "parsefunc phase1: %s done\n", nameOf(f->id));
#endif
		f->kind = kfdef;
		f->u.locals = capLocals();  /* Capture before popScope */
	} else {
		/* Phase 2: Streaming emit - parse one statement at a time,
		 * emit immediately, free immediately.
		 * f->u.locals contains locals from phase 1 for register alloc. */
		emitFuncPre(f);     /* Emit header, params, locals, block prefix */
		cnt = statement();  /* Streams: parses, emits each stmt */
		astPut1(funcBodyCntOff, (unsigned char)cnt);
	}

	// Consume the function body's closing brace
	expect(END, ER_S_CC);

	// Pop the function scope
	popScope();
	/*
	 * The end of a span.  process() runs the two phases over a
	 * function at a time, so that phase 2 can free its locals before
	 * phase 1 discovers the next function's.
	 */
	spanStop = 1;

	/* Free this function's scope names now instead of at exit: the
	 * graveyard is LIFO, so entries above gravemark are all ours.
	 * Phase 1 already captured copies in f->u.locals; initializer
	 * exprs were freed when consumed; type->elem param entries are
	 * never on the lookup chain, so none of these are referenced. */
	while (deadNames != gravemark) {
		param = deadNames;
		deadNames = param->chain;
		free(param);
#ifdef DEBUG
		nameCurCnt--;
#endif
	}
	/* After phase 2 the function is fully emitted; the phase 1 local
	 * copies have served register allocation and can go too. */
	if (phase == 2 && f->kind == kfdef && f->u.locals) {
		freeLocals(f->u.locals);
		f->u.locals = NULL;
	}
	/* The body has been emitted.  The parameter names were the
	 * declaration's, not the type's; nothing refers to them now. */
	if (phase == 2) {
		fnparamsFree(f);
		if (declf != f)
			fnparamsFree(declf);
	}

	/*
	 * Debug assertion: verify we're back at global scope and all
	 * locals are cleaned up
	 */
#ifdef DEBUG
	if (lexlevel != 1) {
		fdprintf(2, "ASSERTION FAILED: lexlevel=%d after parsing "
		         "function %s (expected 1)\n", lexlevel, nameOf(f->id));
		fatal(ER_WTF);
	}
	/* Verify no local names remain in symbol table (phase 2 only) */
	/* In phase 1, names are preserved for phase 2 lookup */
	if (phase == 2) {
		struct name *n;
		for (n = names; n; n = n->chain) {
			if (n->level > 1) {
				fdprintf(2, "ASSERTION FAILED: found local name "
				         "'%s' at level %d after parsing "
				         "function %s\n",
				         nameOf(n->id), n->level, nameOf(f->id));
				fatal(ER_WTF);
			}
		}
	}
#endif

	// Clear current function context
	curFunc = NULL;
}

/*
 * Parse storage class specifiers in a declaration
 *
 * Storage class specifiers control visibility, lifetime, and storage
 * location of variables and functions. This function parses any combination
 * of storage class keywords and returns them as a bitmask.
 *
 * Recognized keywords:
 *   - extern:   External linkage (defined elsewhere)
 *   - static:   Internal linkage or persistent local storage
 *   - auto:     Automatic (stack) storage (default for locals)
 *   - register: Request register allocation (hint only)
 *   - typedef:  Type alias declaration
 *
 * Invalid combinations detected:
 *   - extern with static/auto/register (conflicting linkage)
 *   - register with static (conflicting storage)
 *   - static with auto (conflicting storage)
 *   - typedef with any storage class (typedef is not storage)
 *
 * Note: This function only handles parsing. The code generator determines
 * actual storage location based on context (global vs local) and storage
 * class.
 *
 * Returns:
 *   Bitmask of storage class flags (SC_EXTERN, SC_STATIC, etc.)
 */



/*
 * Parse a C source file at global scope
 *
 * This is the top-level entry point for parsing a translation unit.
 * It processes all global declarations (variables, functions, typedefs)
 * until EOF is reached.
 *
 * Initialization:
 *   1. Push global scope (level 1)
 *   2. Initialize basic types (char, int, long, void, etc.)
 *   3. Process declarations until EOF
 *
 * Declaration recognition:
 *   - Type keywords: int, char, struct, etc.
 *   - Storage class: extern, static, typedef, etc.
 *   - Typedef names: Previously declared type aliases
 *
 * Incremental emission:
 *   - Global variables are emitted to AST as they're parsed
 *   - Functions are emitted after their body is parsed
 *   - This avoids buffering entire program in memory
 *
 * Cleanup:
 *   - Pops global scope on completion
 *   - Debug builds verify all names properly cleaned up
 *   - Only basic types (level 0) should remain after parsing
 *
 * Error recovery:
 *   - Unrecognized tokens are skipped to prevent infinite loops
 *   - TOK_NONE tokens (from lexer errors) are consumed and ignored
 */
/*
 * One span: declarations until the end of a function definition, or
 * the end of the file.  The scope belongs to the caller - a span is
 * part of a file, not a file, and the globals it declares have to
 * still be there for the next one.
 */
void
parseSpan()
{

	spanStop = 0;
	while (cur.type != E_O_F) {
		while (cur.type == TOK_NONE) {
			gettoken();
		}
#ifdef DEBUG
		if (VERBOSE(V_PHASE1) && phase == 1 && cur.type == BEGIN)
			fdprintf(2, "P1 parse() found BEGIN at global\n");
#endif
		/* Check if current token looks like start of a declaration */
		/* Also check if it's a typedef name (SYM that's a typedef) */
		if ((cur.type >= INT && cur.type <= VOID) ||
			cur.type == STATIC || cur.type == REGISTER ||
			cur.type == AUTO || cur.type == EXTERN) {
			declaration();
		} else if (cur.type == ASM) {
			/* Global asm block - get text and emit directly */
			char *text = getAsmText();

			if (phase != 1 && text) {
				setSeg(SEG_TEXT);
				asmLine(text);
			}
			free(text);
		} else {
			/* Not a declaration - skip this token to avoid getting stuck */
#ifdef DEBUG
			if (VERBOSE(V_PHASE1) && phase == 1)
				fdprintf(2, "P1 parse() skip: cur.type=%d\n", cur.type);
#endif
			gettoken();
		}
		if (spanStop)
			return;
	}
}

/*
 * The whole file, as one span after another.
 */
void
parse()
{
	pushScope();
	while (cur.type != E_O_F)
		parseSpan();
	popScope();

	/*
	 * Debug assertion: verify all allocations have been freed
	 * after parsing file
	 */
#ifdef DEBUG
	if (lexlevel != 0) {
		fdprintf(2, "ASSERTION FAILED: lexlevel=%d after parsing "
		         "file (expected 0)\n", lexlevel);
		fatal(ER_WTF);
	}
	/* Verify only basic types remain in symbol table (level 0) */
	/* Skip in phase 1: names are preserved for phase 2 lookup */
	if (phase == 2) {
		struct name *n;
		int nonBasicCnt = 0;
		for (n = names; n; n = n->chain) {
			if (n->level > 0) {
				fdprintf(2, "WARNING: name '%s' at level %d "
				         "still in symbol table after "
				         "file parse\n",
				         nameOf(n->id), n->level);
				nonBasicCnt++;
			}
		}
		if (nonBasicCnt > 0) {
			fdprintf(2, "ASSERTION FAILED: found %d non-basic "
			         "names after parsing file\n", nonBasicCnt);
			fatal(ER_WTF);
		}
	}
#endif
}


/*
 * Free the graveyard.
 *
 * popScope cannot free a name on the spot because pending AST may
 * still point at it, so it parks it here instead.  At the end of a
 * span that is no longer true: the function has been emitted and its
 * exprs freed, and nothing outside it ever held a name below file
 * scope - capLocals keeps copies, by value, of everything a later
 * pass needs.  So the graveyard only has to hold one function's
 * worth, not the file's.
 *
 * fdef entries own their u.locals copies; initializer exprs were
 * freed when they were emitted.
 */
void
drainGraves()
{
	struct name *n;

	while (deadNames) {
		n = deadNames;
		deadNames = n->chain;
		if (n->kind == kfdef && n->u.locals)
			freeLocals(n->u.locals);
		free(n);
#ifdef DEBUG
		nameCurCnt--;
#endif
	}
}

/*
 * Clean up allocated memory after parsing, preserving basic types
 * Traverse chain and free non-basic (level > 0) names
 */
void
cleanupParse()
{
	struct name *n;

	/* Free non-basic names by traversing until we hit level 0 */
	while (names->level > 0) {
		n = names;
		names = n->chain;
		/* u.locals (for fdef) and u.init (for var) share a union */
		if (n->kind == kfdef) {
			if (n->u.locals)
				freeLocals(n->u.locals);
		} else {
			if (n->u.init)
				FreeExpr(n->u.init);
		}
		if (n->kind != kfunarg) {
			free(n);
#ifdef DEBUG
			nameCurCnt--;
#endif
		}
	}
	/* names now points to first basic type (level 0) */

	/* Whatever the last span left behind. */
	drainGraves();

	/* Types live in the permalloc arena and are never freed. */
}

/*
 * vim: tabstop=4 shiftwidth=4 expandtab:
 */
