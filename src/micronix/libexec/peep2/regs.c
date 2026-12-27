/*
 * regs.c - what an instruction reads and what it writes
 *
 * Every rule that removes an instruction has to show that nothing
 * wanted what it produced.  That is the whole of the danger in a
 * peephole: the pattern is easy to recognise and the proof that it is
 * safe to rewrite is where the bugs live.  So this is deliberately
 * pessimistic - an instruction that is not recognised is treated as
 * reading everything and writing nothing, which makes isdead() say no
 * and the rule decline to fire.
 *
 * The one piece of real knowledge encoded here is the leading
 * underscore.  A C function compiled by this tree is _name and takes
 * its arguments on the stack, so a call to one reads no registers and
 * destroys the caller-saved set.  The hand written helpers in libsrc -
 * lstde, swtab, swidx - have no underscore and do take arguments in
 * registers, so a call to one of those is assumed to read all of them.
 * Getting that backwards would silently delete the instruction that
 * set up a helper's argument.
 */
#include <string.h>
#include "peep.h"

/*
 * Register name to mask.  Longest first: ixh has to be tested before
 * ix, or "ixh" reads as ix followed by a stray h.
 */
static char *regname[] = {
	"ixh", "ixl", "iyh", "iyl",
	pstr3, pstr5, pstr16, pstr23, pstr27, "iy", "sp",
	pstr0, "b", pstr7, "d", "e", "h", "l",
	0
};

/* strlen of each, alongside: regat used to call strlen on every name
 * for every register it looked at, in the peephole's inner loop. */
static unsigned char reglen[] = {
	3, 3, 3, 3,
	2, 2, 2, 2, 2, 2, 2,
	1, 1, 1, 1, 1, 1, 1,
	0
};

static int regmask[] = {
	R_IX, R_IX, R_IY, R_IY,
	R_A | R_F, R_BC, R_DE, R_HL, R_IX, R_IY, 0,
	R_A, R_B, R_C, R_D, R_E, R_H, R_L,
	0
};

int
isalnum_(char c)
{
	unsigned char u = c | 32;

	return (u >= 'a' && u <= 'z') || (c >= '0' && c <= '9') || c == '_';
}

/*
 * The register named at p, or 0.  Only matches when the name is not
 * part of a longer word, so the label _hlthing is not read as hl.
 */
int
regat(char *p)
{
	int i, n;

	for (i = 0; regname[i]; i++) {
		n = reglen[i];
		if (strncmp(p, regname[i], n) == 0 && !isalnum_(p[n]))
			return regmask[i];
	}
	return 0;
}

/*
 * Every register mentioned anywhere in an operand, including the ones
 * inside a memory reference: (hl) reads hl, (ix+4) reads ix.  Used for
 * the read side, where naming a register at all is enough to count.
 */
int
allregs(char *p)
{
	int m = 0, r;

	while (*p) {
		if (isalnum_(*p)) {
			r = regat(p);
			if (r)
				m |= r;
			while (isalnum_(*p))
				p++;
			continue;
		}
		p++;
	}
	return m;
}

/*
 * The destination of an ld, which is written rather than read - unless
 * it is a memory reference, in which case the registers naming the
 * address are read and nothing is written.
 */
int
dstregs(char *p, int *rd)
{
	*rd = 0;
	if (*p == '(') {
		*rd = allregs(p);
		return 0;
	}
	return regat(p);
}

/* copy the mnemonic of insn into buf */
void
mnemof(char *insn, char *buf, int n)
{
	int i = 0;

	while (insn[i] && insn[i] != ' ' && i < n - 1) {
		buf[i] = insn[i];
		i++;
	}
	buf[i] = '\0';
}

/* the operand text, or "" */
char *
operof(char *insn)
{
	while (*insn && *insn != ' ')
		insn++;
	while (*insn == ' ')
		insn++;
	return insn;
}

/* the second operand of a two operand instruction, or "" */
char *
oper2(char *op)
{
	int depth = 0;

	while (*op) {
		if (*op == '(')
			depth++;
		else if (*op == ')')
			depth--;
		else if (*op == ',' && depth == 0)
			return op + 1;
		op++;
	}
	return op;
}

/* is this a call to a C function - underscore, arguments on the stack */
int
iscfn(char *op)
{
	return *op == '_';
}

