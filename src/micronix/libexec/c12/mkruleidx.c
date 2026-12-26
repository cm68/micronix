/*
 * mkruleidx - emit the rule table's index, from the rule table.
 *
 * step subscripts ruleidx by a node's root opcode to find where that
 * op's rules begin, and walks them while the op holds.  That works
 * only if the table is sorted by root op with every op in one
 * unbroken run, and only if the index agrees with the table it
 * indexes.
 *
 * Neither can be left to a convention.  A rule filed outside its run
 * is not a rule that misbehaves - it is a rule that is never tried,
 * silently, and the symptom arrives much later as an expression the
 * compiler cannot build.  An index written by hand beside the table
 * is a second copy of what the table says, and the one that used to
 * live here - rulepat - had drifted sixty entries and named a
 * multiply for a program that had none.
 *
 * So this links against the table itself, walks it, refuses to emit
 * anything if the runs are broken, and writes the index out.  The
 * makefile runs it, so a misfiled rule stops the build with a message
 * naming the rule, rather than going quiet until someone writes the
 * expression that needed it.
 */
/*
 * The table generator is the one translation unit that sees the root
 * op and the replacement op in the rule struct.  Its makefiles compile
 * rules.c with -DRULEGEN to match; the pass's rules.o does not carry
 * those two fields, and linking that one here walks the table at the
 * wrong stride and emits an index with almost no runs in it.
 *
 * The default keeps a compiler footprint build - which compiles every
 * .c in the directory by itself - seeing the same shape rulesgen.o has.
 */
#ifndef RULEGEN
#define RULEGEN
#endif

#include <stdio.h>
#include "pass2.h"
#include "opcodes.h"
#include "rules.h"

#define NOPS	256
#define MAXRULES 1024

