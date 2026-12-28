/*
 * rules.c - the rewrites
 *
 * Each rule looks at the head of the window, and either rewrites it
 * and returns 1 or leaves it alone and returns 0.  When one fires the
 * window is examined again from the top, so a rule may feed another.
 *
 * The counts are what justify each of these.  They were taken over
 * ccc/pass2/rewrite.c, the largest source the compiler can build -
 * 25315 bytes of text, 13161 instructions:
 *
 *	inc sp runs before a pop	445 sites	~600 bytes
 *	push X / pop Y / push Y		 58 sites	 116 bytes
 *	ld a,<mem> then ld r,a		131 sites	 131 bytes
 *	ld a,r then and 0			 14 sites	  28 bytes
 *
 * Control flow was almost clean - no dead jumps, no unreachable
 * instructions, no jump chains.  The one branch shape worth having
 * turned out to be the loop bottom: a conditional hop over the jump
 * back, which inverting removes.
 *
 * Jump threading has been looked at twice now and is still not worth a
 * rule.  The shape it would collapse - a conditional jump landing on
 * another with the same condition - is all over the Whitesmith's
 * objects in attic/ (libunix/sbreak.s tests a pair against -1 that way
 * twice), but this compiler does not emit it: the count above is zero.
 *
 * A later count, over the asmsnap corpus rather than rewrite.c - 118
 * files, 43014 instructions:
 *
 *	ld de,-1 / or a / sbc hl,de	 38 sites	  76 bytes
 */
#include <string.h>
#include "peep.h"

int n_incsp = 0;
int n_pushpop = 0;
int n_pushswap = 0;
int n_pushsave = 0;
int n_bounce = 0;
int n_and0 = 0;
int n_frame = 0;
int n_invjp = 0;
int n_outi = 0;
int n_exx = 0;
int n_reload = 0;
int n_constdup = 0;
int n_orclr = 0;
int n_masknoop = 0;
int n_reuse = 0;
int n_pushsrc = 0;
int n_ptrload = 0;
int n_ldhla = 0;
int n_ixcopy = 0;
int n_autozero = 0;
int n_xordup = 0;
int n_exde = 0;
int n_ldazero = 0;
int n_bitset = 0;
int n_m1cmp = 0;
int n_ccall = 0;
int n_cret = 0;
int n_jpnext = 0;
int n_hlarg = 0;
int n_pushimm = 0;
int n_ldamove = 0;
int n_ldaload = 0;
int n_hlidx = 0;
int n_exts = 0;
int n_idxbase = 0;
int n_exadd = 0;
int n_shiftrun = 0;
int n_deadld = 0;
int n_byteshift = 0;
int n_bytemul = 0;
int n_bytediv = 0;
int n_noframe = 0;
long saved = 0;

/* does the key at window line i match s exactly */
int
is(int i, char *s)
{
	if (i >= nwin || win[i].kind != L_INSN)
		return 0;
	return strcmp(win[i].key, s) == 0;
}

/* does the key at window line i start with s */
int
starts(int i, char *s)
{
	if (i >= nwin || win[i].kind != L_INSN)
		return 0;
	return strncmp(win[i].key, s, strlen(s)) == 0;
}

/*
 * The register a push or pop names, or 0.  Every rule that looks at one
 * wants the mask, not the spelling - "is this the same register" is a
 * comparison of two of these - and there are enough of them to be worth
 * one copy.
 */
static int
pushreg(int i)
{
	if (!starts(i, "push "))
		return 0;
	return regat(win[i].key + 5);
}

static int
popreg(int i)
{
	if (!starts(i, "pop "))
		return 0;
	return regat(win[i].key + 4);
}


/*
 * The next instruction after line i, skipping comments and blanks, or
 * -1 when a label, a data line or the end of the window comes first.
 */
static
int
nextinsn(i)
	int i;
{
	for (i++; i < nwin; i++) {
		if (win[i].kind == L_BLANK)
			continue;
		if (win[i].kind == L_INSN)
			return i;
		return -1;
	}
	return -1;
}

/* does this instruction address memory relative to SP? */
static int
stackref(char *k)
{
	for (; *k; k++)
		if (k[0] == '(' && k[1] == 's' && k[2] == 'p')
			return 1;
	return 0;
}

/* delete n lines at the head of the window and put s there */
static void
replace(int n, char *s)
{
	delline(0, n);
	insline(0, s);
}

/* delete line j and the head line, then put s at the head */
static void
replace2(int j, char *s)
{
	delline(j, 1);
	delline(0, 1);
	insline(0, s);
}

/*
 * Stack cleanup after a call is emitted as one inc sp per byte.  When
 * the run is followed by a pop, that pop's register is about to be
 * loaded from the stack anyway, so it is free to use as a sink: two
 * inc sp (two bytes) become one pop of the same register (one byte).
 *
 * This is the only rule here that needs nothing proved.  The register
 * is dead by inspection - the very next instruction writes it - and
 * the stack moves by the same amount either way.
 */
int
r_incsp(void)
{
	int n = 0, k, i;
	char buf[KLEN + 8];

	while (is(n, "inc sp"))
		n++;
	if (n < 2)
		return 0;
	if (!popreg(n))
		return 0;

	k = n / 2;
	fmtstr(buf, "\t%s\n", win[n].key);
	delline(0, n - (n & 1));
	for (i = 0; i < k; i++)
		insline(0, buf);
	/* an odd byte, if there ever is one, keeps its inc sp */
	if (n & 1)
		insline(k, "\tinc sp\n");

	n_incsp++;
	saved += n - k - (n & 1);
	return 1;
}

/*
 * push X / pop Y / push Y - the value is moved into Y only to be
 * pushed straight back.  If nothing wants Y afterwards the move is
 * dead and the first push already put the right thing on the stack.
 *
 * This shows up because pass2 materialises an operand into hl before
 * pushing it, without knowing that the rule that produced the operand
 * had already left it somewhere pushable.
 */
int
r_pushpop(void)
{
	int rx, ry;

	rx = pushreg(0);
	ry = popreg(1);
	if (rx == 0 || ry == 0 || pushreg(2) != ry)
		return 0;
	if (rx == ry)
		return 0;				/* push hl/pop hl/push hl: not ours */

	/* is Y wanted after the third line */
	if (!isdead(reads(win[1].key) | writes(win[1].key), 3))
		return 0;

	delline(1, 2);
	n_pushpop++;
	saved += 2;
	return 1;
}

/*
 * push X / pop Y / push Y / pop X - the first pair copies X into Y and
 * leaves X alone; the second pair copies Y back into X, which still
 * holds it.  The second pair is a no-op and goes.
 *
 * This is the shape c1 emits for a pointer it keeps in both hl and ix
 * while it walks it, one store per byte: push hl / pop ix / push ix /
 * pop hl / inc ix / ld (hl),n / push ix.
 */
int
r_pushswap(void)
{
	int rx, ry;

	rx = pushreg(0);
	ry = popreg(1);
	if (rx == 0 || ry == 0 || rx == ry || (rx & R_F) || (ry & R_F))
		return 0;				/* af: the pop moves the flags */
	if (pushreg(2) != ry || popreg(3) != rx)
		return 0;

	delline(2, 2);
	n_pushswap++;
	saved += ((rx & (R_IX | R_IY)) ? 2 : 1) +
		 ((ry & (R_IX | R_IY)) ? 2 : 1);
	return 1;
}

/*
 * push X ... pop X - a save and restore with nothing between that can
 * change X or the stack.  The pop puts back the value the push put
 * there, so both go.  What is left is the code between them.
 *
 * The scan stops at anything that can move the stack (another push or
 * pop, a call or a return, a sp adjustment, ex (sp), or an access
 * whose address is SP-relative and so would change with the push), at
 * a label or a data line (a branch could enter the range), and at
 * anything that writes X.  A read of X is harmless: its value has not
 * changed.
 *
 * AF is left alone: the pop would restore the flags, and an instruction
 * in between may have changed them.
 */
int
r_pushsave(void)
{
	int j, rm;
	int w;

	rm = pushreg(0);
	if (rm == 0 || (rm & R_F))
		return 0;

	for (j = nextinsn(0); j >= 0; j = nextinsn(j)) {
		if (starts(j, "pop ")) {
			if (popreg(j) == rm) {
				delline(j, 1);
				delline(0, 1);
				n_pushsave++;
				saved += (rm & (R_IX | R_IY)) ? 4 : 2;
				return 1;
			}
			return 0;			/* another pop eats our value */
		}
		if (starts(j, "push ") || starts(j, "call ") ||
		    isbranch(win[j].key) || starts(j, "ld sp,") ||
		    starts(j, "inc sp") || starts(j, "dec sp") ||
		    starts(j, "ex (sp)") || stackref(win[j].key))
			return 0;
		w = writes(win[j].key);
		if (w & rm)
			return 0;
	}
	return 0;
}

/*
 * ld a,<something> then ld r,a - the Z80 can load most things straight
 * into r, and going through a costs the extra ld.  Absolute addresses
 * are the exception: only a can be loaded from (nn), so those stay.
 */
int
r_bounce(void)
{
	char *src, dst;
	char buf[KLEN + 8];

	if (!starts(0, "ld a,") || !starts(1, "ld "))
		return 0;
	if (strlen(win[1].key) != 6)
		return 0;				/* "ld r,a" and nothing else */
	if (strcmp(win[1].key + 4, ",a") != 0)
		return 0;
	dst = win[1].key[3];
	if (!strchr("bcdehl", dst))
		return 0;

	src = win[0].key + 5;
	/* (nn) loads only into a; (hl) and (ix+d) load into any register */
	if (src[0] == '(' && !memok(src))
		return 0;
	/* ld r,r' and ld r,(hl)/(ix+d)/(iy+d) and ld r,n are all encodable */
	if (!isdead(R_A, 2))
		return 0;

	fmtstr(buf, "\tld %c,%s\n", dst, src);
	replace(2, buf);
	n_bounce++;
	saved += 1;
	return 1;
}

/*
 * and 0 always produces zero, so whatever was loaded into a first was
 * loaded for nothing.  Three bytes become one.
 *
 * pass2 emits this when a mask works out to zero rather than noticing
 * that the answer is a constant; the fix belongs in the rules table
 * too, but the sequence is cheap to spot here and the table is not the
 * only thing that can produce it.
 */