/*
 * Is this memory reference one that any register can be loaded from?
 * (hl), (ix+d) and (iy+d) are; (nn) is not - the absolute form exists
 * only for a, and rewriting "ld a,(nn) / ld l,a" into "ld l,(nn)"
 * would be an instruction the assembler cannot encode.
 */
int
memok(char *p)
{
	int r;

	if (*p != '(')
		return 0;
	r = regat(p + 1);
	if (r == R_HL)
		return p[3] == ')';
	return r == R_IX || r == R_IY;
}

/*
 * Instructions that end a straight line run.  Analysis stops at one:
 * what happens after a branch depends on where it goes.
 */
int
isbranch(char *insn)
{
	char m[8];

	mnemof(insn, m, sizeof(m));
	return strcmp(m, pstr28) == 0 || strcmp(m, pstr29) == 0 ||
		strcmp(m, pstr36) == 0 || strcmp(m, pstr20) == 0 ||
		strcmp(m, pstr37) == 0 || strcmp(m, pstr38) == 0 ||
		strcmp(m, pstr43) == 0;
}

/*
 * A branch whose target is spelled as an offset from its own address -
 * "jr $+3", "jp m,$+7", "djnz $-2" - returns that offset (negative for a
 * backward loop) through *off and 1, or 0 if the instruction is not such
 * a branch.  A $+N target is a second entry into the straight-line run:
 * control reaches it by the jump as well as by falling through, so the
 * value state has to reset there.  A target spelled as a name is not this
 * case - the label it lands on already ends the run in peep.c.
 */
int
branchoffset(char *insn, int *off)
{
	char m[8];
	char *op, *t;

	mnemof(insn, m, sizeof(m));
	if (strcmp(m, pstr29) != 0 && strcmp(m, pstr28) != 0 &&
	    strcmp(m, pstr20) != 0)
		return 0;
	op = operof(insn);
	t = strchr(op, ',');
	if (t)
		t++;
	else
		t = op;
	while (*t == ' ')
		t++;
	if (*t != '$')
		return 0;
	return vnumber(t + 1, off);
}

/* the accumulator-only flag-writing instructions */
static int
isaflag(char *m)
{
	return strcmp(m, pstr31) == 0 || strcmp(m, pstr14) == 0 ||
	    strcmp(m, pstr15) == 0 || strcmp(m, pstr39) == 0 ||
	    strcmp(m, pstr41) == 0 || strcmp(m, pstr40) == 0 ||
	    strcmp(m, pstr42) == 0;
}

static int
isbitop(char *m)
{
	return strcmp(m, pstr46) == 0 || strcmp(m, pstr4) == 0 ||
	    strcmp(m, pstr32) == 0 || strcmp(m, pstr47) == 0;
}

static int
isincdec(char *m)
{
	return strcmp(m, pstr26) == 0 || strcmp(m, pstr19) == 0;
}

/*
 * What insn reads.  When in doubt, everything: an unrecognised
 * instruction must not let a rule conclude that a register is dead.
 */
