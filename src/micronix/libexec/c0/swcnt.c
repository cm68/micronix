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
 * Count storage for streaming AST emission
 * Phase 1 records counts (arg counts, case counts, stmt counts).
 * Phase 2 retrieves them in FIFO order (same order they were pushed).
 */
static unsigned char countBuf[MAX_COUNTS];
static unsigned char countTop = 0;   /* write pointer for pushing */
static unsigned char countIdx = 0;   /* read pointer for popping (FIFO) */

void
pushCount(char c)
{
	if (countTop < MAX_COUNTS) {
		countBuf[countTop] = (unsigned char)c;
#ifdef DEBUG
		if (VERBOSE(V_PHASE1))
			fdprintf(2, "pushCount[%d] = %d %p (verify=%d)\n", countTop, c,
			         &countBuf[countTop], countBuf[countTop]);
#endif
		countTop++;
	}
}

/*
 * Reserve a slot now, fill it later.  Phase 2 reads the queue at
 * switch ENTRY - pre-order - but a switch's case count is only
 * known at its END.  Pushing at the end wrote nested functions'
 * counts in post-order and every nested switch read its
 * neighbour's: the outer table was built with the inner's count,
 * and the inner's leftover cases spilled into the outer, which is
 * where "duplicate case" came from - or a silent misdispatch when
 * the values happened not to collide.  Blocks solved this with
 * enterBlkCnt/storeBlkCnt; switches now do the same.
 */
int
reserveCount(void)
{
	if (countTop < MAX_COUNTS)
		return countTop++;
	return MAX_COUNTS - 1;
}

void
patchCount(int slot, char c)
{
	countBuf[slot] = (unsigned char)c;
}

char
popCount(void)
{
	if (countIdx < countTop) {
		char c = countBuf[countIdx++];
#ifdef DEBUG
		if (VERBOSE(V_PHASE2))
			fdprintf(2, "popCount[%d] = %d %p (top=%d)\n", countIdx - 1, c, &countBuf[countIdx-1], countTop);
#endif
		return c;
	}
#ifdef DEBUG
	fdprintf(2, "popCount: UNDERFLOW! (idx=%d top=%d)\n", countIdx, countTop);
#endif
	return 0;
}

void
resetCounts(void)
{
	countTop = 0;
	countIdx = 0;
}

/*
 * Everything the two phases hand between them, emptied.
 *
 * Phase 1 fills these and phase 2 reads them back by entry order, so
 * the read pointers restart while the write pointers stay - which is
 * right when the phases run over the whole file once each.  Run a
 * span at a time and the write pointers have to go back too, or the
 * next span's phase 2 reads the last span's counts: a block that held
 * sixteen statements was emitted as nine, the rest of it dropped.
 */
void
resetSpanCnts(void)
{
	resetCounts();
	resetSwitch();
}

/* Reset read pointer for phase 2 (preserves pushed values) */
void
resetCountIdx(void)
{
	countIdx = 0;
}

/* Forward declarations */
char *blockname(void);