int
main(int argc, char **argv)
{
	static unsigned short first[NOPS];
	static unsigned char count[NOPS];
	static unsigned char ord[NOPS];
	static unsigned char closed[NOPS];
	static unsigned char ruleops[MAXRULES];
	static unsigned short repidx[MAXRULES];
	static unsigned char repval[MAXRULES];
	unsigned short i, n;
	unsigned char prev, op, nops, nrep;
	int bad = 0;

	/*
	 * A stale rulesgen.o, or a rules.o built without RULEGEN, would
	 * make the walk below read the table at the wrong stride and
	 * stop after a byte that happens to be zero.  The stamp in the
	 * RULEGEN object turns the second case into a link error; this
	 * catches the first, and the count below catches any other.
	 */
	if (rulegen_abi != (unsigned char)sizeof(struct rule)) {
		fprintf(stderr, "mkruleidx: struct rule is %u bytes here and %u in the rule table\n",
		    (unsigned)sizeof(struct rule), (unsigned)rulegen_abi);
		return 1;
	}

	nrep = 0;
	for (i = 0; i < NOPS; i++) {
		first[i] = 0;
		count[i] = 0;
		ord[i] = 0;
		closed[i] = 0;
	}

	prev = 0;
	for (n = 0; n < MAXRULES && rules[n].op; n++) {
		op = rules[n].op;

		if (op != prev) {
			if (closed[op]) {
				fprintf(stderr, "mkruleidx: rules[%u] carries op %u, which had already ended at an\n", (unsigned)n, (unsigned)op);
				fprintf(stderr, "           earlier run.  The table is sorted by root opcode and every\n");
				fprintf(stderr, "           op must be one unbroken run: a rule outside its run is\n");
				fprintf(stderr, "           never tried.  File it with the others of its op.\n");
				bad = 1;
			}
			if (prev) {
				count[prev] = (unsigned char)(n - first[prev]);
				closed[prev] = 1;
			}
			prev = op;
			first[op] = n;
		}
		ruleops[n] = op;
		/*
		 * The replacement op is the matched op unless this rule
		 * says otherwise; the table spells the difference with
		 * REPALT and keeps the exceptions here.  The R macro sets
		 * the bit from this same comparison, so it cannot drift.
		 */
		if (rules[n].rep != rules[n].op) {
			if (nrep >= MAXRULES) {
				fprintf(stderr, "mkruleidx: too many replacement exceptions\n");
				bad = 1;
			} else {
				repidx[nrep] = n;
				repval[nrep] = rules[n].rep;
				nrep++;
			}
		}
	}
	/*
	 * The table declares how many rules it holds, so a walk that
	 * stopped early is not an index with fewer runs - it is a table
	 * being read at the wrong stride.  Say which, rather than let the
	 * pass discover it one file at a time.
	 */
	if (n != rulegen_count) {
		fprintf(stderr, "mkruleidx: walked %u of %u rules - the table and the generator disagree about struct rule\n",
		    (unsigned)n, (unsigned)rulegen_count);
		return 1;
	}
	if (prev) {
		count[prev] = (unsigned char)(n - first[prev]);
		closed[prev] = 1;
	}

	if (bad)
		return 1;

	nops = 0;
	for (i = 0; i < OPMAP_LO; i++)
		if (count[i])
			ord[i] = (unsigned char)(++nops);
	for (i = OPMAP_BASE; i < OPMAP_BASE + OPMAP_HI; i++)
		if (count[i])
			ord[i] = (unsigned char)(++nops);
	for (i = 0; i < NOPS; i++)
		if (count[i] && !ord[i]) {
			fprintf(stderr, "mkruleidx: rules rooted at op %u, outside the\n", (unsigned)i);
			fprintf(stderr, "           %d..%d and %d..%d maps\n",
			    0, OPMAP_LO - 1, OPMAP_BASE, OPMAP_BASE + OPMAP_HI - 1);
			return 1;
		}

	printf("/*\n");
	printf(" * GENERATED by mkruleidx from rules.c - do not edit.\n");
	printf(" *\n");
	printf(" * %u rules in %u runs, checked to be one unbroken run per op\n",
	    (unsigned)n, (unsigned)nops);
	printf(" * when this was made.  ruleord maps an op to a run slot (1-based,\n");
	printf(" * 0 = none); the slot picks its first rule and length.\n");
	printf(" */\n");
	printf("#include \"pass2.h\"\n");
	printf("#include \"rules.h\"\n\n");

	printf("unsigned char ruleord_lo[%d] = {", OPMAP_LO);
	for (i = 0; i < OPMAP_LO; i++) {
		if (i % 12 == 0)
			printf("\n\t");
		printf("%3u, ", (unsigned)ord[i]);
	}
	printf("\n};\n");
	printf("unsigned char ruleord_hi[%d] = {", OPMAP_HI);
	for (i = 0; i < OPMAP_HI; i++) {
		if (i % 12 == 0)
			printf("\n\t");
		printf("%3u, ", (unsigned)ord[OPMAP_BASE + i]);
	}
	printf("\n};\n\n");

	printf("unsigned short rulestart[%u] = {", (unsigned)nops);
	{
		unsigned char k = 0;

		for (i = 0; i < OPMAP_LO; i++)
			if (ord[i]) {
				if (k % 8 == 0)
					printf("\n\t");
				printf("%5u, ", (unsigned)first[i]);
				k++;
			}
		for (i = OPMAP_BASE; i < OPMAP_BASE + OPMAP_HI; i++)
			if (ord[i]) {
				if (k % 8 == 0)
					printf("\n\t");
				printf("%5u, ", (unsigned)first[i]);
				k++;
			}
	}
	printf("\n};\n\n");

	printf("unsigned char rulecount[%u] = {", (unsigned)nops);
	{
		unsigned char k = 0;

		for (i = 0; i < OPMAP_LO; i++)
			if (ord[i]) {
				if (k % 12 == 0)
					printf("\n\t");
				printf("%3u, ", (unsigned)count[i]);
				k++;
			}
		for (i = OPMAP_BASE; i < OPMAP_BASE + OPMAP_HI; i++)
			if (ord[i]) {
				if (k % 12 == 0)
					printf("\n\t");
				printf("%3u, ", (unsigned)count[i]);
				k++;
			}
	}
	printf("\n};\n\n");

	printf("struct repalt repalt[%u] = {", (unsigned)(nrep ? nrep : 1));
	if (!nrep)
		printf("\n\t{0, 0}");
	for (i = 0; i < nrep; i++) {
		if (i % 4 == 0)
			printf("\n\t");
		printf("{%4u, %3u}, ", (unsigned)repidx[i], (unsigned)repval[i]);
	}
	printf("\n};\n");
	printf("unsigned char repaltn = %u;\n\n", (unsigned)nrep);

	printf("#ifdef DEBUG\n");
	printf("unsigned short nrules = %u;\n", (unsigned)n);
	printf("unsigned char ruleop[%u] = {", (unsigned)n);
	for (i = 0; i < n; i++) {
		if (i % 12 == 0)
			printf("\n\t");
		printf("%3u, ", (unsigned)ruleops[i]);
	}
	printf("\n};\n");
	printf("#endif\n");

	/*
	 * The index goes to the makefile's redirect, and a full filesystem
	 * fails every write after the first.  printf only records that in
	 * stdout's error flag; without this check the generator returns
	 * zero with a truncated file, and the next thing to notice is a
	 * code generator with half a rule table.
	 *
	 * fflush first: the target's stdout is unbuffered, but the host
	 * build's is not, and that is where the error would still be
	 * sitting.  perror names ENOSPC rather than leaving the build with
	 * a bare "Error code 1".
	 */
	if (fflush(stdout) == EOF || ferror(stdout)) {
		perror("mkruleidx: write");
		return 1;
	}
	return 0;
}
