/*
 * pool.c - merge identical string literals
 *
 * c1 gives every string literal its own strN label and never looks
 * back, so a file that spells the same template twice carries it
 * twice: rules.c was carrying 270 duplicates, twenty-three hundred
 * bytes of them.  These labels are the compiler's own literal pool -
 * never written, file-local, and C says identical literals may share
 * storage - so merging them is not an optimization of the program,
 * just of the spelling.
 *
 * Two passes.  The scan reads the whole file collecting each strN
 * block's position and a hash of its data lines; a hash match is
 * confirmed by re-reading both spans, so a collision can slow the
 * scan but never merge two different strings.  The main pass then
 * drops the duplicate blocks and rewrites references - outside
 * quotes only, because the corpus itself contains "str%d".
 *
 * The state is two fields per string id - a long offset/map and a
 * 16-bit hash - with only the first 256 ids in static storage and
 * further chunks allocated only when a file reaches them.  The hash
 * folds its high bits back in on every byte; an 8-bit shift-only hash
 * kept just the last three characters, so every .db line collided and
 * the pool scan became quadratic.
 */
#include <string.h>
#include <stdlib.h>
#include "peep.h"

/*
 * Sized to the largest file the compiler's sources produce: the
 * high-water id is 689 in pass2/rules.s (the older uncompressed form
 * had the same maximum), and the next largest source stays under 141.
 *
 * Overflow is the gentlest kind there is - "too rich for the table:
 * no pooling", a missed optimisation and not an error - so this can
 * be sized to what is seen rather than to what might arrive.
 */
#define POOLMAX	704

/*
 * spos holds the data offset while scanning; after the scan a merged
 * label is marked -(survivor + 2) and a label with no data stays -1.
 * So the offset itself says whether there is a block and where a
 * duplicate resolves - no separate length or map arrays.
 *
 * The first 256 ids live in static storage; only a file with more
 * labels than that pays for the overflow chunks, and there only for
 * the chunk it reaches.  Most files stay below 64 labels.
 */
#define POOLBASE	256
static long spos0[POOLBASE];
static unsigned short shash0[POOLBASE];
static long *spos_ch[POOLMAX / POOLBASE + 1];
static unsigned short *shash_ch[POOLMAX / POOLBASE + 1];
#define SPOS(i) (spos_ch[(i) >> 8][(i) & (POOLBASE - 1)])
#define SHASH(i) (shash_ch[(i) >> 8][(i) & (POOLBASE - 1)])
static int nstr;			/* highest id seen + 1 */

static void
growpool(int id)
{
	int base, n, i, c;
	long *sp;
	unsigned short *sh;

	if (id < POOLBASE)
		return;
	c = id >> 8;
	if (spos_ch[c])
		return;
	base = id & ~(POOLBASE - 1);
	n = POOLMAX - base;
	if (n > POOLBASE)
		n = POOLBASE;
	sp = malloc(n * sizeof(long));
	sh = malloc(n * sizeof(unsigned short));
	if (!sp || !sh) {
		errout("peep: out of memory\n");
		exit(1);
	}
	for (i = 0; i < n; i++) {
		sp[i] = 0;
		sh[i] = 0;
	}
	spos_ch[c] = sp;
	shash_ch[c] = sh;
}

static int poolon;			/* tables valid */

long poolmerged;

/* the id when the line is exactly "strN:", else -1 */

int
strlabel(char *line)
{
	int id = 0;
	char *p = line;

	if (p[0] != 's' || p[1] != 't' || p[2] != 'r')
		return -1;
	p += 3;
	if (*p < '0' || *p > '9')
		return -1;
	while (*p >= '0' && *p <= '9')
		id = id * 10 + (*p++ - '0');
	if (p[0] != ':' || (p[1] != '\n' && p[1] != '\0'))
		return -1;
	return id;
}

/* a data line belonging to a literal block: whitespace then .db */
int
isdata(char *line)
{
	while (*line == ' ' || *line == '\t')
		line++;
	return line[0] == '.' && line[1] == 'd' && line[2] == 'b';
}

/*
 * Are two blocks byte-identical?  Re-read both spans and compare the
 * raw text.  The hash brought us here; this is what makes a merge a
 * fact rather than a probability.
 */