int
r_and0(void)
{
	if (!starts(0, "ld a,") || !is(1, "and 0"))
		return 0;
	/* the load is only there to feed the and, whose answer ignores it */
	replace(2, "\txor a\n");
	n_and0++;
	saved += 2;
	return 1;
}

/*
 * The frame setup and teardown every function carries, moved into one
 * shared copy.  This is zc3's arrangement - it calls ncsv and jumps to
 * cret - but it cannot use zc3's helpers: those point ix at the frame
 * and save both index registers, and ccc points iy at the frame and
 * needs ix free.  fenter and fexit in libc/csv.s lay the frame out
 * exactly as these three instructions did, so every (iy+d) already
 * emitted still addresses what it did before.
 *
 *	push iy / ld iy,0 / add iy,sp	8 bytes -> call fenter	3
 *	ld sp,iy / pop iy / ret			5 bytes -> jp fexit		3
 *
 * 49 functions in rewrite.c, so 343 bytes there.  The register saves
 * and the frame allocation stay where they are: they are conditional,
 * and they have to happen after iy is pointing at the frame.
 */
int
r_fenter(void)
{
	if (!is(0, "push iy") || !is(1, "ld iy,0") || !is(2, "add iy,sp"))
		return 0;
	/*
	 * fenter reaches its caller through hl.  On entry to a function
	 * that takes its arguments on the stack hl holds nothing, and
	 * this sequence only occurs there - but it is cheap to insist,
	 * and the day some other code grows an iy frame it will matter.
	 */
	if (!isdead(R_HL, 3))
		return 0;

	replace(3, "\tcall\tfenter\n");
	n_frame++;
	saved += 5;
	return 1;
}

int
r_fexit(void)
{
	if (!is(0, "ld sp,iy") || !is(1, "pop iy") || !is(2, pstr36))
		return 0;

	replace(3, "\tjp\tfexit\n");
	n_frame++;
	saved += 2;
	return 1;
}

/*
 * A conditional hop over an unconditional jump, landing on the very
 * next label:
 *
 *	jp z,L1
 *	jp L2
 * L1:
 *
 * is "jp nz,L2" and the label.  Loop bottoms all look like this -
 * the condition is emitted as "skip the jump back when false" - so
 * every do-while and for pays the three bytes this returns.  The
 * label stays: anything else may target it.
 */
static char *ccinv[] = {
	"z", "nz", "nz", "z", pstr7, "nc", "nc", pstr7,
	"m", "p", "p", "m", "pe", "po", "po", "pe", 0
};

/* the next line that is code or a label, skipping comments and
 * blanks - they sit between every statement and must not blind a
 * rule that spans one */
int
nextsig(int i)
{
	for (i++; i < nwin; i++)
		if (win[i].kind != L_BLANK)
			return i;
	return -1;
}

/*
 * Find s in a table of pairs - condition and its inverse, or condition
 * and the flag it tests.  Returns the index of the pair, or -1.
 */
static int
cclookup(char *s, char **tab)
{
	int i;

	for (i = 0; tab[i]; i += 2)
		if (strcmp(s, tab[i]) == 0)
			return i;
	return -1;
}

/*
 * Does the label on line j name the identifier at p?  p is the target
 * of a jump, so its length is the whole name; the label carries the
 * colon.
 */
static int
labmatch(int j, char *p)
{
	int n = strlen(p);

	if (j < 0 || j >= nwin || win[j].kind != L_LABEL)
		return 0;
	return strncmp(win[j].key, p, n) == 0 &&
		win[j].key[n] == ':' && win[j].key[n + 1] == '\0';
}

/*
 * The shared tail of the three hop rules: the window head is a
 * conditional jump to the label on line j2.  Return the index of the
 * inverse condition in ccinv, or -1 when the jump is unconditional or
 * the label is not the one it names.
 */
static int
hopcc(int j2)
{
	char cc[4];
	char *comma;
	int n;

	comma = strchr(win[0].key + 3, ',');
	if (!comma)
		return -1;
	n = comma - (win[0].key + 3);
	if (n < 1 || n > 2)
		return -1;
	memcpy(cc, win[0].key + 3, n);
	cc[n] = 0;

	if (!labmatch(j2, comma + 1))
		return -1;
	return cclookup(cc, ccinv);
}

int
r_invjp(void)
{
	char buf[KLEN + 8];
	int i, j1, j2;

	if (!starts(0, "jp "))
		return 0;
	j1 = nextsig(0);
	if (j1 < 0 || win[j1].kind != L_INSN ||
	    strncmp(win[j1].key, "jp ", 3) != 0)
		return 0;
	j2 = nextsig(j1);
	if (j2 < 0 || win[j2].kind != L_LABEL)
		return 0;
	if (strchr(win[j1].key + 3, ','))
		return 0;			/* second jump conditional: not ours */
	i = hopcc(j2);
	if (i < 0)
		return 0;

	fmtstr(buf, "\tjp %s,%s\n", ccinv[i + 1], win[j1].key + 3);
	replace2(j1, buf);
	n_invjp++;
	saved += 3;
	return 1;
}

/*
 * out() with a constant argument, which the code generator says 182
 * times:
 *
 *	ld hl,strN
 *	push hl
 *	call _out
 *	inc sp
 *	inc sp
 *
 * is "call oarg" with the argument planted inline after the call -
 * the swtab trick - and the libc helper feeds it to _out through
 * the return address.  Nine bytes become five.  Must run before the
 * inc sp rule turns the cleanup into a pop.  Only a constant
 * operand qualifies: "ld hl,(sym)" is a load, and its value cannot
 * be spelled in a .dw.
 */
/*
 * A call jumped around, which is what "if (c) foo();" comes to when
 * foo takes no arguments:
 *
 *	jp z,L		3	    call nz,_foo	3
 *	call _foo	3  ->
 * L:			    L:
 *
 * The Z80 calls on a condition as readily as it jumps on one, so the
 * hop is the whole cost.  Six bytes become three, 35 sites over the
 * compiler's own sources.
 *
 * The label stays.  Another jump may target it - "if (a && b) foo();"
 * lands two of them there, and only the second is adjacent to the call
 * - and it costs nothing to leave.
 *
 * Only when the call is the ONLY thing hopped over.  With arguments
 * the pushes and the caller's cleanup sit between the branch and the
 * label, and making just the call conditional would push for a call
 * that never happens.  Those cases fail the adjacency test below and
 * are left alone.
 */
int
r_ccall(void)
{
	char buf[KLEN + 8];
	int i, j1, j2;

	if (!starts(0, "jp "))
		return 0;
	j1 = nextsig(0);
	if (j1 < 0 || win[j1].kind != L_INSN || strncmp(win[j1].key, "call ", 5) != 0)
		return 0;
	if (strchr(win[j1].key + 5, ','))
		return 0;			/* already conditional */
	j2 = nextsig(j1);
	if (j2 < 0 || win[j2].kind != L_LABEL)
		return 0;
	i = hopcc(j2);
	if (i < 0)
		return 0;			/* unconditional hop: not ours */

	/*
	 * po, pe and p are reserved for the ABI marker c1 puts on a
	 * direct call (lower.c, docall); a conditional call with one of
	 * those conditions would be read as that marker by ld.  Leave
	 * this jp/call/label sequence as it is - the call is then
	 * checked as the ordinary call it is.  The carry conditions stay
	 * available here.
	 */
	if (strcmp(ccinv[i + 1], "po") == 0 ||
	    strcmp(ccinv[i + 1], "pe") == 0 ||
	    strcmp(ccinv[i + 1], "p") == 0)
		return 0;

	fmtstr(buf, "\tcall %s,%s\n", ccinv[i + 1], win[j1].key + 5);
	replace2(j1, buf);
	n_ccall++;
	saved += 3;
	return 1;
}

/*
 * And the same for a return, which is "if (c) return;" in a function
 * that has no frame to unwind:
 *
 *	jp z,L		3	    ret nz		1
 *	ret		1  ->
 * L:			    L:
 *
 * Four bytes become one.  This only arises since pass2 started
 * returning with a ret rather than a jump to the epilogue - it can do
 * that only where there is no frame, and where there is one the return
 * is a jp to the unwind and the shape above never appears.
 */
int
r_cret(void)
{
	char buf[KLEN + 8];
	int i, j1, j2;

	if (!starts(0, "jp "))
		return 0;
	j1 = nextsig(0);
	if (j1 < 0 || win[j1].kind != L_INSN || strcmp(win[j1].key, pstr36) != 0)
		return 0;
	j2 = nextsig(j1);
	if (j2 < 0 || win[j2].kind != L_LABEL)
		return 0;
	i = hopcc(j2);
	if (i < 0)
		return 0;

	fmtstr(buf, "\tret %s\n", ccinv[i + 1]);
	replace2(j1, buf);
	n_cret++;
	saved += 3;
	return 1;
}

/*
 * A jump to the very next instruction, which is no jump at all.
 *
 *	jp Xfoo
 * Xfoo:
 *
 * Every function whose last statement is a return ends this way: the
 * return is compiled as a jump to the epilogue, and the epilogue is
 * what comes next.  pass2 cannot see it - it emits the jump while
 * walking the body and the label when the body is done - and it is
 * three bytes in 379 places over the compiler's own sources.
 *
 * The label stays: it is what every OTHER return in the function
 * jumps to, and only this one jump is redundant.
 */
int
r_jpnext(void)
{
	int j1;

	if (!starts(0, "jp ") || strchr(win[0].key + 3, ','))
		return 0;			/* conditional: it may fall through */
	j1 = nextsig(0);
	if (!labmatch(j1, win[0].key + 3))
		return 0;
	delline(0, 1);
	n_jpnext++;
	saved += 3;
	return 1;
}