int
reads(char *insn)
{
	char m[8];
	char *op, *o2;

	mnemof(insn, m, sizeof(m));
	op = operof(insn);
	o2 = oper2(op);

	if (strcmp(m, pstr30) == 0) {
		int rd;

		dstregs(op, &rd);
		return rd | allregs(o2);
	}
	if (strcmp(m, "lda") == 0)
		return allregs(o2);
	if (strcmp(m, "exts") == 0)
		return strcmp(op, "hl") == 0 ? R_HL : R_A;
	if (strcmp(m, "neg") == 0 && strcmp(op, "hl") == 0)
		return R_HL;		/* Z280 neg hl reads HL, unlike neg a */
	if (strcmp(m, pstr34) == 0)
		return allregs(op);
	if (strcmp(m, pstr33) == 0)
		return 0;
	if (strcmp(m, pstr8) == 0) {
		/*
		 * c1 prefixes a direct call with its reserved calling
		 * convention marker: "call po,name", "call pe,name" or
		 * "call p,name".  The first argument rides in A, which
		 * isdead() accounts for by name, and the rest are on the
		 * stack: the call reads no register.
		 */
		if (op[0] == 'p' &&
		    (op[1] == ',' ||
		     ((op[1] == 'o' || op[1] == 'e') && op[2] == ',')))
			return 0;
		return iscfn(op) ? 0 : R_CALL;
	}
	if (strcmp(m, pstr36) == 0)
		return R_HL | R_F;		/* the return value, and the condition */
	if (strcmp(m, pstr21) == 0)
		return allregs(op) | allregs(o2);
	/*
	 * exx reads all three pairs, because their values are not lost -
	 * they go to the primes and the matching exx brings them back.
	 * Saying so is what stops a rule deleting the instruction that
	 * set up the half of a long living in HL' across the swap.
	 *
	 * It reads nothing else, and that is the point of naming it at
	 * all: unrecognised, it read everything, and A, the flags and
	 * both index registers became invisible past the first exx of a
	 * 32-bit sequence.  None of the four is banked.
	 */
	if (strcmp(m, pstr22) == 0)
		return R_BC | R_DE | R_HL;
	if (strcmp(m, pstr2) == 0 || strcmp(m, pstr1) == 0 ||
		strcmp(m, pstr44) == 0) {
		int r = allregs(op) | allregs(o2);
		if (strcmp(m, pstr1) == 0 || strcmp(m, pstr44) == 0)
			r |= R_F;
		return r;
	}
	if (isbitop(m) || strcmp(m, pstr13) == 0)
		return R_A | allregs(op);
	if (isincdec(m))
		return allregs(op);
	if (strcmp(m, pstr28) == 0 || strcmp(m, pstr29) == 0)
		return allregs(op) | R_F;
	if (isaflag(m))
		return R_A | R_F;
	if (strcmp(m, "nop") == 0)
		return 0;

	return ~0;					/* unknown: assume it wants everything */
}

/*
 * What insn writes.  Unknown instructions write nothing, which is the
 * pessimistic answer here: a register only counts as dead once
 * something is known to have overwritten it.
 */
int
writes(char *insn)
{
	char m[8];
	char *op, *o2;
	int rd;

	mnemof(insn, m, sizeof(m));
	op = operof(insn);
	o2 = oper2(op);

	if (strcmp(m, pstr30) == 0)
		return dstregs(op, &rd);
	if (strcmp(m, "lda") == 0)
		return dstregs(op, &rd);
	if (strcmp(m, "exts") == 0)
		return strcmp(op, "hl") == 0 ? R_DE : R_HL;
	if (strcmp(m, "neg") == 0 && strcmp(op, "hl") == 0)
		return R_HL | R_F;	/* Z280 neg hl writes HL and flags */
	if (strcmp(m, pstr33) == 0)
		return allregs(op);
	if (strcmp(m, pstr34) == 0)
		return 0;
	if (strcmp(m, pstr8) == 0) {
		/*
		 * fenter is ours and touches only hl and iy.  Claiming the
		 * whole caller-saved set for it would be the dangerous
		 * direction of wrong: a later rule would read that as "a is
		 * overwritten here" and delete the instruction that set it.
		 */
		if (strcmp(op, "fenter") == 0)
			return R_HL | R_IY;
		return R_CALL;
	}
	if (strcmp(m, pstr21) == 0)
		return allregs(op) | allregs(o2);
	/* and it writes all three: what comes back is not what went in */
	if (strcmp(m, pstr22) == 0)
		return R_BC | R_DE | R_HL;
	if (strcmp(m, pstr2) == 0 || strcmp(m, pstr1) == 0 ||
		strcmp(m, pstr44) == 0) {
		int w = 0;
		if (*op == '(')
			return R_F;
		w = regat(op);
		return w | R_F;
	}
	if (isbitop(m))
		return R_A | R_F;
	if (strcmp(m, pstr13) == 0)
		return R_F;
	if (isincdec(m)) {
		int w;
		if (*op == '(')
			return R_F;
		w = regat(op);
		/* the 16 bit forms leave the flags alone */
		if (w == R_BC || w == R_DE || w == R_HL || w == R_IX ||
			w == R_IY || w == 0)
			return w;
		return w | R_F;
	}
	if (isaflag(m))
		return R_A | R_F;

	return 0;					/* unknown: nothing is proved overwritten */
}

/*
 * The window index of the label named by p - the operand of a jump - or
 * -1.  Matches the whole name, so a jump to _foo does not land on _foob.
 */
