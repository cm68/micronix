/*
 * switch bookkeeping and the phase-1/phase-2 statement counters,
 * split from parse.c so no single translation unit carries the
 * statement parser and its ledgers.
 */

#include <stdlib.h>
#include "p1core.h"
#include "p1name.h"
#include "p1stmt.h"
#include "p1lex.h"
#include "p1parse.h"


void resetSwitch(void) {
    register struct swtab *sw = swList;
    unsigned char n = swCount + 1;
    /* Free all allocated switch case arrays */
    while (--n) {
        if (sw->cases)
            free(sw->cases);
        sw++;
    }
    /* Free the switch list itself */
    if (swList) {
        free(swList);
        swList = 0;
    }
    swCount = 0;
    swCapacity = 0;
    swDepth = 0;
    swEmitIdx = 0;
    swEmitDepth = 0;
}

void pushSwitch(void) {
    unsigned char idx;
    struct swtab *sw;

    if (swDepth >= MAX_SWDEPTH)
        return;  /* nesting too deep */

    /* Grow swList if needed */
    if (swCount >= swCapacity) {
        int newcap = swCapacity + SW_INIT_SWS;
        struct swtab *newlist = realloc(swList, newcap * sizeof(struct swtab));
        if (!newlist)
            fatal(ER_NOMEM);
        swList = newlist;
        swCapacity = newcap;
    }

    idx = swCount++;
    sw = &swList[idx];
    /* Allocate case array for this switch */
    sw->cases = (struct swcase *)galloc(SW_INIT_CASES * sizeof(struct swcase));
#ifdef DEBUG
#endif
    sw->count = 0;
    sw->capacity = SW_INIT_CASES;
    sw->num = idx;
    sw->base_stmts = 0;
    sw->emitIdx = 0;
    swStmtDepth[swDepth] = stmtNest;  /* record statement() depth at switch start */
    swStack[swDepth++] = idx;
}

/* Check if we're in the innermost switch's body statement() (not nested deeper) */
int atSwBodyStmt(void) {
    if (swDepth == 0) return 0;
    /* Switch body is one level deeper than where switch started */
#ifdef DEBUG
    if (VERBOSE(V_PHASE1))
    fdprintf(2, "atSwBodyStmt: stmtNest=%d swStmtDepth=%d result=%d\n",
             stmtNest, swStmtDepth[swDepth - 1],
             stmtNest == swStmtDepth[swDepth - 1] + 1);
#endif
    return stmtNest == swStmtDepth[swDepth - 1] + 1;
}

void popSwitch(void) {
    if (swDepth > 0)
        swDepth--;
}

/* Finalize previous case's stmt count before starting a new case */
void finishCase(unsigned char stmt_cnt) {
    if (swDepth > 0) {
        unsigned char idx = swStack[swDepth - 1];
        struct swtab *sw = &swList[idx];
        if (sw->count > 0) {
            sw->cases[sw->count - 1].stmts = stmt_cnt - sw->base_stmts;
#ifdef DEBUG
            if (VERBOSE(V_PHASE1))
            fdprintf(2, "finishCase: sw[%d].cases[%d].stmts = %d - %d = %d\n",
                     idx, sw->count - 1, stmt_cnt, sw->base_stmts,
                     sw->cases[sw->count - 1].stmts);
#endif
        }
        sw->base_stmts = stmt_cnt;
    }
}

void addCase(unsigned char stmt_cnt) {
    unsigned char idx;
    struct swtab *sw;
    register struct swcase *cp;

    if (swDepth == 0)
        return;

    idx = swStack[swDepth - 1];
    sw = &swList[idx];

    /* Grow cases array if needed */
    if (sw->count >= sw->capacity) {
        int newcap;
        struct swcase *newcases;

    
        newcap = sw->capacity + SW_INIT_CASES;
        if (newcap > 255)
            newcap = 255;
        if (newcap <= sw->capacity)
            fatal(ER_NOMEM);            /* 255 cases is the ceiling */
        newcases = realloc(sw->cases, newcap * sizeof(struct swcase));
        if (!newcases)
            fatal(ER_NOMEM);
        sw->cases = newcases;
        sw->capacity = newcap;
    }

    cp = &sw->cases[sw->count];
    /* Finalize previous case if any */
    if (sw->count > 0) {
        cp[-1].stmts = stmt_cnt - sw->base_stmts;
#ifdef DEBUG
        if (VERBOSE(V_PHASE1))
        fdprintf(2, "addCase: finalize sw[%d].cases[%d].stmts = %d - %d = %d\n",
                 idx, sw->count - 1, stmt_cnt, sw->base_stmts,
                 cp[-1].stmts);
#endif
    }
    sw->base_stmts = stmt_cnt;
    /* Add new case */
    cp->is_default = 0;
    cp->stmts = 0;  /* will be set by next case or popSwitch */
#ifdef DEBUG
    if (VERBOSE(V_PHASE1))
    fdprintf(2, "addCase: add sw[%d].cases[%d] base=%d\n",
             idx, sw->count, sw->base_stmts);
#endif
    sw->count++;
}

void addDefault(unsigned char stmt_cnt) {
    unsigned char idx;
    struct swtab *sw;
    register struct swcase *cp;

    if (swDepth == 0)
        return;

    idx = swStack[swDepth - 1];
    sw = &swList[idx];

    /* Grow cases array if needed */
    if (sw->count >= sw->capacity) {
        int newcap;
        struct swcase *newcases;

    
        newcap = sw->capacity + SW_INIT_CASES;
        if (newcap > 255)
            newcap = 255;
        if (newcap <= sw->capacity)
            fatal(ER_NOMEM);            /* 255 cases is the ceiling */
        newcases = realloc(sw->cases, newcap * sizeof(struct swcase));
        if (!newcases)
            fatal(ER_NOMEM);
        sw->cases = newcases;
        sw->capacity = newcap;
    }

    cp = &sw->cases[sw->count];
    /* Finalize previous case if any */
    if (sw->count > 0) {
        cp[-1].stmts = stmt_cnt - sw->base_stmts;
#ifdef DEBUG
        if (VERBOSE(V_PHASE1))
        fdprintf(2, "addDefault: finalize sw[%d].cases[%d].stmts = %d - %d = %d\n",
                 idx, sw->count - 1, stmt_cnt, sw->base_stmts,
                 cp[-1].stmts);
#endif
    }
    sw->base_stmts = stmt_cnt;
    /* Add default */
    cp->is_default = 1;
    cp->stmts = 0;  /* will be set by next case or popSwitch */
#ifdef DEBUG
    if (VERBOSE(V_PHASE1))
    fdprintf(2, "addDefault: add sw[%d].cases[%d] base=%d\n",
             idx, sw->count, sw->base_stmts);
#endif
    sw->count++;
}


/*
 * Reset the per-span switch table.  The statement counts now live in
 * the emitted blocks themselves, patched as they close.
 */
void
resetSpanCnts(void)
{
	resetSwitch();
}

/* Forward declarations */
char *blockname(void);