int
r_outi(void)
{
	char buf[KLEN + 16];
	int j1;

	/*
	 * The first argument travels in HL now, so the site is just the
	 * load and the call - six bytes - and the inline form is five.
	 * One byte rather than the four the stack convention gave up,
	 * but it is still the most repeated call in the code generator.
	 */
	if (win[0].kind != L_INSN ||
	    !starts(0, "ld hl,") || win[0].key[6] == '(')
		return 0;
	j1 = nextsig(0);
	if (j1 < 0 || win[j1].kind != L_INSN ||
	    strcmp(win[j1].key, "call _out") != 0)
		return 0;

	fmtstr(buf, "\t.dw %s\n", win[0].key + 6);
	/* back to front, so the indices stay true */
	delline(j1, 1);
	delline(0, 1);
	insline(0, "\tcall oarg\n");
	insline(1, buf);
	n_outi++;
	saved += 1;
	return 1;
}

/* Is the text at s a register-relative address like hl+2 or sp-4? */
static int
regaddr(char *s, char *reg)
{
	int n = strlen(reg);

	if (strncmp(s, reg, n) != 0)
		return 0;
	return s[n] == ')' || s[n] == '+' || s[n] == '-';
}

/*
 * ld hl,X / push hl -> push X.  The Z280 pushes an immediate, a word
 * through HL, or a word from a constant address straight off, so
 * materialising the operand into HL first is a wasted instruction.
 * ""ld hl,(hl)"" becomes ""push (hl)""; ""ld hl,(n)"" becomes
 * ""push (n)"".  The indexed forms (hl+dd), (sp+dd), (ix+dd) and
 * (iy+dd) have no push form.  HL has to be dead past the push because
 * the replacement no longer leaves the loaded value in HL.
 */
int
r_pushimm(void)
{
	char buf[KLEN + 8];
	char *src;
	int j1;

	if (win[0].kind != L_INSN || !starts(0, "ld hl,"))
		return 0;
	src = win[0].key + 6;
	if (src[0] == '(') {
		if (strcmp(src, "(hl)") == 0) {
			/* push (hl) */
		} else if (regaddr(src + 1, "hl") ||
		    regaddr(src + 1, "sp") ||
		    regaddr(src + 1, "ix") ||
		    regaddr(src + 1, "iy") ||
		    regaddr(src + 1, "pc"))
			return 0;
	}
	j1 = nextsig(0);
	if (j1 < 0 || win[j1].kind != L_INSN ||
	    strcmp(win[j1].key, "push hl") != 0)
		return 0;
	if (!isdead(R_HL, j1 + 1))
		return 0;

	fmtstr(buf, "\tpush %s\n", src);
	delline(j1, 1);
	delline(0, 1);
	insline(0, buf);
	n_pushimm++;
	return 1;
}

/*
 * lda hl,(addr) / push hl / pop ix|iy -> lda ix|iy,(addr).
 * LDA can load the effective address straight into either index
 * register; going through HL and the stack only wastes bytes and
 * leaves a copy in HL.  HL has to be dead past the pop, as it is for
 * a plain pointer assignment statement.
 */
int
r_ldamove(void)
{
	char buf[KLEN + 8];
	char *dst;
	int j1, j2;

	if (!starts(0, "lda hl,("))
		return 0;
	j1 = nextsig(0);
	if (j1 < 0 || !is(j1, "push hl"))
		return 0;
	j2 = nextsig(j1);
	if (j2 < 0)
		return 0;
	if (is(j2, "pop ix"))
		dst = "ix";
	else if (is(j2, "pop iy"))
		dst = "iy";
	else
		return 0;
	if (!isdead(R_HL, j2 + 1))
		return 0;

	fmtstr(buf, "\tlda %s,%s\n", dst, win[0].key + 7);
	delline(j2, 1);
	delline(j1, 1);
	delline(0, 1);
	insline(0, buf);
	n_ldamove++;
	saved += 2;
	return 1;
}

/*
 * lda hl,(hl+dd) / ld hl,(hl) -> ld hl,(hl+dd).
 * The Z280 can load a word directly from the constant displacement
 * of the base pointer in HL, so materialising the effective address
 * first only wastes the LDA.  This is the shape c12 used to special
 * case while lowering a DEREF of a pointer plus constant.
 */
int
r_ldaload(void)
{
	char buf[KLEN + 8];
	int j1;

	if (!starts(0, "lda hl,(hl+"))
		return 0;
	j1 = nextsig(0);
	if (j1 < 0 || !is(j1, "ld hl,(hl)"))
		return 0;

	fmtstr(buf, "\tld hl,%s\n", win[0].key + 7);
	delline(j1, 1);
	delline(0, 1);
	insline(0, buf);
	n_ldaload++;
	saved += 1;
	return 1;
}

/*
 * The first argument arrives in HL, and the w-family entry helpers
 * promise that HL reaches the body intact and EQUAL TO (iy+4) - see
 * libc/csv.s.  So a read of (iy+4) made before anything writes H or
 * L is a read of a value a register already holds:
 *
 *	ld l,(iy+4) / ld h,(iy+5)	deleted			6 bytes
 *	ld c,(iy+4) / ld b,(iy+5)	ld c,l / ld b,h		4
 *	ld a,(iy+4)			ld a,l			2
 *
 * Measured on the stock compiler over its own sources before the
 * convention changed (HLARG-PROJECTION.md): 190 functions reload the
 * first parameter into HL as their first act, 53 stage it into BC,
 * 40 read it as a byte - about 1,430 bytes, and it hands back the
 * time the helper's spill costs in exactly the common case.
 *
 * The property belongs to the five w names and is asserted here, not
 * analysed.  The q family makes no such promise - a long's high word
 * is in HL' and the helper does not reload it - and is not matched.
 * The scan looks past anything that provably cannot disturb HL or
 * the slot: no stores (a push is fine - the slot is above IY and SP
 * stays below it), no branches, no calls, nothing that writes H, L
 * or IY.  A label ends it: someone may arrive there another way.
 */
/* "ld X,tail" -> X, or 0.  tail names the rest of the operand:
 * ",(iy+4)" and ",(iy+5)" for the two halves of a stack argument. */
static int
iyarg(int i, char *tail)
{
	char *k;

	if (i >= nwin || win[i].kind != L_INSN)
		return 0;
	k = win[i].key;
	if (strncmp(k, "ld ", 3) != 0 || strcmp(k + 4, tail) != 0)
		return 0;
	return k[3];
}

int
r_hlarg(void)
{
	char buf[10];
	int j, k, lo, hi;

	/*
	 * Z280 frames do not use (iy+4) for the spilled first argument,
	 * and IY is a live pointer register, so a read of (iy+4) in the
	 * body is not a parameter reload.  Leave this rule off.
	 */
	return 0;

	if (!is(0, pstr9) && !is(0, pstr12) &&
	    !is(0, pstr10) && !is(0, "call fentnw") &&
	    !is(0, pstr11))
		return 0;

	for (j = 1; j < nwin; j++) {
		if (win[j].kind == L_BLANK || win[j].kind == L_DIRECT)
			continue;	/* the .dw rides after the call */
		if (win[j].kind != L_INSN)
			return 0;

		lo = iyarg(j, ",(iy+4)");
		if (lo == 'l') {
			k = nextsig(j);
			if (k < 0 || iyarg(k, ",(iy+5)") != 'h')
				return 0;	/* half a load: leave it */
			delline(k, 1);
			delline(j, 1);
			n_hlarg++;
			saved += 6;
			return 1;
		}
		if (lo == 'c' || lo == 'e' || lo == 'b' || lo == 'a') {
			if (lo == 'c' || lo == 'e') {
				hi = lo - 1;		/* b, d */
				k = nextsig(j);
				if (k >= 0 && iyarg(k, ",(iy+5)") == hi) {
					fmtstr(buf, "\tld %c,h\n", hi);
					delline(k, 1);
					insline(k, buf);
					saved += 4;
				} else
					saved += 2;
			} else
				saved += 2;
			fmtstr(buf, "\tld %c,l\n", lo);
			delline(j, 1);
			insline(j, buf);
			n_hlarg++;
			return 1;
		}

		if (starts(j, "ld (") || starts(j, pstr8) ||
		    isbranch(win[j].key))
			return 0;
		if (writes(win[j].key) & (R_HL | R_IY))
			return 0;
	}
	return 0;
}

/*
 * The frame that stops being necessary - see nfemit() in peep.c.  It
 * is not a window rule: the tree's frame-free functions run past a
 * hundred significant lines, and a window that held whole functions
 * would be the buffering this program exists to avoid.  The counter
 * lives here with the others.
 */

/*
 * A 16-bit equality test against -1, which is how every failed system
 * call is checked:
 *
 *	ld de,-1		3
 *	or a			1	clear the carry for the sbc
 *	sbc hl,de		2
 *	jp z|nz,L
 *
 * hl - 0ffffh is hl + 1, and hl + 1 carries out of bit 15 exactly when
 * hl was 0ffffh.  The add says the same thing in four bytes:
 *
 *	ld de,1			3
 *	add hl,de		1
 *	jp c|nc,L
 *
 * HL is left holding hl+1 either way, bit for bit, so nothing that
 * reads it afterwards can tell the two apart.  Neither form disturbs A:
 * the "or a" is a carry clear, not a use of it.  What moves is which
 * flag carries the answer, so the branch condition goes from z/nz to
 * c/nc, and S, P/V and the old carry stop meaning anything.
 *
 * That is this rule's one assumption - that nothing downstream reads
 * the flags except the branch on the end - and it cannot be proved
 * here.  isdead() stops at a branch (regs.c) because what happens after
 * one depends on where it goes, and the taken path is somewhere else in
 * the file.  So it was measured instead.  Over the asmsnap corpus, 118
 * files and 43014 instructions, the sequence occurs 38 times, and at
 * every one of them the first instruction on BOTH the fall through and
 * the branch target writes the flags rather than reading them - a load,
 * a push, a call, or an scf.  pass2 emits a compare and its branch as
 * one unit and never carries a condition into a join.
 *
 * The tempting rewrite is "ld a,h / and l / inc a", which is three
 * bytes rather than four.  It cannot be had: it clobbers A, so it needs
 * isdead(R_A) across the branch, which always answers no - and rightly,
 * because A really does arrive live at 21 labels in that same corpus.
 *
 * 38 sites, two bytes each.
 */
static char *ccm1[] = { "z", pstr7, "nz", "nc", 0 };