static int
findlabel(char *p)
{
	int i, n;

	while (*p == ' ')
		p++;
	n = strlen(p);
	for (i = 0; i < nwin; i++) {
		if (win[i].kind != L_LABEL)
			continue;
		if (strncmp(win[i].key, p, n) == 0 && win[i].key[n] == ':')
			return i;
	}
	return -1;
}

/*
 * c1's statement-boundary contract, in the text: a trailing
 * ";@dead a,f" on an unconditional jump says nothing in A or the flags
 * is wanted past it (c1/parseast.c, deadnote).  The comment never
 * reaches the key, because normalise stops at the semicolon, and the
 * assembler strips it; only this scan reads it.  It is what lets a run
 * of ld (ix+d),0 become xor a / ld (ix+d),a without following the jump
 * to a target the window cannot see.  A function containing inline
 * asm carries no such mark.
 */
static int
deadmarked(int i)
{
	char *p;

	if (!win[i].text)
		return 0;
	for (p = win[i].text; *p; p++)
		if (*p == ';' && strncmp(p, ";@dead", 6) == 0)
			return 1;
	return 0;
}

/*
 * A call whose first argument the prototype passes in A reads A.  c1
 * marks those call lines with ";@argA".  Without the mark the model
 * says a call reads no registers - the stack convention - and a rule
 * could move a clobber across the call and feed it the wrong argument.
 */
static int
argamarked(int i)
{
	char *p;

	if (!win[i].text)
		return 0;
	for (p = win[i].text; *p; p++)
		if (*p == ';' && strncmp(p, ";@argA", 6) == 0)
			return 1;
	return 0;
}

/*
 * Is every bit of reg overwritten before any of it is read?
 *
 * Partial writes are why this accumulates rather than testing one
 * instruction at a time: after "ld l,a" the low half of hl is dead and
 * the high half is not, and a later "ld h,0" is what finishes the job.
 * Reading a part that has not yet been overwritten is what proves the
 * value is still wanted.
 *
 * A forward conditional jump is not the wall it is for the straight
 * scan: if both its fall-through and its target overwrite reg before
 * reading it, the value is dead on both paths and the scan may carry on
 * down the fall-through.  Only a forward target is followed - a backward
 * one is a loop top this window cannot see into, and following it would
 * be the mistake that made target_forward unsound.
 */
int
isdead(int reg, int from)
{
	int i, got = 0;

	for (i = from; i < nwin; i++) {
		if (win[i].kind == L_LABEL) {
			/*
			 * c1 marks the statement labels where A and the
			 * flags are dead on every edge into them, so a
			 * marked label is a dead end for a request inside
			 * that set.  An unmarked label is still a join
			 * this window cannot see into.
			 */
			if ((reg & ~(R_A | R_F)) == 0 && deadmarked(i))
				return 1;
			return 0;			/* a jump target: no idea what reaches it */
		}
		if (win[i].kind != L_INSN)
			continue;
		if ((reg & R_A) && argamarked(i))
			return 0;	/* the call consumes the A argument */
		/*
		 * Spelled without the complement: pass2 has no rule yet
		 * for ~ inside a condition, and what it does with a shape
		 * it cannot reduce is leave a marker and a wrong branch.
		 * "some bit of reg is read that got has not yet covered"
		 * says the same thing with an OR: adding the read bits to
		 * got changes it exactly when such a bit exists.
		 */
		/*
		 * c1's assertion is stronger than the conservative read
		 * below: reads() says a jump wants the flags, which is
		 * true of the conditional sibling and not of a marked
		 * statement-boundary jump.  Trust the assertion for the
		 * registers it names; anything else still has to prove
		 * itself the ordinary way.
		 */
		if ((reg & ~(R_A | R_F)) == 0 && deadmarked(i))
			return 1;
		if (((reads(win[i].key) & reg) | got) != got)
			return 0;
		got |= writes(win[i].key);
		if ((got & reg) == reg)
			return 1;
		if (isbranch(win[i].key)) {
			char *comma = strchr(win[i].key + 3, ',');

			if (comma) {
				int t = findlabel(comma + 1);

				if (t >= 0 && t > i && isdead(reg, t + 1))
					continue;	/* dead on both paths */
			}
			return 0;
		}
	}
	return 0;					/* fell off the window: assume wanted */
}

/* vim: set tabstop=4 shiftwidth=4 noexpandtab: */