int
sameblock(int a, int b)
{
	/*
	 * Data lines, not any line: a .db is under KLEN and a comment
	 * that splits here splits the same way on both sides, so the
	 * comparison still answers the question it was asked.
	 */
	char la[KLEN], lb[KLEN];
	long save = intell();
	long pa = SPOS(a), pb = SPOS(b);
	int same = 1, da, db;

	for (;;) {
		inseek(pa);
		if (!ingets(la, sizeof(la)))
			da = 0;
		else {
			da = isdata(la);
			pa = intell();
		}
		inseek(pb);
		if (!ingets(lb, sizeof(lb)))
			db = 0;
		else {
			db = isdata(lb);
			pb = intell();
		}
		if (!da || !db) {
			if (da != db)
				same = 0;
			break;
		}
		if (strcmp(la, lb) != 0) {
			same = 0;
			break;
		}
	}
	inseek(save);
	return same;
}

/*
 * Scan the file, fill the tables, decide the survivors.  Called once
 * before the window starts; leaves the stream rewound.
 */
void
poolscan(void)
{
	/*
	 * Only labels and .db lines are looked for, and both are well
	 * under KLEN.  A long comment split across two reads is two
	 * lines that match neither test, which is what one line that
	 * matched neither would have done.
	 */
	char line[KLEN];
	int id, i, j, n;
	long at;
	unsigned short h;
	char *p;

	nstr = 0;
	poolon = 0;
	spos_ch[0] = spos0;
	shash_ch[0] = shash0;
	id = -1;
	while ((at = intell()), ingets(line, sizeof(line))) {
		i = strlabel(line);
		if (i >= 0) {
			if (i >= POOLMAX) {
				inseek(0);
				return;		/* too rich for the table: no pooling */
			}
			growpool(i);
			id = i;
			if (id >= nstr)
				nstr = id + 1;
			SPOS(id) = -1;
			SHASH(id) = 0;
			continue;
		}
		if (id >= 0 && isdata(line)) {
			if (SPOS(id) < 0)
				SPOS(id) = at;
			h = SHASH(id);
			for (p = line; *p; p++)
				h = (h << 3) + (h >> 13) + (unsigned char)*p;
			SHASH(id) = h;
		} else {
			id = -1;
		}
	}

	/* survivors: first block with each content keeps its label */
	n = 0;
	for (i = 0; i < nstr; i++) {
		if (SPOS(i) < 0)
			continue;
		for (j = 0; j < i; j++) {
			if (SPOS(j) < 0)
				continue;
			if (SHASH(i) == SHASH(j) && sameblock(i, j)) {
				SPOS(i) = -(long)(j + 2);
				poolmerged++;
				n++;
				break;
			}
		}
	}
	inseek(0);
	if (n > 0)
		poolon = 1;
}

/* is this line the label of a block that merged away? */
int
poolskip(char *line)
{
	int id;

	if (!poolon)
		return 0;
	id = strlabel(line);
	if (id < 0 || id >= nstr)
		return 0;
	return SPOS(id) <= -2;
}

/*
 * Rewrite strN references in an output line to their survivors.
 * Quoted spans pass through untouched - the corpus itself contains
 * "str%d" - and only a whole token strN is a reference: str5x is
 * somebody's identifier.
 */
void
poolmap(char *line, char *out, int outsz)
{
	char *d = out, *end = out + outsz - 16;
	char *p = line;
	int q = 0, id;
	char *tail;

	if (!poolon) {
		strcpy(out, line);
		return;
	}
	while (*p && d < end) {
		if (*p == '"')
			q = !q;
		if (!q && p[0] == 's' && p[1] == 't' && p[2] == 'r' &&
		    p[3] >= '0' && p[3] <= '9' &&
		    (p == line || !(p[-1] == '_' ||
		     (p[-1] >= 'a' && p[-1] <= 'z') ||
		     (p[-1] >= 'A' && p[-1] <= 'Z') ||
		     (p[-1] >= '0' && p[-1] <= '9')))) {
			id = 0;
			tail = p + 3;
			while (*tail >= '0' && *tail <= '9')
				id = id * 10 + (*tail++ - '0');
			if (id < nstr && SPOS(id) <= -2)
				id = (int)(-SPOS(id) - 2);
			d = fmtstr(d, "str%d", id);
			p = tail;
			continue;
		}
		*d++ = *p++;
	}
	*d = '\0';
}

/* vim: set tabstop=4 shiftwidth=4 noexpandtab: */