int
r_m1cmp(void)
{
	char cc[4];
	char buf[KLEN + 8];
	char *comma;
	int i, n, j1, j2, j3;

	if (!is(0, "ld de,-1"))
		return 0;
	j1 = nextsig(0);
	if (j1 < 0 || !is(j1, "or a"))
		return 0;
	j2 = nextsig(j1);
	if (j2 < 0 || !is(j2, "sbc hl,de"))
		return 0;
	j3 = nextsig(j2);
	if (j3 < 0 || win[j3].kind != L_INSN)
		return 0;
	if (strncmp(win[j3].key, "jp ", 3) != 0 &&
	    strncmp(win[j3].key, "jr ", 3) != 0)
		return 0;

	/* the branch has to be the one consuming the answer */
	comma = strchr(win[j3].key + 3, ',');
	if (!comma)
		return 0;			/* unconditional: nothing to translate */
	/*
	 * A branch to a local "$+N" target is not the branch that consumes
	 * the answer.  It is the short skip over an scf that a relational
	 * compare against 0ffffh emits:
	 *
	 *	ld de,-1 / or a / sbc hl,de / jr nz,$+3 / scf / jp c,L
	 *
	 * the flag the skip tests is read again by that scf and the real
	 * branch after it, so rewriting z/nz to c/nc here changes what the
	 * scf sees and corrupts the comparison.  This rule is for the
	 * == -1 test, whose consuming branch names a label right after the
	 * sbc.  Leave a skip alone.
	 */
	if (comma[1] == '$')
		return 0;
	n = comma - (win[j3].key + 3);
	if (n < 1 || n > 2)
		return 0;
	memcpy(cc, win[j3].key + 3, n);
	cc[n] = 0;
	i = cclookup(cc, ccm1);
	if (i < 0)
		return 0;			/* branches on a flag the add does not set */

	/* keep the mnemonic: jr c and jr nc are both encodable */
	{
		char *bp = buf;

		*bp++ = '\t';
		*bp++ = win[j3].key[0];
		*bp++ = win[j3].key[1];
		*bp++ = ' ';
		fmtstr(bp, "%s,%s\n", ccm1[i + 1], comma + 1);
	}
	/* back to front, so the indices stay true */
	delline(j3, 1);
	delline(j2, 1);
	delline(j1, 1);
	delline(0, 1);
	insline(0, "\tld de,1\n");
	insline(1, "\tadd hl,de\n");
	insline(2, buf);
	n_m1cmp++;
	saved += 2;
	return 1;
}

/*
 * exx is its own inverse, so two of them in a row are two bytes that
 * do nothing.  They arise constantly now that a long lives in HL':HL:
 * every load, store and widen brackets its high word in a pair, and
 * where two long operations abut - which is most of them, one operand
 * being loaded straight after the one before - the closing exx of the
 * first meets the opening exx of the second.
 *
 * No liveness question has to be asked of this one.  Nothing can
 * observe the state between the two instructions, because there is
 * nothing between them.
 */
int
r_exx(void)
{
	if (!is(0, pstr22) || !is(1, pstr22))
		return 0;

	delline(0, 2);
	n_exx++;
	saved += 2;
	return 1;
}

/*
 * A load into a register that already holds that value - a constant it
 * already has, or a register it already aliases.  The value state knows
 * what every register holds, so this is one query and no forward scan.
 * It is what turns func(0,0,0) into one ld hl,0 and three pushes, and
 * it subsumes the ld h,0 zero-extend rule that used to live here - that
 * was this same check, hard-wired to the one constant 0.  The register
 * form catches the round trip a 16-bit copy leaves behind: "ld c,l /
 * ld b,h / ld l,c / ld h,b" is BC=HL and two bytes that put HL back the
 * way it already was.
 */
int
r_constdup(void)
{
	int n = vredundant(&vbase, win[0].key);

	if (!n)
		return 0;
	delline(0, 1);
	n_constdup++;
	saved += n;
	return 1;
}

/*
 * Register reuse: pass2 materialises a constant into a pair right
 * before an add that consumes it, even when the constant is already
 * sitting in the other pair.  Reuse it instead of loading it again:
 *
 *	ld de,2             add hl,bc
 *	add hl,de     ->
 *
 * which is "bcreg = 2; func(someint+2)" compiling to add hl,bc.  The
 * pair being discarded has to be dead after the add, because the
 * rewrite leaves it holding whatever it held before the load.
 */
int
r_reuse(void)
{
	char m[8];
	char buf[KLEN + 8];
	char *op, *o2, *jop;
	int hi, lo, ohi, olo, n, j;

	mnemof(win[0].key, m, sizeof(m));
	if (strcmp(m, pstr30) != 0)
		return 0;
	op = operof(win[0].key);
	o2 = oper2(op);

	if (strncmp(op, pstr17, 3) == 0) { hi = VD; lo = VE; ohi = VB; olo = VC; }
	else if (strncmp(op, pstr6, 3) == 0) { hi = VB; lo = VC; ohi = VD; olo = VE; }
	else
		return 0;

	if (!vnumber(o2, &n))
		return 0;
	if (!vpairconst(&vbase, ohi, olo, n))
		return 0;

	j = nextsig(0);
	if (j < 0 || win[j].kind != L_INSN)
		return 0;
	jop = operof(win[j].key);
	if (strncmp(win[j].key, "add ", 4) != 0 || strncmp(jop, pstr24, 3) != 0)
		return 0;
	if (strncmp(jop + 3, op, 2) != 0)	/* the add consumes this pair */
		return 0;

	/* the discarded pair must be dead after the add */
	if (!isdead(hi | lo, j + 1))
		return 0;

	fmtstr(buf, "\tadd hl,%s\n", (hi == VD) ? pstr5 : pstr16);
	replace2(j, buf);
	n_reuse++;
	saved += 3;
	return 1;
}

/*
 * ld l,c / ld h,b / <third> copies BC into HL only for a single
 * use through it.  push hl becomes push bc, and ld a,(hl) becomes
 * ld a,(bc); HL has to be dead after the third line, because the
 * rewrite leaves it holding whatever it held before the copy.
 */
static int
bc_copy(char *third, char *repl, int *count)
{
	int j, k;

	if (!is(0, "ld l,c"))
		return 0;
	j = nextsig(0);
	if (j < 0 || !is(j, "ld h,b"))
		return 0;
	k = nextsig(j);
	if (k < 0 || !is(k, third))
		return 0;
	if (!isdead(R_HL, k + 1))
		return 0;

	delline(k, 1);
	delline(j, 1);
	replace(1, repl);
	(*count)++;
	saved += 2;
	return 1;
}

int
r_pushsrc(void)
{
	return bc_copy("push hl", "\tpush bc\n", &n_pushsrc);
}

int
r_ptrload(void)
{
	return bc_copy("ld a,(hl)", "\tld a,(bc)\n", &n_ptrload);
}

/*
 * ld c,ixl / ld b,ixh copies IX into BC two bytes at a time through the
 * undocumented half registers.  push ix / pop bc is the same move one
 * byte shorter, and it needs no liveness proof: the destination ends
 * up holding IX either way, and neither form disturbs the flags.
 */
int
r_ixcopy(void)
{
	char buf[KLEN + 8];
	char *src, *dst;

	if (is(0, "ld c,ixl") && is(1, "ld b,ixh")) { src = pstr27; dst = pstr5; }
	else if (is(0, "ld e,ixl") && is(1, "ld d,ixh")) { src = pstr27; dst = pstr16; }
	else if (is(0, "ld l,ixl") && is(1, "ld h,ixh")) { src = pstr27; dst = pstr23; }
	else
		return 0;

	fmtstr(buf, "\tpush %s\n\tpop %s\n", src, dst);
	replace(2, buf);
	n_ixcopy++;
	saved += 1;
	return 1;
}

/* is window line i a zeroing of an auto: ld (iy+d),0 or ld (ix+d),0 */
static int
is_zerostore(int i)
{
	char *op;

	if (i >= nwin || win[i].kind != L_INSN)
		return 0;
	if (strncmp(win[i].key, "ld (", 4) != 0)
		return 0;
	op = operof(win[i].key);
	if (strncmp(op, "(iy", 3) != 0 && strncmp(op, "(ix", 3) != 0)
		return 0;
	return strcmp(oper2(op), "0") == 0;
}

/*
 * The same zero fill through a pointer: ld (hl),0 with an inc hl
 * between stores, which is how a run of bytes reached through a
 * pointer is cleared.  A is the only register that can be stored
 * through (hl) without disturbing the pointer, so the stores retarget
 * to it as they do for the frame slots.  Two differences: the inc hl
 * lines stay, so a store is one byte shorter, not the two the frame
 * form saves; and when the value state already knows A is zero the xor
 * is not needed at all - then even a single store pays, with no
 * liveness proof, because nothing about A or the flags moves.
 */
int
r_hlzero(void)
{
	int n = 0, i, j, last, z;

	if (!is(0, "ld (hl),0"))
		return 0;
	for (i = 0; ; i += 2) {
		n++;
		if (!is(i + 1, "inc hl") || !is(i + 2, "ld (hl),0"))
			break;
	}
	last = i;
	z = viszero(&vbase, VA);
	if (!z) {
		if (n < 2)
			return 0;
		if (!isdead(R_A | R_F, last + 1))
			return 0;
	}
	for (j = last; j >= 0; j -= 2) {
		delline(j, 1);
		insline(j, "\tld (hl),a\n");
	}
	if (!z)
		insline(0, "\txor a\n");
	n_autozero++;
	saved += z ? n : n - 1;
	return 1;
}

/*
 * A run of autos initialised to zero - "int a,b,c,d;" - is emitted as
 * one "ld (iy+d),0" per byte, four bytes each.  Load A with zero once
 * and store it instead: "xor a" and one "ld (iy+d),a" per byte, three
 * bytes each.  A run of n stores is n-1 bytes shorter, at the cost of
 * one line - the xor a - which is what the slack slot in the window is
 * for.  A and the flags are the price of the xor, so both have to be
 * dead once the run is past.
 */
