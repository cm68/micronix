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

/*
 * The switch table is built by the emitting pass now.  Phase 1 only
 * skips the body; phase 2 creates an entry when it reaches the switch,
 * records the case sections as it emits them, and patches the counts
 * into the AST as each one closes.
 */
void
resetSwitch(void)
{
	if (swList) {
		free(swList);
		swList = 0;
	}
	swCount = 0;
	swCapacity = 0;
	swDepth = 0;
}

void
pushSwitch(void)
{
	unsigned char idx;
	struct swtab *sw;

	if (swDepth >= MAX_SWDEPTH)
		return;		/* nesting too deep */
	if (swCount >= swCapacity) {
		int newcap = swCapacity + SW_INIT_SWS;
		struct swtab *newlist = realloc(swList, newcap * sizeof(*newlist));

		if (!newlist)
			fatal(ER_NOMEM);
		swList = newlist;
		swCapacity = (unsigned char)newcap;
	}
	idx = swCount++;
	sw = &swList[idx];
	sw->count = 0;
	sw->lastbase = 0;
	sw->lastoff = 0;
	swStack[swDepth++] = idx;
}

void
popSwitch(void)
{
	if (swDepth > 0)
		swDepth--;
}

void
resetSpanCnts(void)
{
	resetSwitch();
}