int
r_autozero(void)
{
	int n = 0, i;
	char buf[KLEN + 8];
	char full[KLEN + 16];
	char *p;

	while (is_zerostore(n))
		n++;
	if (n < 2)
		return 0;
	if (!isdead(R_A | R_F, n))
		return 0;

	/* back to front so the indices stay true: each store retargets to A */
	for (i = n - 1; i >= 0; i--) {
		strcpy(buf, win[i].key);	/* "ld (iy+d),0" */
		p = strrchr(buf, ',');
		p[1] = 'a';
		p[2] = 0;				/* "ld (iy+d),a" */
		fmtstr(full, "\t%s\n", buf);
		delline(i, 1);
		insline(i, full);
	}
	insline(0, "\txor a\n");
	n_autozero++;
	saved += n - 1;
	return 1;
}

/*
 * xor a when A is already known to be zero.  It still clears the carry
 * and sets Z, so the flags have to be dead after it; the value state
 * says the value is already there, which is the only thing this rule
 * needs beyond that.
 */
int
r_xordup(void)
{
	if (!is(0, "xor a"))
		return 0;
	if (!viszero(&vbase, VA))
		return 0;
	if (!isdead(R_F, 1))
		return 0;
	delline(0, 1);
	n_xordup++;
	saved += 1;
	return 1;
}

/*
 * ex de,hl is its own inverse, so two of them in a row - in either
 * spelling - are two bytes that do nothing.  The same shape r_exx
 * already catches for the shadow set.
 */
int
r_exde(void)
{
	if (!starts(0, "ex ") || !starts(1, "ex "))
		return 0;
	if ((strcmp(win[0].key + 3, pstr18) != 0 &&
	     strcmp(win[0].key + 3, pstr25) != 0) ||
	    (strcmp(win[1].key + 3, pstr18) != 0 &&
	     strcmp(win[1].key + 3, pstr25) != 0))
		return 0;

	delline(0, 2);
	n_exde++;
	saved += 2;
	return 1;
}

/*
 * ld a,0 is a two-byte zero of A that leaves the flags alone.  xor a is
 * the one-byte form; it clobbers the flags, so they have to be dead.
 */
int
r_ldazero(void)
{
	if (!is(0, "ld a,0"))
		return 0;
	if (!isdead(R_F, 1))
		return 0;

	replace(1, "\txor a\n");
	n_ldazero++;
	saved += 1;
	return 1;
}

/* the bit index of n, which must be a power of two */
static int
bitindex(int n)
{
	int k = 0;

	while (n > 1) {
		n >>= 1;
		k++;
	}
	return k;
}

/*
 * Is a scratch register - A, or the flags - free to clobber along the
 * fall-through?  Unlike isdead, which proves a register variable has
 * been overwritten, a scratch register only has to be unread: it is
 * loaded afresh each time it is wanted, so falling off the window with
 * no read is dead.  A label does not end the scan - the rule only
 * rewrites the fall-through - but a branch does.
 */
static int
deadfall(int reg, int from)
{
	int i, got = 0;

	for (i = from; i < nwin; i++) {
		if (win[i].kind != L_INSN)
			continue;		/* labels, directives, blanks */
		if (((reads(win[i].key) & reg) | got) != got)
			return 0;
		got |= writes(win[i].key);
		if ((got & reg) == reg)
			return 1;
		if (isbranch(win[i].key))
			return 0;
	}
	return 1;					/* unread: scratch is dead */
}

/*
 * A read-modify-write of a byte through a pointer, setting or clearing
 * one bit, is what the Z80's SET and RES do in one instruction:
 *
 *	ld a,(hl) / or 32 / ld (hl),a      ->  set 5,(hl)
 *	ld a,(ix+d) / and 191 / ld (ix+d),a ->  res 6,(ix+d)
 *
 * The load-modify-store leaves A holding the new value and sets the
 * flags; SET and RES touch neither, so both A and the flags have to be
 * dead past the run.  The result in memory is bit for bit the same.
 */
int
r_bitset(void)
{
	char m[8];
	char *op0, *op2, *o2;
	char buf[KLEN + 8];
	int n, k, set;

	if (!starts(0, "ld a,(") || !starts(2, "ld ("))
		return 0;
	mnemof(win[1].key, m, sizeof(m));
	if (strcmp(m, pstr32) != 0 && strcmp(m, pstr4) != 0)
		return 0;
	op0 = oper2(operof(win[0].key));	/* "(ix+d)" */
	if (!memok(op0))
		return 0;				/* set/res has no (nn) form */
	op2 = operof(win[2].key);		/* "(ix+d),a" */
	if (strncmp(op2, op0, strlen(op0)) != 0 || op2[strlen(op0)] != ',')
		return 0;				/* the store is to another address */
	o2 = operof(win[1].key);
	if (!vnumber(o2, &n))
		return 0;

	if (strcmp(m, pstr32) == 0) {
		if (n <= 0 || n > 255 || (n & (n - 1)) != 0)
			return 0;			/* not a single bit */
		k = bitindex(n);
		set = 1;
	} else {
		n = (~n) & 0xff;			/* the bit AND clears */
		if (n == 0 || (n & (n - 1)) != 0)
			return 0;
		k = bitindex(n);
		set = 0;
	}

	if (!deadfall(R_A | R_F, 3))
		return 0;

	saved += (strncmp(op0, "(hl", 3) == 0) ? 2 : 4;
	fmtstr(buf, "\t%s %d,%s\n", set ? pstr45 : pstr35, k, op0);
	replace(3, buf);
	n_bitset++;
	return 1;
}

/*
 * or a before sbc clears the carry a 16-bit subtract borrows.  When
 * the carry is already clear the or a is a byte spent on a flag that
 * is already the right way.  The value state carries the carry across
 * the run, so this is one query instead of a forward scan and a
 * whitelist of what leaves C alone.
 */
int
r_orclr(void)
{
	int j;

	if (!is(0, "or a"))
		return 0;
	j = nextsig(0);
	if (j < 0 || !starts(j, "sbc "))
		return 0;
	if (!visclear(&vbase))
		return 0;
	delline(0, 1);
	n_orclr++;
	saved += 1;
	return 1;
}


/*
 * A constant mask that cannot change the value.
 *
 * A is eight bits, so "and 255" leaves it alone; the only thing the
 * instruction still does is set the flags, and it goes when nothing
 * wants them.  Its H bit differs from "or a", which is why it is not
 * replaced when the flags are live.
 *
 * "or 0" and "xor 0" come from a bitwise OR with a small constant:
 * c1 splits the word into byte operations and the high byte's OR is
 * against zero.  They leave A alone and set exactly the flags "or a"
 * sets - H is clear in both, and no DAA is ever emitted - so they
 * shrink to "or a" when the flags are wanted, and go entirely when
 * they are not.
 */
int
r_masknoop(void)
{
	if (is(0, "and 255")) {
		if (!isdead(R_F, 1))
			return 0;
		delline(0, 1);
		n_masknoop++;
		saved += 2;
		return 1;
	}
	if (is(0, "or 0") || is(0, "xor 0")) {
		if (isdead(R_F, 1)) {
			delline(0, 1);
			saved += 2;
		} else {
			replace(1, "\tor a\n");
			saved += 1;
		}
		n_masknoop++;
		return 1;
	}
	return 0;
}

/*
 * A shift by eight or more.  c1 spells a constant count out one bit at
 * a time, and the first eight bits are a byte move: add hl,hl eight
 * times is ld h,l / ld l,0, and srl h / rr l eight times is ld l,h /
 * ld h,0.  Collapsing the run here covers every count past eight,
 * including the ones no P_EIGHT rule reaches, and leaves the remainder
 * to shift as before.  Only the logical right shift: an arithmetic one
 * has to carry the sign, which a byte move does not.
 */
int
r_shiftrun(void)
{
	int i;

	if (is(0, "add hl,hl")) {
		for (i = 0; is(i, "add hl,hl"); i++)
			;
		if (i < 8)
			return 0;
		delline(0, 8);
		insline(0, "\tld l,0\n");
		insline(0, "\tld h,l\n");
		n_shiftrun++;
		saved += 5;
		return 1;
	}
	if (is(0, "srl h") && is(1, "rr l")) {
		for (i = 0; is(2 * i, "srl h") && is(2 * i + 1, "rr l"); i++)
			;
		if (i < 8)
			return 0;
		delline(0, 16);
		insline(0, "\tld h,0\n");
		insline(0, "\tld l,h\n");
		n_shiftrun++;
		saved += 29;
		return 1;
	}
	return 0;
}

/*
 * Which rules can possibly match, rather than all of them.
 *
 * Every rule opens by demanding a particular opcode at the head of
 * the window, so one character of the key rules most of them out.
 * No two rules under different arms here can want the same opcode,
 * which is why the order between arms cannot matter; inside an arm
 * it is the order they were always tried in.
 *
 * The whole list used to run at every window position - fourteen
 * calls, nearly all of them returning on their first comparison,
 * 1,027,880 of them over the compiler's own sources.  The ld arm is
 * a third of all lines by itself and splits again on the register it
 * loads, which leaves 66,492.
 */
/*
 * ld (M),r / ld r,(M) - the load reads back what the store just wrote,
 * into the register that wrote it.  Nothing in between, and ld does
 * not touch the flags, so the load is dead.
 *
 * c1 has no store-to-load forwarding: "w = e->width" stores the local
 * and the next use of w loads it again even though the value is still
 * in the register.  The peephole tracks register values, not memory,
 * so the load survives.  119 sites over the corpus: 53 ld (M),hl /
 * ld hl,(M), 49 a, 17 l.
 *
 * The two instructions have to be adjacent - a label between them
 * could make the load somebody else's jump target - and the operands
 * identical text.
 */
int
r_reload(void)
{
	char *s = win[0].key;
	char *m, *p, *r, *q;
	char expect[KLEN];
	int n, len, nxt;

	/*
	 * Skipping comments, not labels: c1 puts its expression dumps
	 * between statements, and they are not instructions; a label
	 * would make the load a possible jump target.
	 */
	nxt = nextinsn(0);
	if (nxt < 0)
		return 0;
	if (s[0] != 'l' || s[1] != 'd' || s[2] != ' ' || s[3] != '(')
		return 0;
	m = s + 4;
	p = strchr(m, ')');
	if (!p || p[1] != ',' || p[2] == 0)
		return 0;
	r = p + 2;
	for (n = 0; r[n]; n++)
		;
	if (n > 2)
		return 0;		/* one- or two-character register */
	/* build "ld reg,(M)" */
	n = 0;
	expect[n++] = 'l';
	expect[n++] = 'd';
	expect[n++] = ' ';
	for (q = r; *q; q++)
		expect[n++] = *q;
	expect[n++] = ',';
	expect[n++] = '(';
	for (q = m; q < p; q++)
		expect[n++] = *q;
	expect[n++] = ')';
	expect[n] = 0;
	if (!is(nxt, expect))
		return 0;
	/*
	 * The load's length: (hl), (bc) and (de) are one byte; a frame
	 * slot or an absolute operand is three.
	 */
	len = 3;
	if (p - m == 2 && (m[0] == 'h' || m[0] == 'b' || m[0] == 'd'))
		len = 1;
	delline(nxt, 1);
	n_reload++;
	saved += len;
	return 1;
}

/*
 * A global array's address with the base parked on the stack while the
 * subscript is worked out in HL:
 *
 *	ld hl,BASE
 *	push hl
 *	<subscript in HL>
 *	pop de
 *
 * The push and pop carry BASE across the subscript and nothing else -
 * and nothing between them may touch the stack, DE, or a branch, all
 * checked below.  With that proved, BASE can go into DE at the top
 * instead and the pair goes: the code after the pop sees exactly the
 * state it did before, HL holding the subscript and DE the base.
 *
 * HL is the register the subscript works in, so taking BASE out of it
 * is safe only if the subscript writes both halves before it reads
 * either, and it has to write both - the address would otherwise have
 * used half of BASE as part of itself.
 *
 * This is the shape c1 emits for "u.olist[fd]": the lhs is a global
 * and the scaled subscript does not fit a rule's operand patterns, so
 * the sum falls to the general path that stages the base on the stack.
 */
int
r_idxbase(void)
{
	int j, pop, rh, rl;
	char *op;
	char buf[KLEN + 8];

	if (!starts(0, "ld hl,"))
		return 0;
	op = win[0].key + 6;
	/* ld de,(M) is a byte longer, and a register move is not this */
	if (op[0] == '\0' || op[0] == '(' || regat(op) != 0)
		return 0;
	if (!is(1, "push hl"))
		return 0;

	rh = rl = 0;
	pop = -1;
	for (j = 2; j < nwin; j++) {
		if (win[j].kind != L_INSN)
			return 0;		/* a label or data: no entry */
		if (starts(j, "pop ")) {
			if (popreg(j) != R_DE)
				return 0;
			pop = j;
			break;
		}
		if (starts(j, "push ") || starts(j, "call ") ||
		    isbranch(win[j].key) || starts(j, "ld sp,") ||
		    starts(j, "inc sp") || starts(j, "dec sp") ||
		    starts(j, "ex (sp)") || stackref(win[j].key))
			return 0;
		if ((reads(win[j].key) | writes(win[j].key)) & R_DE)
			return 0;
		if (!rh && (reads(win[j].key) & R_H))
			return 0;
		if (!rl && (reads(win[j].key) & R_L))
			return 0;
		if (writes(win[j].key) & R_H)
			rh = 1;
		if (writes(win[j].key) & R_L)
			rl = 1;
	}
	if (pop < 0 || !rh || !rl)
		return 0;

	fmtstr(buf, "\tld de,%s\n", op);
	delline(pop, 1);
	delline(1, 1);			/* push hl */
	replace(1, buf);		/* ld hl,BASE -> ld de,BASE */
	n_idxbase++;
	saved += 2;
	return 1;
}

/*
 * ex de,hl / add hl,de - the exchange only puts the operands the way
 * round the add was handed.  Addition is commutative and its flags are
 * symmetric, so the sum and flags are the same with the exchange gone;
 * only DE is left holding the other operand, which is why the pair
 * needs DE dead after it.
 *
 * The shape is what r_idxbase leaves behind once the stack staging is
 * gone: the base in DE and the index in HL, swapped so HL has the base.
 */
int
r_exadd(void)
{
	if (!is(0, "ex de,hl") && !is(0, "ex hl,de"))
		return 0;
	if (!is(1, "add hl,de"))
		return 0;
	if (!isdead(R_DE, 2))
		return 0;

	delline(0, 1);
	n_exadd++;
	saved += 1;
	return 1;
}

/*
 * ld hl,(M) / ld a,l  ->  ld a,(M)
 *
 * The word load is there only to hand its low byte to A.  When HL is
 * dead from the byte read on, only the byte is wanted, and it can come
 * straight from memory: one absolute byte load instead of a word load
 * and a register move, one byte saved.  c1 makes this shape wherever a
 * byte argument is taken from a word expression - a call's first
 * argument out of u.hl, a descriptor's low byte - so it is common.
 * ld touches no flags, so the two forms are exactly equivalent.
 *
 * The instructions must be adjacent: a label between them could make
 * the load somebody's jump target.  isdead() also refuses across an
 * unmarked label or a window it cannot see the end of.
 */
int
r_ldhla(void)
{
	char buf[KLEN + 8];
	int nxt;

	if (win[0].kind != L_INSN)
		return 0;
	if (strncmp(win[0].key, "ld hl,(", 7) != 0)
		return 0;
	nxt = nextinsn(0);
	if (nxt < 0 || !is(nxt, "ld a,l"))
		return 0;
	if (!isdead(R_HL, nxt + 1))
		return 0;
	/* "ld hl,(M)" -> "ld a,(M)" */
	fmtstr(buf, "\tld a,%s\n", win[0].key + 6);
	replace2(nxt, buf);
	n_ldhla++;
	saved += 1;
	return 1;
}

/*
 * Runs of pointer steps before a memory operation.  On the Z280 an
 * HL-relative address can carry a displacement, so:
 *
 *	inc hl / inc hl / inc hl / inc hl / ld a,(hl)
 *
 * is one "ld a,(hl+4)".  The steps only move HL and touch no flags;
 * once the displacement is folded into the instruction, the sequence
 * is gone.  HL must be dead after the operation because it no longer
 * ends up stepped, except when the operation itself overwrites HL.
 * A net-zero run is always removable.  Two steps cost one byte more
 * as a displacement, but remove two instructions, so that trade is
 * allowed; one step would cost two bytes and is left alone.
 */
static int
hlstep(char *k, int *d)
{
	if (strcmp(k, "inc hl") == 0) {
		*d = 1;
		return 1;
	}
	if (strcmp(k, "dec hl") == 0) {
		*d = -1;
		return 1;
	}
	return 0;
}

/*
 * The target forms the Z280 assembler can spell with (hl+dd), with
 * their original and folded sizes.  usesval marks ld (hl),hl, whose
 * stored value is HL itself and would change along with the address.
 * writeshl marks ld hl,(hl), which replaces HL with the loaded word.
 */
static char *hlu[] = {
	"add a,(hl)", "adc a,(hl)", "sub (hl)", "sbc a,(hl)",
	"and (hl)", "xor (hl)", "or (hl)", "cp (hl)", 0
};

static int
hlindexed(char *key, int delta, char *out, int *oldlen, int *newlen,
	int *writeshl, int *usesval)
{
	char *p, *q, *r;
	int i;

	*oldlen = 1;
	*newlen = 4;
	*writeshl = 0;
	*usesval = 0;

	if (strcmp(key, "ld a,(hl)") == 0 ||
	    strcmp(key, "ld (hl),a") == 0) {
		/* byte load/store */
	} else if (strcmp(key, "ld hl,(hl)") == 0) {
		*writeshl = 1;
	} else if (strcmp(key, "ld (hl),hl") == 0) {
		*usesval = 1;
	} else if (strcmp(key, "inc (hl)") == 0 ||
		   strcmp(key, "dec (hl)") == 0) {
		/* read-modify-write */
	} else {
		for (i = 0; hlu[i]; i++)
			if (strcmp(key, hlu[i]) == 0)
				break;
		if (!hlu[i]) {
			if (strncmp(key, "ld (hl),", 8) != 0)
				return 0;
			if (key[8] == 0 || regat(key + 8) != 0)
				return 0;
			*oldlen = 2;
			*newlen = 5;
		}
	}

	for (p = key; *p; p++)
		if (p[0] == '(' && p[1] == 'h' && p[2] == 'l' &&
		    p[3] == ')')
			break;
	if (!*p)
		return 0;
	q = out;
	for (r = key; r < p; r++)
		*q++ = *r;
	if (delta > 0)
		q = fmtstr(q, "(hl+%d)", delta);
	else
		q = fmtstr(q, "(hl-%d)", -delta);
	for (r = p + 4; *r; r++)
		*q++ = *r;
	*q = 0;
	return 1;
}

int
r_hlidx(void)
{
	char buf[KLEN + 16];
	char key[KLEN + 16];
	int d, delta, n, i, k, last, oldlen, newlen, writeshl, usesval;

	if (win[0].kind != L_INSN || !hlstep(win[0].key, &d))
		return 0;
	delta = d;
	n = 1;
	last = 0;
	for (;;) {
		i = nextsig(last);
		if (i < 0 || win[i].kind != L_INSN || !hlstep(win[i].key, &d))
			break;
		delta += d;
		n++;
		last = i;
	}
	k = nextsig(last);
	if (delta == 0) {
		for (i = last; i >= 0; i--)
			if (win[i].kind == L_INSN)
				delline(i, 1);
		n_hlidx++;
		saved += n;
		return 1;
	}
	if (k < 0 || win[k].kind != L_INSN)
		return 0;
	if (!hlindexed(win[k].key, delta, key, &oldlen, &newlen,
	    &writeshl, &usesval))
		return 0;
	if (usesval)
		return 0;
	if (!writeshl && !isdead(R_HL, k + 1))
		return 0;
	if (n + oldlen + 1 < newlen)
		return 0;

	fmtstr(buf, "\t%s\n", key);
	delline(k, 1);
	insline(k, buf);
	for (i = last; i >= 0; i--)
		if (win[i].kind == L_INSN)
			delline(i, 1);
	n_hlidx++;
	saved += n + oldlen - newlen;
	return 1;
}

/*
 * Sign extension of A into HL:
 *
 *	ld l,a / rla / sbc a,a / ld h,a
 *
 * is one EXTS A.  The same shape with the byte already in L, H or B
 * starts with a load of that register into A and L, and folds to
 * "ld a,r / exts a".  The original leaves A holding the sign mask
 * (00 or ff) and sets the flags through rla/sbc, so A and the flags
 * have to be dead afterwards for the one-instruction form to stand in.
 */
int
r_exts(void)
{
	char buf[KLEN + 8];
	char *k;
	int j1, j2, j3, j4, r;

	if (win[0].kind != L_INSN)
		return 0;
	k = win[0].key;

	if (strcmp(k, "ld l,a") == 0) {
		j1 = nextsig(0);
		if (j1 < 0 || !is(j1, "rla"))
			return 0;
		j2 = nextsig(j1);
		if (j2 < 0 || !is(j2, "sbc a,a"))
			return 0;
		j3 = nextsig(j2);
		if (j3 < 0 || !is(j3, "ld h,a"))
			return 0;
		if (!isdead(R_A | R_F, j3 + 1))
			return 0;
		delline(j3, 1);
		delline(j2, 1);
		delline(j1, 1);
		replace(1, "\texts a\n");
		n_exts++;
		saved += 2;
		return 1;
	}

	if (strcmp(k, "ld a,l") == 0) {
		j1 = nextsig(0);
		if (j1 < 0 || !is(j1, "rla"))
			return 0;
		j2 = nextsig(j1);
		if (j2 < 0 || !is(j2, "sbc a,a"))
			return 0;
		j3 = nextsig(j2);
		if (j3 < 0 || !is(j3, "ld h,a"))
			return 0;
		if (!isdead(R_A | R_F, j3 + 1))
			return 0;
		delline(j3, 1);
		delline(j2, 1);
		delline(j1, 1);
		insline(j1, "\texts a\n");
		n_exts++;
		saved += 1;
		return 1;
	}

	if (strncmp(k, "ld l,", 5) != 0 || k[5] == 0 || k[6] != 0)
		return 0;
	if (!strchr("bcdehl", k[5]))
		return 0;
	r = k[5];
	j1 = nextsig(0);
	if (j1 < 0 || win[j1].kind != L_INSN ||
	    strncmp(win[j1].key, "ld a,", 5) != 0 ||
	    win[j1].key[5] != r || win[j1].key[6] != 0)
		return 0;
	j2 = nextsig(j1);
	if (j2 < 0 || !is(j2, "rla"))
		return 0;
	j3 = nextsig(j2);
	if (j3 < 0 || !is(j3, "sbc a,a"))
		return 0;
	j4 = nextsig(j3);
	if (j4 < 0 || !is(j4, "ld h,a"))
		return 0;
	if (!isdead(R_A | R_F, j4 + 1))
		return 0;
	delline(j4, 1);
	delline(j3, 1);
	delline(j2, 1);
	delline(j1, 1);
	insline(j1, "\texts a\n");
	fmtstr(buf, "\tld a,%c\n", r);
	replace(1, buf);
	n_exts++;
	saved += 2;
	return 1;
}

/*
 * A boolean comparison materialised as a value:
 *
 *      ld a,0
 *      jr cc,$+3        (or jp cc,$+4)
 *      inc a
 *      ld l,a
 *      ld h,0
 *
 * The taken path has A=0 and the fall-through has A=1, so A is in
 * 0..1 and EXTS A produces the same HL as ld l,a / ld h,0.  EXTS
 * leaves the flags alone, as do the two loads it replaces, and it
 * saves a byte.  The branch displacement has to be the one that skips
 * exactly the inc a: $+3 after the two-byte jr, $+4 after the
 * three-byte jp.
 */
int
r_boolhl(void)
{
	char *b;
	int n, j1, j2, j3, j4;

	if (!is(0, "ld a,0"))
		return 0;
	j1 = nextsig(0);
	if (j1 < 0 || win[j1].kind != L_INSN)
		return 0;
	b = win[j1].key;
	n = strlen(b);
	if (n < 6)
		return 0;
	if (starts(j1, "jr ")) {
		if (strcmp(b + n - 4, ",$+3") != 0)
			return 0;
	} else if (starts(j1, "jp ")) {
		if (strcmp(b + n - 4, ",$+4") != 0)
			return 0;
	} else
		return 0;
	j2 = nextsig(j1);
	if (j2 < 0 || !is(j2, "inc a"))
		return 0;
	j3 = nextsig(j2);
	if (j3 < 0 || !is(j3, "ld l,a"))
		return 0;
	j4 = nextsig(j3);
	if (j4 < 0 || !is(j4, "ld h,0"))
		return 0;

	delline(j4, 1);
	delline(j3, 1);
	insline(j3, "\texts a\n");
	n_exts++;
	saved += 1;
	return 1;
}

/*
 * A store to L that nothing reads before L is overwritten again.
 * Widening a byte to a short emits ld l,a / ld h,0, and a later
 * byte-width mask emits and n / ld l,a: the first ld l,a is dead.
 */
static int
andimm(int i)
{
	if (i < 0 || strncmp(win[i].key, "and ", 4) != 0)
		return 0;
	return win[i].key[4] >= '0' && win[i].key[4] <= '9';
}

/*
 * The widen/mask sequence:
 *
 *      ld l,a / ld h,0 / and n / ld l,a
 *      ld l,a / ld h,0 / ld a,l / and n / ld l,a
 *
 * has a dead first ld l,a: the final ld l,a rewrites L, and the
 * immediate AND does not read L.  In the longer form the ld a,l is
 * redundant too, as A has not been written between it and the first
 * ld l,a.  Only an immediate AND qualifies: and (hl) or and l would
 * read the HL the removed load set up.  The first ld l,a is kept when
 * a call or something else could want L in between, so this does not
 * rely on general liveness across calls.
 */
/*
 * Zero-extending a byte to a short and then shifting it right.
 *
 * c1 promotes a byte to int before a shift, so "ubyte >> 3" becomes
 * WIDEN + RSHIFT:short and emits ld h,0 followed by srl/sra h / rr l
 * once per bit.  With H already zero each pair shifts a zero into L's
 * top bit, so it is just srl l and leaves the same flags; H stays zero
 * for the next pair.  Keep the ld h,0: the result is still a short.
 */
int
r_byteshift(void)
{
	int j, k, n = 0;

	if (!is(0, "ld h,0"))
		return 0;
	j = nextsig(0);
	while (j >= 0 && (is(j, "srl h") || is(j, "sra h"))) {
		k = nextsig(j);
		if (k < 0 || !is(k, "rr l"))
			break;
		delline(k, 1);
		delline(j, 1);
		insline(j, "\tsrl l\n");
		n++;
		j = nextsig(j);
	}
	if (!n)
		return 0;
	n_byteshift += n;
	saved += 2 * n;
	return 1;
}

int
r_deadld(void)
{
	int j1, j2, j3, j4;

	if (!is(0, "ld l,a"))
		return 0;
	j1 = nextsig(0);
	if (j1 < 0 || !is(j1, "ld h,0"))
		return 0;
	j2 = nextsig(j1);
	if (andimm(j2)) {
		j3 = nextsig(j2);
		if (j3 < 0 || !is(j3, "ld l,a"))
			return 0;
		delline(0, 1);
		n_deadld++;
		saved += 1;
		return 1;
	}
	if (j2 < 0 || !is(j2, "ld a,l"))
		return 0;
	j3 = nextsig(j2);
	if (!andimm(j3))
		return 0;
	j4 = nextsig(j3);
	if (j4 < 0 || !is(j4, "ld l,a"))
		return 0;

	delline(j2, 1);
	delline(0, 1);
	n_deadld++;
	saved += 2;
	return 1;
}

/*
 * A byte times a byte, promoted to a short.  C widens both operands
 * before the multiply:
 *
 *	ld a,rhs / ld l,a / ld h,0 / ex de,hl
 *	ld a,lhs / ld l,a / ld h,0 / call amul
 *
 * (or rla/sbc a,a/ld h,a for a signed byte), then calls the 16-bit
 * helper.  The Z280 MULT/MULTU does this directly: A times a byte
 * gives the full 16-bit product in HL, and its source can name the
 * original load operand.  Check that the source is one the
 * instruction can encode and that it does not read A, which the left
 * load overwrites.
 */
static int
muloperand(char *op)
{
	if (!*op)
		return 0;
	if (op[0] == '(') {
		if (strcmp(op, "(bc)") == 0 || strcmp(op, "(de)") == 0 ||
		    strcmp(op, "(ix)") == 0 || strcmp(op, "(iy)") == 0 ||
		    strcmp(op, "(sp)") == 0 || strcmp(op, "(pc)") == 0)
			return 0;
		return 1;
	}
	if ((op[0] >= '0' && op[0] <= '9') || op[0] == '-' ||
	    op[0] == '$' || op[0] == '\'')
		return 1;
	if (strcmp(op, "b") == 0 || strcmp(op, "c") == 0 ||
	    strcmp(op, "d") == 0 || strcmp(op, "e") == 0 ||
	    strcmp(op, "h") == 0 || strcmp(op, "l") == 0 ||
	    strcmp(op, "ixh") == 0 || strcmp(op, "ixl") == 0 ||
	    strcmp(op, "iyh") == 0 || strcmp(op, "iyl") == 0)
		return 1;
	return 0;
}

static int
bytemul_signed()
{
	if (!starts(0, "ld a,"))
		return 0;
	return is(1, "ld l,a") && is(2, "rla") && is(3, "sbc a,a") &&
	    is(4, "ld h,a") && is(5, "ex de,hl") && starts(6, "ld a,") &&
	    is(7, "ld l,a") && is(8, "rla") && is(9, "sbc a,a") &&
	    is(10, "ld h,a") && is(11, "call amul");
}

int
r_bytemul(void)
{
	char lhs[KLEN], rhs[KLEN], buf[KLEN + 16];
	int n, li;
	char *sign;

	if (!starts(0, "ld a,"))
		return 0;
	if (is(1, "ld l,a") && is(2, "ld h,0") && is(3, "ex de,hl") &&
	    starts(4, "ld a,") && is(5, "ld l,a") && is(6, "ld h,0") &&
	    is(7, "call amul")) {
		n = 8;
		li = 4;
		sign = "multu";
	} else if (bytemul_signed()) {
		n = 12;
		li = 6;
		sign = "mult";
	} else
		return 0;
	strncpy(rhs, win[0].key + 5, KLEN - 1);
	rhs[KLEN - 1] = 0;
	strncpy(lhs, win[li].key + 5, KLEN - 1);
	lhs[KLEN - 1] = 0;
	if (!muloperand(rhs))
		return 0;

	delline(0, n);
	fmtstr(buf, "\tld a,%s\n", lhs);
	insline(0, buf);
	fmtstr(buf, "\t%s a,%s\n", sign, rhs);
	insline(1, buf);
	n_bytemul++;
	saved += n == 8 ? 8 : 10;
	return 1;
}

/*
 * A byte divided or reduced by a byte constant, promoted to a short.
 * C widens the dividend before calling the 16-bit helper:
 *
 *	ld a,dv / ld l,a / ld h,0 / ld de,10 / call adiv
 *
 * The Z280 DIVU (and DIV for a sign-extended byte) is a 16/8 divide
 * with the quotient in A and the remainder in L.  The dividend's
 * zero-extension leaves H at zero and DIVU leaves it alone, so for an
 * unsigned byte neither the quotient (ld l,a) nor the remainder needs
 * extending.  For a signed byte, DIV leaves the remainder's low byte
 * in L, and A/L are sign-extended to the short the helper would have
 * returned.
 *
 * Only a constant divisor is transformed.  The division trap cannot
 * be disabled: DIV traps on a zero divisor and on a quotient outside
 * the 8-bit range.  The constant check makes both impossible, since
 * the dividend is a byte and the constant is nonzero and fits the
 * instruction's source.  A variable divisor, including a signed byte
 * that could be -1, stays with the helper.
 */
static int
byte_div_ext(int i, int *uns)
{
	if (!is(i, "ld l,a"))
		return -1;
	if (is(i + 1, "ld h,0")) {
		*uns = 1;
		return i + 2;
	}
	if (is(i + 1, "rla") && is(i + 2, "sbc a,a") &&
	    is(i + 3, "ld h,a")) {
		*uns = 0;
		return i + 4;
	}
	return -1;
}

static int
byte_div_op(char *helper, int *mod)
{
	if (strcmp(helper, "adiv") == 0 || strcmp(helper, "ldiv") == 0) {
		*mod = 0;
		return 1;
	}
	if (strcmp(helper, "amod") == 0 || strcmp(helper, "lmod") == 0) {
		*mod = 1;
		return 1;
	}
	return 0;
}

int
r_bytediv(void)
{
	char buf[KLEN + 16];
	char constbuf[KLEN];
	char dvsrc[KLEN];
	char *constop;
	int du, i, calli, mod, cval;

	if (!starts(0, "ld a,"))
		return 0;
	i = byte_div_ext(1, &du);
	if (i < 0 || !starts(i, "ld de,"))
		return 0;
	if (!vnumber(win[i].key + 6, &cval))
		return 0;
	calli = i + 1;
	if (!starts(calli, "call "))
		return 0;
	if (!byte_div_op(win[calli].key + 5, &mod))
		return 0;
	constop = win[i].key + 6;
	strncpy(constbuf, constop, KLEN - 1);
	constbuf[KLEN - 1] = 0;
	if (du) {
		if (cval < 1 || cval > 255)
			return 0;
		fmtstr(buf, "\tld e,%s\n", constbuf);
		delline(i, 1);
		insline(i, buf);
		delline(calli, 1);
		insline(calli, "\tdivu hl,e\n");
		if (!mod)
			insline(calli + 1, "\tld l,a\n");
		n_bytediv++;
		if (mod)
			saved += 1;
		return 1;
	}
	if (cval < -128 || cval > 127 || cval == 0 || cval == -1)
		return 0;
	strncpy(dvsrc, win[0].key + 5, KLEN - 1);
	dvsrc[KLEN - 1] = 0;
	delline(0, calli + 1);
	fmtstr(buf, "\tld a,%s\n", dvsrc);
	insline(0, buf);
	insline(1, "\texts a\n");
	fmtstr(buf, "\tld e,%s\n", constbuf);
	insline(2, buf);
	insline(3, "\tdiv hl,e\n");
	if (!mod) {
		insline(4, "\texts a\n");
		saved -= 1;
	} else {
		insline(4, "\tld a,l\n");
		insline(5, "\texts a\n");
		saved -= 2;
	}
	n_bytediv++;
	return 1;
}

int
applyrules(void)
{
	char *k = win[0].key;

	switch (k[0]) {
	case 'd':
		return r_hlidx();
	case 'e':
		if (r_exx())
			return 1;
		if (r_exadd())
			return 1;
		return r_exde();
	case 'a':
		if (r_masknoop())
			return 1;
		return r_shiftrun();
	case 'c':
		return r_hlarg();
	case 'i':
		if (r_incsp())
			return 1;
		return r_hlidx();
	case 'o':
		if (r_masknoop())
			return 1;
		return r_orclr();
	case 'x':
		if (r_masknoop())
			return 1;
		return r_xordup();
	case 'p':
		if (r_fenter())
			return 1;
		if (r_pushswap())
			return 1;
		if (r_pushsave())
			return 1;
		return r_pushpop();
	case 'j':
		if (r_invjp())
			return 1;
		if (r_ccall())
			return 1;
		if (r_cret())
			return 1;
		return r_jpnext();
	case 's':
		return r_shiftrun();
	case 'l':
		if (k[1] != 'd')
			return 0;
		if (k[2] == 'a' && k[3] == ' ') {
			if (r_ldamove())
				return 1;
			return r_ldaload();
		}
		if (k[2] != ' ')
			return 0;
		if (k[3] == '(' && r_reload())
			return 1;		/* ld (M),r ; ld r,(M) */
		if (k[3] == 's')
			return r_fexit();	/* ld sp,iy */
		if (k[3] == 'h' && r_byteshift())	/* ld h,0 ; srl h / rr l -> srl l */
			return 1;
		if (k[3] == 'h' && r_idxbase())	/* ld hl,BASE ; push hl ... pop de */
			return 1;
		if (k[3] == 'h' && r_ldhla())	/* ld hl,(M) ; ld a,l -> ld a,(M) */
			return 1;
		if (k[3] == 'h' && r_outi())	/* ld hl,n -> oarg */
			return 1;
		if (k[3] == 'h' && r_pushimm())	/* ld hl,n ; push hl -> push n */
			return 1;
		if (k[3] == 'd' && r_m1cmp())	/* ld de,-1 */
			return 1;
		if (k[3] == 'a') {
			if (r_bytediv())		/* widened byte divide -> div/divu */
				return 1;
			if (r_bytemul())		/* widened byte multiply -> mult/multu */
				return 1;
			if (r_bounce())		/* ld a,x then ld r,a */
				return 1;
			if (r_and0())		/* ld a,x then and 0 */
				return 1;
			if (r_ldazero())	/* ld a,0 -> xor a */
				return 1;
			if (r_boolhl())		/* bool in A -> zero-extend via exts */
				return 1;
			if (r_bitset())		/* ld a,(p) ; or/and N ; ld (p),a -> set/res */
				return 1;
		}
		if (k[3] == 'l' && r_deadld())	/* ld l,a dead before L is rewritten */
			return 1;
		if (k[3] == 'l' && r_pushsrc())	/* ld l,c ; ld h,b ; push hl -> push bc */
			return 1;
		if (k[3] == 'l' && r_ptrload())	/* ld l,c ; ld h,b ; ld a,(hl) -> ld a,(bc) */
			return 1;
		if (r_ixcopy())			/* ld c,ixl ; ld b,ixh -> push ix ; pop bc */
			return 1;
		if (r_hlzero())			/* ld (hl),0 ; inc hl ... -> ld (hl),a */
			return 1;
		if (r_autozero())		/* ld (iy+d),0 ... -> xor a ; ld (iy+d),a */
			return 1;
		if (r_reuse())			/* ld de,n ; add hl,de -> add hl,bc */
			return 1;
		if (r_exts())			/* sign extend A into HL -> exts a */
			return 1;
		return r_constdup();		/* ld reg,const already there */
	}
	return 0;
}

void
report(void)
{
	char buf[256];
	char *p;

	p = fmtstr(buf, "peep: frame %d  incsp %d  pushpop %d"
		"  bounce %d  and0 %d  invjp %d  oarg %d\n",
		n_frame, n_incsp, n_pushpop, n_bounce, n_and0, n_invjp,
		n_outi);
	errout(buf);
	p = fmtstr(buf, "peep: exx %d  m1cmp %d  ccall %d  cret %d"
		"  jpnext %d  hlarg %d  noframe %d  pushimm %d  pool ",
		n_exx, n_m1cmp, n_ccall, n_cret, n_jpnext, n_hlarg,
		n_noframe, n_pushimm);
	p = fmtlong(p, poolmerged);
	p = fmtstr(p, " = ");
	p = fmtlong(p, saved);
	fmtstr(p, " bytes\n");
	errout(buf);
	p = fmtstr(buf, "peep: constdup %d  orclr %d  reuse %d  pushsrc %d"
		"  ptrload %d  ixcopy %d  autozero %d  xordup %d\n",
		n_constdup, n_orclr, n_reuse, n_pushsrc, n_ptrload, n_ixcopy,
		n_autozero, n_xordup);
	errout(buf);
	p = fmtstr(buf, "peep: exde %d  ldazero %d  bitset %d  pushswap %d"
		"  pushsave %d  bytestore 0  astore 0  reload %d"
		"  shiftrun %d\n",
		n_exde, n_ldazero, n_bitset, n_pushswap, n_pushsave,
		n_reload, n_shiftrun);
	errout(buf);
	p = fmtstr(buf, "peep: masknoop %d  ldhla %d  idxbase %d  exadd %d"
		"  ldamove %d  ldaload %d\n",
		n_masknoop, n_ldhla, n_idxbase, n_exadd, n_ldamove,
		n_ldaload);
	errout(buf);
	p = fmtstr(buf, "peep: hlidx %d  exts %d  deadld %d  byteshift %d  bytemul %d  bytediv %d\n",
		n_hlidx, n_exts, n_deadld, n_byteshift, n_bytemul, n_bytediv);
	errout(buf);
}

/* vim: set tabstop=4 shiftwidth=4 noexpandtab: */
