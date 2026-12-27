/*
 * rewrite.c - table-driven expression tree rewriting
 *
 * Compact pattern language:
 *   Operators: + * - / % & | ^ < > D V L I N P _ 0 =
 *   Pattern:   op(left,right) or op(child) or op
 *   Examples:  L          matches LOCALVAR
 *              +(D(V),N)  matches PLUS(DEREF(REGVAR),NUMBER)
 *              *(_,P)     matches STAR(any,POW2)
 */
#include "pass2.h"
#include "expr.h"
#include "opcodes.h"
#include "rules.h"
#include "lexeme.h"
#include "match.h"

/* Label counter for short-circuit jumps */
int labelcnt;		/* shared with lower.c */

/*
 * The index register a rule just matched: R_IX or R_IY, or 0 for a rule
 * with no index-register requirement.  Set while the register constraint
 * is checked, so $i/$I/$J can spell ix/iy, ixl/iyl, ixh/iyh in the
 * template that follows.
 */
static char curidx;

static void ruleunpack(struct rulep *p, struct rule *r);

#ifdef DEBUG
#include <stdio.h>
#include <stdlib.h>

/*
 * Which rules have fired.
 *
 * A rule that matches nothing is worse than absent: it reads as
 * coverage that does not exist.  One sat in this table for a long time
 * emitting bit n,(iy+d), correct and unreachable, because an AND
 * reduced its left operand before any rule could see it - and every
 * test passed the whole time, because the code that ran instead was
 * right, only longer.
 *
 * Set CCC_RULEHITS to a file name and each run appends what it used.
 * Debug build only: the counters are host-side bookkeeping and the
 * Z80 build has never seen them.
 */
#define MAXRULES 1024
static unsigned long rulehits[MAXRULES];

void
rulehit(int i)
{
	if (i >= 0 && i < MAXRULES)
		rulehits[i]++;
}

void
dumphits(void)
{
	char *path = getenv("CCC_RULEHITS");
	FILE *f;
	int i;
	struct rule rd;

	if (!path || !(f = fopen(path, "a")))
		return;
	/*
	 * The rule's own fields, not rulepat[].  That array is a second
	 * copy of what the table already says and it had drifted: 705
	 * spellings against 765 rules, six short before this year's
	 * additions, and once the table was sorted by root op the two
	 * no longer described the same rule at any index - the dump
	 * named a multiply for a program that has none.  Walking rules[]
	 * while indexing it also ran off the end and dropped a core.
	 *
	 * Printed from the rule itself, this cannot drift.
	 */
	for (i = 0; i < nrules; i++) {
		ruleunpack(&rules[i], &rd);
		fprintf(f, "%d\t%lu\top=%d lop=%d rop=%d sub=%d sfx=%d%s\n",
		    i, rulehits[i], ruleop[i], RLOP(&rd), rd.rop,
		    RSUBOP(&rd), rd.sfx,
		    rd.asmtpl ? "" : " (transform)");
	}
	fclose(f);
}
#endif

/* Forward declarations */
Expr *rewrite1(Expr *e);
Expr *valtohl(Expr *e);
unsigned char baseop(unsigned char op);
unsigned char islocdesc(Expr *e);
unsigned char isdestreg(Expr *e);






#ifdef DEBUG
#include "debug.h"
#include <stdio.h>

#endif


/*
 * Map single char to opcode (or special pattern value)
 */




/*
 * Get node by path string: L=left, R=right, LL=left->left, etc.
 */
Expr *
getpath(Expr *e, unsigned char p)
{
	if (p == P_NONE) return e;
	if (p == P_L) return e ? e->left : 0;
	if (p == P_R) return e ? e->right : 0;
	if (p == P_LL) return (e->left) ? e->left->left : 0;
	return 0;
}

/*
 * Emit index register name
 */
char *
idxregname(unsigned char reg)
{
	switch (reg) {
	case R_IX: return "ix";
	case R_IY:
	case R_IYIDX: return "iy";
	}
	return "??";
}

/*
 * Interpolate asm template, emitting to output
 * $X where X is path (L, R, LL, LR, etc) interpolates that node
 * Modifiers after path:
 *   l - low byte of number
 *   h - high byte of number
 *   + - increment index offset by 1
 * Special:
 *   $t - target low register (l or e based on e->tgt)
 *   $u - target high register (h or d based on e->tgt)
 *   $T - target register pair (hl or de)
 *   %(text) - repeat text N times where N is right operand value
 */
/*
 * Put the shared sequences back.  A byte with the high bit set is an
 * index into fragtab; everything else is itself.
 *
 * This runs before any interpolation rather than during it, because
 * the repeat construct copies its span literally and would otherwise
 * hand a raw index straight to the output.  Expanding first means
 * nothing else in here has to know fragments exist.
 */
void
expandtpl(char *tpl, char *buf)
{
	unsigned char *s = (unsigned char *)tpl;
	char *d = buf, *f;
	char *end = buf + TPLMAX - 1;

	while (*s) {
		if (*s & 0x80) {
			for (f = fragtab[*s & 0x7f]; *f && d < end; f++)
				*d++ = *f;
			s++;
		} else if (d < end) {
			*d++ = *s++;
		} else {
			break;
		}
	}
	*d = 0;
}

/*
 * Emit [a, z) as one string.  Template text used to go out a
 * character at a time through outc(), which the stack-depth counter
 * cannot see; emitting whole spans keeps push/pop parseable at out().
 */
static void
emitspan(char *a, char *z)
{
	char save = *z;
	*z = 0;
	out(a);
	*z = save;
}

void
emitasm(char *tpl, Expr *e)
{
	char expbuf[TPLMAX];
	char *p;
	char path[8];
	int i, offadj;
	char mod;
	Expr *n;
	long val;
	int cnt;
	char *start;

	expandtpl(tpl, expbuf);
	p = expbuf;

	while (*p) {
		/* %(text) - repeat text N times where N is right operand */
		if (*p == '%' && *(p+1) == '(') {
			p += 2;
			start = p;
			/* find closing paren */
			while (*p && *p != ')') p++;
			/* get count from right operand */
			cnt = (e->right->op == NUMBER) ?
			      (int)e->right->u.val : 1;
			/* emit the enclosed text cnt times */
			for (i = 0; i < cnt; i++)
				emitspan(start, p);
			if (*p == ')') p++;
			continue;
		}
		if (*p == '$') {
			p++;
			/* $$ escapes the assembler's own $, the address of
			 * the current instruction */
			if (*p == '$') {
				outc('$');
				p++;
				continue;
			}
			/*
			 * $B is a bitfield's width and offset, packed the
			 * way bfext and bfins want them: offset in the
			 * high nibble, width in the low.  The values are
			 * fixed at the site, so they ride in the text -
			 * .db $B - instead of being marshalled into a
			 * register.
			 */
			if (*p == 'B') {
				int info;
				info = e->u.bf.off;
				info = (info << 4) | e->u.bf.wid;
				outf("%d", info);
				p++;
				continue;
			}
			/*
			 * $[ and $] bracket a call to one of the 16-bit
			 * helpers, which take their second operand off the
			 * stack with a pop bc and do not put it back.  A
			 * register variable living in BC has to be saved
			 * across that, and only here is it known whether
			 * there is one - the table cannot say.
			 *
			 * Without it "t = a * a" in a function with a
			 * register variable quietly destroyed the variable,
			 * and when the variable was a loop subscript doing
			 * the multiplying, the loop did not end.
			 */
			/*
			 * Unconditional now, where it used to ask
			 * bcinuse().  What is left inside a $[ $] pair is
			 * a template that writes B ITSELF - the variable
			 * shifts, which count with djnz - and the caller's
			 * BC has to survive that whether or not a variable
			 * of this function's own lives there.
			 *
			 * It could be conditional while the prologue saved
			 * BC in every function: a function with nothing in
			 * BC had already handed the caller's copy to the
			 * frame, so clobbering it here cost nothing.  Now
			 * that savesbc() answers from the header, such a
			 * function saves nothing, and this is the only
			 * thing standing between a variable shift and the
			 * caller's register variable.
			 *
			 * It costs nothing today - no function in the tree
			 * pairs a variable shift with an empty BC - which
			 * is precisely why it must not be left to luck.
			 */
			if (*p == '[') {
				out(p2_pushbc);
				p++;
				continue;
			}
			if (*p == ']') {
				out(p2_popbc);
				p++;
				continue;
			}
			/* Target register substitution */
			if (*p == 't') {
				outc(e->tgt == R_DE ? 'e' : 'l');
				p++;
				continue;
			}
			if (*p == 'u') {
				outc(e->tgt == R_DE ? 'd' : 'h');
				p++;
				continue;
			}
			if (*p == 'T') {
				out(e->tgt == R_DE ? "de" : "hl");
				p++;
				continue;
			}
			/* Index register substitution, for a rule that matched
			 * RF_IXIY: $i the pair, $I the low byte, $J the high */
			if (*p == 'i') {
				out(curidx == R_IY ? "iy" : "ix");
				p++;
				continue;
			}
			if (*p == 'I') {
				out(curidx == R_IY ? "iyl" : "ixl");
				p++;
				continue;
			}
			if (*p == 'J') {
				out(curidx == R_IY ? "iyh" : "ixh");
				p++;
				continue;
			}
			/* collect path chars */
			for (i = 0; i < 7 && (*p == 'L' || *p == 'R'); i++)
				path[i] = *p++;
			path[i] = 0;
			/* check for modifier */
			mod = 0;
			offadj = 0;
			if (*p == 'l' || *p == 'h' ||
			    *p == '2' || *p == '3' ||
			    *p == 'a' || *p == 'w' || *p == 'W' ||
			    *p == 'o' || *p == 'r' || *p == 'n') {
				mod = *p++;
			}
			while (*p == '+') {
				offadj++;
				p++;
			}
			/* Special: $RL (right child name) */
			if (path[0] == 'R' && path[1] == 'L') {
				n = (e->right) ? e->right->left : 0;
			} else {
				/* navigate to node */
				n = e;
				for (i = 0; path[i] && n; i++) {
					if (path[i] == 'L') n = n->left;
					else n = n->right;
				}
			}
			/* emit based on node type */
			if (n) {
				if (n->op == NUMBER) {
					val = n->u.val;
					/* l h 2 3 select the four bytes */
					/*
					 * w and W are the two WORDS of a
					 * long, as l h 2 3 are its bytes.
					 * Without them a long constant had
					 * to be laid down a byte at a time
					 * through (hl) - fourteen bytes
					 * where two ld (nn),hl are twelve.
					 */
					if (mod == 'w') val = val & 0xffff;
					else if (mod == 'W')
						val = (val >> 16) & 0xffff;
					else if (mod == 'l') val = val & 0xff;
					else if (mod == 'h') val = (val >> 8) & 0xff;
					else if (mod == '2') val = (val >> 16) & 0xff;
					else if (mod == '3') val = (val >> 24) & 0xff;
					/*
					 * 'a' - an ADDRESS.  Sixteen bits
					 * with no sign to them, because
					 * outd() spells a word signed and
					 * asz will not take "ld (-4096),hl".
					 * offadj reaches the second word of
					 * a long, as it does for a SYMREF.
					 */
					if (mod == 'a') {
						outu((int)(val + offadj));
						continue;
					}
					/* 'n' - negate the constant, so a
					 * subtraction becomes an LDA
					 * add of the other sign */
					if (mod == 'n')
						val = -val;
					outd(val);
				} else if (n->op == SYMREF) {
					/* honour $L+ here too - without it a
					 * template reaching for the second
					 * word of a long silently addressed
					 * the first one again */
					out(symname(namekind(n), n->u.symref.name));
					val = n->u.symref.off + offadj;
					if (val != 0) {
						/*
						 * "+80" is only right after a
						 * name; a nameless symref IS
						 * the address and prints bare.
						 */
						if (val > 0 && n->u.symref.name)
							outc('+');
						outd(val);
					}
				} else if (n->op == INDEX) {
					/* o and r split it into the offset and
					 * the register, for templates that
					 * have to do the arithmetic themselves
					 * rather than let (ix+d) do it.  Those
					 * keep IY as the base - IY+off names
					 * the same slot the SP-relative form
					 * does, while IY still exists.  Only
					 * the direct (reg+off) spelling is
					 * SP-relative. */
					if (mod == 'o') {
						outd(n->u.var.off + offadj);
					} else if (mod == 'r') {
						out(idxregname(n->u.var.reg));
					} else if (n->u.var.reg == R_IY) {
						out("sp");
						val = n->u.var.off + offadj +
						      stackdepth;
						if (val >= 0) outc('+');
						outd(val);
					} else {
						out(idxregname(n->u.var.reg));
						val = n->u.var.off + offadj;
						if (val >= 0) outc('+');
						outd(val);
					}
				} else if (n->op == LOCALVAR) {
					/* raw frame offset, for address
					 * arithmetic templates */
					outd(n->u.var.off + offadj);
				} else if (n->op == REGVAR) {
					/* a register variable's name: $r the
					 * pair, $i/$j the index-register bytes */
					if (mod == 'i' || mod == 'j') {
						if (n->u.var.reg == R_IX ||
						    n->u.var.reg == R_IY) {
							out(idxregname(n->u.var.reg));
							outc(mod == 'i' ? 'l' : 'h');
						} else
							out("?byte?");
					} else {
						switch (n->u.var.reg) {
						case R_BC: out("bc"); break;
						case R_DE: out("de"); break;
						case R_HL: out("hl"); break;
						case R_IX:
						case R_IY: out(idxregname(n->u.var.reg)); break;
						default: out("?reg?"); break;
						}
					}
				} else {
					/* template navigated to a node the
					 * emitter can't print - make the
					 * assembler flag it loudly */
					outf("?op%d?", n->op);
				}
			} else {
				out("?null?");
			}
		} else {
			char *run = p;
			while (*p && *p != '$' && *p != '%')
				p++;
			emitspan(run, p);
		}
	}
}


/*
 * Nearly every rewrite that has emitted its own code ends the same way:
 * make a node standing for the answer in HL, give it the destination
 * the original was asked for, and free what it replaced.  Eleven copies
 * of four statements became this.
 *
 * op is what to call the answer: INHL where the rewrite names the
 * register outright, CODE where it leaves the typing to the pass below
 * that turns CODE into INHL/INDE/INA by its register.
 *
 * The seven rewrites that build their node in a branch - a different
 * register in each arm - keep their own tails.  Sharing just the last
 * three statements with them was tried and cost two bytes: passing two
 * pointers to a function is dearer than the stores it saves.
 */
Expr *
donehl(Expr *e, unsigned char op)
{
	Expr *n = mkcode(e->width, R_HL);

	n->op = op;
	n->dest = e->dest;
	freeexpr(e);
	return n;
}

/*
 * The byte counterpart: a call whose prototype says it returns an
 * 8-bit value comes back in A, and the caller's comparison can read it
 * there without marshalling HL into A first.  Same three statements as
 * donehl; a shared function with a register argument was two bytes
 * dearer than the stores it saves.
 */
Expr *
donea(Expr *e, unsigned char op)
{
	Expr *n = mkcode(e->width, R_A);

	n->op = op;
	n->dest = e->dest;
	freeexpr(e);
	return n;
}

/*
 * The register each RF_REG value demands, indexed by the field shifted
 * down.  Slot 1 is RF_IXIY, which accepts either index register and is
 * tested by hand; slot 0 is no requirement at all and never reached.
 */
static char regwant[8] = {
	0, 0, R_BC, R_DE, R_HL, R_IX, R_C, R_B
};

/*
 * The flag a comparison answers in, once its operands have been
 * subtracted.  EQ and NEQ read the zero bit whatever the signedness;
 * the orderings read carry when unsigned and sign when the template
 * has folded overflow into it.  LE and GT are not here: a rule that
 * serves them has already swapped the operands, which turns them into
 * GE and LT, and it is those the caller asks about.
 */
unsigned char
ccflag(unsigned char op, int signed_)
{
	switch (op) {
	case EQ:  return F_Z;
	case NEQ: return F_NZ;
	case LT:  return signed_ ? F_M : F_C;
	case GE:  return signed_ ? F_P : F_NC;
	case LE:  return signed_ ? F_P : F_NC;	/* swapped: reads as GE */
	case GT:  return signed_ ? F_M : F_C;	/* swapped: reads as LT */
	}
	return 0;
}
/*
 * The replacement op for a rule whose rule's rep is not its op.  Only
 * REPALT rules call this, and repalt[] is sorted by rule index, so the
 * lookup is a binary search over the few exceptions.
 */
static unsigned char
repof(unsigned short idx)
{
	unsigned char lo = 0, hi = repaltn;

	while (lo < hi) {
		unsigned char mid = (unsigned char)((lo + hi) >> 1);

		if (repalt[mid].idx < idx)
			lo = (unsigned char)(mid + 1);
		else
			hi = mid;
	}
	return repalt[lo].rep;
}

/*
 * Emit the address of a frame slot or struct member for LDA: sp plus
 * the static offset and current stack depth for a frame slot (reg ==
 * R_IY), index-register plus offset for a struct member.  outd()
 * spells a word signed, so '+' is added only on the non-negative side.
 */
void
emitslotaddr(char reg, int off)
{
	if (reg == R_IY) {
		int v = off + stackdepth;

		out("sp");
		if (v >= 0)
			outc('+');
		outd(v);
	} else {
		out(idxregname(reg));
		if (off >= 0)
			outc('+');
		outd(off);
	}
}



static void
ruleunpack(struct rulep *p, struct rule *r)
{
	unsigned char b0 = p->a, b1 = p->b;
	unsigned char sp = b1 >> 2;

	r->asmtpl = p->asmtpl;
	r->lp = lpdec[b0 & 31];
	r->rop = ropdec[(b0 >> 5) | ((b1 & 3) << 3)];
	r->sfx = sfxdec[sp];
	r->paths = pathdec[sp];
	r->fd = p->fd;
	r->fl = p->fl;
}

/*
 * Try to apply a rule
 */
Expr *
tryrule(struct rulep *rpp, Expr *e)
{
	Expr *n, *src, *num, *lc, *rc;
	char reg;
	int off;
	unsigned char shift, changed;
	unsigned char newop, oldop, rflags, rdest, rpaths;
	struct rule rd;
	struct rule *rp = &rd;

	ruleunpack(rpp, &rd);

	/* Match pattern */
	if (!pmatch(rp, e))
		return 0;
	curidx = 0;

	/* The two decoded halves of the packed flag/dest byte. */
	rflags = RFLAGS(rp);
	rdest = RDEST(rp);
	rpaths = rp->paths;

	/*
	 * Check the register constraint.  A rule names at most one, so
	 * this is a value to compare rather than a set of bits to test.
	 * RF_REG is a three bit field, so the register a rule demands is
	 * a lookup rather than a ladder of seven comparisons - each of
	 * which used to reload src->u.var.reg from memory.  RF_IXIY is
	 * the one that accepts two, and stays written out.
	 */
	if (rflags & RF_REG) {
		unsigned char want = rflags & RF_REG;
		char have;

		src = getpath(e, RP_D(rp));
		if (!src)
			return 0;
		have = src->u.var.reg;
		if (want == RF_IXIY) {
			if (have == R_IY && src->op == INDEX)
				return 0;	/* frame slot, not a pointer */
			if (have != R_IX && have != R_IY &&
			    have != R_IYIDX)
				return 0;
			curidx = (have == R_IY || have == R_IYIDX) ?
			    R_IY : R_IX;
		} else {
			curidx = 0;
			if (have != regwant[want >> 5])
				return 0;
		}
	}

	/* Sign-bit tests are only valid on a signed operand */
	if ((rflags & RF_SIGNL) && (!e->left || !ISSIGNED(e->left->width)))
		return 0;

	/*
	 * Some forms only apply when the result is wanted in DE - a byte
	 * heading for E as the right operand of a binary op, rather than
	 * for A as the left.
	 */
	if ((rflags & RF_TDE) && e->tgt != R_DE)
		return 0;

#ifdef DEBUG
	if (VERBOSE(V_RULES))
		fprintf(stderr, "rewrite: rule %d (op=%d) -> %c\n",
		    (int)(rpp - rules), e->op,
		    (rpaths & REPALT) ? repof((unsigned short)(rpp - rules)) : e->op);
#endif

	oldop = e->op;
	newop = (rpaths & REPALT) ? repof((unsigned short)(rpp - rules)) : e->op;
	changed = 0;

	/* Get replacement children */
	lc = RP_L(rp) ? getpath(e, RP_L(rp)) : 0;
	rc = RP_R(rp) ? getpath(e, RP_R(rp)) : 0;

	/* Handle NEQ -> BANG(EQ) - caller must rewrite result */
	if (rflags & RF_NOTEQ) {
		Expr *eq = mkbinary(EQ, e->width, e->left, e->right);
		eq->dest = e->dest;
		e->op = BANG;
		e->dest = DEST_FLAGS;
		e->left = eq;
		e->right = 0;
		return e;  /* tagged for re-rewrite */
	}

	/* Handle INDEX specially */
	if (newop == INDEX) {
		if (e->op == LOCALVAR) {
			reg = e->u.var.reg ? e->u.var.reg : R_IY;
			off = e->u.var.off;
		} else {
			src = getpath(e, RP_D(rp));
			reg = src ? src->u.var.reg : R_IY;
			if (reg == R_IY && src && src->op == REGVAR)
				reg = R_IYIDX;	/* pointer in IY */
			num = e->right;
			off = num ? (short)num->u.val : 0;
			/* If source is INDEX, combine offsets */
			if (src->op == INDEX)
				off += src->u.var.off;
		}
		/*
		 * Frame slots use SR mode with a 16-bit displacement, but
		 * pointer index modes only carry a 7-bit displacement in
		 * SX; wider member offsets must form the address in HL.
		 */
		if ((reg == R_IX || reg == R_IYIDX) &&
		    (off < -126 || off > 124))
			return 0;
		/*
		 * An INDEX is a place to read through, not a value.  A
		 * comparison against an ADDRESS - "&p->c == g" - wants the
		 * address itself worked out, and answering with (ix+d)
		 * handed the comparison an operand it has no rule for: the
		 * test emitted a marker and then branched on whatever the
		 * preceding load had left in the flags.
		 *
		 * Refusing here falls through to the PLUS(REGVAR,NUMBER)
		 * -> CODE rule below - the same address arithmetic the
		 * far-member case does.  Only a comparison sets NR_ADDR, so
		 * "p->c" keeps ld l,(ix+4): deciding this on e->tgt instead
		 * looked equivalent and was not, because a DEREF passes its
		 * target down to the address underneath it.  Every struct
		 * read in the tree turned into push ix/pop hl/add and the
		 * suite went from one failure to twenty-three.
		 */
		if ((e->nored & NR_ADDR) && oldop == PLUS && e->left &&
		    e->left->op == REGVAR)
			return 0;
		n = mkindex(e->width, reg, off);
		n->tgt = e->tgt;
		n->dest = e->dest;
		freeexpr(e);
		return n;
	}

	/*
	 * INDEX -> CODE, far LOCALVAR -> CODE, and PLUS(REGVAR, NUMBER)
	 * -> CODE: the three ways an address that the (ix+d)/(iy+d)
	 * forms cannot reach is worked out as a value in HL.  They emit
	 * the same two shapes; only where the register and displacement
	 * come from differs.
	 */
	if (newop == CODE &&
	    (oldop == INDEX || oldop == LOCALVAR ||
	     (oldop == PLUS && e->left && e->left->op == REGVAR &&
	      e->right && e->right->op == NUMBER))) {
		if (oldop == INDEX) {
			if (!e->tgt)
				return 0;
			off = e->u.var.off;
			reg = e->u.var.reg ? e->u.var.reg : R_IY;
		} else if (oldop == LOCALVAR) {
			off = e->u.var.off;
			reg = R_IY;
		} else {
			off = (short)e->right->u.val;
			reg = e->left->u.var.reg ? e->left->u.var.reg : R_IX;
			if (reg == R_IY)
				reg = R_IYIDX;
		}
		if (e->tgt == R_DE) {
			/* sibling value lives in HL - preserve it */
			out("\tpush hl\n\tlda hl,(");
			emitslotaddr(reg, off);
			out(")\n\tex de,hl\n\tpop hl\n");
			n = mkcode(e->width, R_DE);
		} else {
			out("\tlda hl,(");
			emitslotaddr(reg, off);
			out(")\n");
			n = mkcode(e->width, R_HL);
		}
		n->dest = e->dest;
		freeexpr(e);
		return n;
	}

	/* Handle NUMBER -> CODE: emit load instruction */
	if (newop == CODE && oldop == NUMBER) {
		long val = e->u.val;
		char w = e->width;
		if (w == 'b' || w == 'B') {
			/* Byte: load into A, or E if target is DE (for RHS of compare) */
			if (e->tgt == R_DE) {
				outf("\tld e,%d\n", (int)val);
				n = mkcode('b', R_E);
			} else {
				outf(p2_lda, (int)val);
				n = mkcode('b', R_A);
			}
		} else if (w == 'l' || w == 'L') {
			/* Long: load into HLDE (DE=low, HL=high) */
			outf("\tld de,%d\n\tld hl,%d\n",
			    (int)(val & 0xffff), (int)((val >> 16) & 0xffff));
			n = mkcode(w, R_HL);
		} else if (e->tgt == R_DE) {
			/* a word constant honours its target too - as the
			 * right operand of a binary op it belongs in DE, and
			 * putting it in HL would land on the left one */
			outf("\tld de,%d\n", (int)val);
			n = mkcode(e->width, R_DE);
		} else {
			outf(p2_ldhl, (int)val);
			n = mkcode(e->width, R_HL);
		}
		n->dest = e->dest;
		freeexpr(e);
		return n;
	}

	/* Handle SYMREF: SYM, SYM+NUMBER, or SYMREF+NUMBER */
	if (newop == SYMREF) {
		char *name;
		short soff;
		unsigned char kind;
		if (e->op == SYM) {
			/* bare SYM -> SYMREF+0 */
			name = e->u.name;
			kind = namekind(e);
			soff = 0;
		} else if (e->left->op == SYMREF) {
			/* SYMREF +/- NUMBER -> combine offsets */
			name = e->left->u.symref.name;
			kind = namekind(e->left);
			soff = e->left->u.symref.off;
			if (e->right) {
				if (e->op == MINUS)
					soff -= (short)e->right->u.val;
				else
					soff += (short)e->right->u.val;
			}
		} else {
			/* SYM + NUMBER */
			name = e->left->u.name;
			kind = namekind(e->left);
			soff = e->right ? (short)e->right->u.val : 0;
		}
		n = mksymref(kind, name, soff);
		freeexpr(e);
		return n;
	}

	/* Reuse node, change op */
	if (newop != oldop)
		changed = 1;
	e->op = newop;
	if (lc != e->left || rc != e->right) {
		changed = 1;
		/* Detach children we're keeping */
		if (lc == e->left) e->left = 0;
		if (lc == e->right) e->right = 0;
		if (rc == e->left) e->left = 0;
		if (rc == e->right) e->right = 0;
		/* Free unused subtrees */
		freeexpr(e->left);
		freeexpr(e->right);
		e->left = lc;
		e->right = rc;
	}

	/* Transform POW2 to shift amount: ispow2 is biased by one */
	if ((rflags & RF_POW2) && e->right->op == NUMBER) {
		shift = ispow2(e->right->u.val);
		if (shift > 0) {
			e->right->u.val = shift - 1;
			changed = 1;
		}
	}

	/* Increment constant by 1 (for GT->GE, LE->LT transforms) */
	if ((rflags & RF_INC1) && e->right->op == NUMBER) {
		e->right->u.val++;
		changed = 1;
	}

	/* Emit assembly and create CODE node if template present */
	if (rp->asmtpl) {
		unsigned char dest;
		emitasm(rp->asmtpl, e);
		/* Use rule's destval, or target register if destval is 0.
		 * R_IX in a rule's destval means the index register the
		 * RF_IXIY constraint just matched, which may be IY. */
		dest = rdest ? rdest : e->tgt;
		if (dest == R_IX && curidx)
			dest = curidx;
		/*
		 * A rule serving a whole family says F_CC and the operator
		 * says which flag.  The subtraction is the same for all
		 * four of the unswapped ones - only which bit is read
		 * differs - and the two swapped ones read the same bits as
		 * their mirrors, since swapping the operands is what makes
		 * "a <= b" into "b >= a".  Signed comparisons land in the
		 * sign flag instead, the overflow having been folded into
		 * it by the template.
		 */
		if (dest == F_CC)
			dest = ccflag(oldop, (rflags & RF_SIGNL) != 0);
		n = mkcode(e->width, dest);
		n->dest = e->dest;
		freeexpr(e);
		return n;
	}

	if (changed)
		e->use = AST_USE_UNKNOWN;
	return changed ? e : 0;
}

/*
 * Check if op is commutative
 */
unsigned char
iscommut(unsigned char op)
{
	switch (op) {
	case PLUS: case STAR: case AND: case OR: case XOR:
	case EQ: case NEQ: case LAND: case LOR:
		return 1;
	}
	return 0;
}

/*
 * Normalize: put constants on right for commutative ops
 * For relational ops, swap operands AND flip operator
 */
void
normalize(Expr *e)
{
	Expr *t;
	if (!e || !e->left || !e->right) return;
	/* Commutative ops: just swap operands */
	if (iscommut(e->op)) {
		if (e->left->op == NUMBER && e->right->op != NUMBER) {
			t = e->left;
			e->left = e->right;
			e->right = t;
		}
		return;
	}
	/* Relational ops: swap operands AND flip operator */
	/* 0 < x becomes x > 0, 0 > x becomes x < 0, etc */
	if (e->left->op == NUMBER && e->right->op != NUMBER) {
		switch (e->op) {
		case LT: e->op = GT; break;
		case GT: e->op = LT; break;
		case LE: e->op = GE; break;
		case GE: e->op = LE; break;
		default: return;
		}
		t = e->left;
		e->left = e->right;
		e->right = t;
	}
}

/*
 * Normalize the whole tree before it is labeled.  step() normalizes
 * each node too, but by the time it runs the children have already
 * been reduced into concrete registers, so an operand swap there
 * leaves the operand sitting in the wrong one.
 */
void
normtree(Expr *e)
{
	if (!e) return;
	normalize(e);
	/*
	 * A byte tested against a byte-range mask is a byte test.  C
	 * promoted the operand and emitOperand said so with a WIDEN or
	 * SEXT, but in flag context the promotion buys nothing: a mask
	 * under 256 zeroes the high byte whatever the extension put
	 * there - zeroes for WIDEN, the sign for SEXT, either way
	 * nothing survives the AND.  Dropping the widening is what lets
	 * the byte rules see the test at all, and one of those rules is
	 * the bit instruction.  "flags & TF_X" is the most repeated
	 * expression in both compilers, and every one of them was
	 * eleven instructions of word arithmetic.
	 */
	if (e->op == AND && e->dest == DEST_FLAGS &&
	    e->right->op == NUMBER &&
	    (e->right->u.val & ~0xffL) == 0 &&
	    e->left && (e->left->op == WIDEN || e->left->op == SEXT) &&
	    e->left->left && ISBYTE(e->left->left->width)) {
		Expr *w = e->left;

		e->left = w->left;
		w->left = 0;
		freeexpr(w);
		e->width = e->left->width;
		e->right->width = e->left->width;
	}
	/*
	 * What an assignment stores is wanted as a value whatever is done
	 * with the assignment itself, and "i = k = 5" needs the inner one
	 * to know it: a store rule that writes straight to memory leaves
	 * nothing for the outer assignment to copy, and only the value
	 * context tells it to pay for a register.
	 */
	/*
	 * What a child is wanted for, decided by what the parent is.
	 *
	 * This was five standalone tests walking the same handful of
	 * operators, the last of them naming everything the other four
	 * did not - so an operator was compared against as many as nine
	 * constants to be told that what it operates on is a value.  One
	 * dispatch says it.  A node's destination starts as DEST_NONE and
	 * only a statement root is ever told otherwise, so an operand
	 * nobody had spoken for read as discarded, and a rule asking for
	 * statement context with :S would match it: "uc++ != 5" took the
	 * statement form of the step, which increments the byte in memory
	 * and leaves HL holding its address, then compared the address
	 * against five.
	 */
	switch (e->op) {
	/*
	 * An assignment's right side is the value.  Its left is a place,
	 * unless the place has to be worked out - an address is a value
	 * too: "*p++ = 7" wants the pointer from before the step.  Read
	 * as discarded, the step took the form that does not bother
	 * producing one, and the store went through the pointer after the
	 * step instead of before.
	 */
	case ASSIGN:
		if (e->right->dest == DEST_NONE)
			e->right->dest = DEST_VALUE;
		if (e->left && !islocdesc(e->left) &&
		    e->left->dest == DEST_NONE)
			e->left->dest = DEST_VALUE;
		break;
	/*
	 * A conversion is transparent: what it converts is wanted exactly
	 * as much as the conversion is.  Without this the destination
	 * stopped at the widening and everything under it read as
	 * discarded - so "r = g++" took the form of the step that throws
	 * its value away, and then widened the address it had left in HL.
	 *
	 * Where the conversion itself is wanted for nothing, the child is
	 * still a value: it used to reach that by falling through to the
	 * general arm below, which is the step this arm now does at once.
	 */
	case SEXT:
	case WIDEN:
		if (e->left->dest == DEST_NONE)
			e->left->dest = e->dest == DEST_NONE ?
			    DEST_VALUE : e->dest;
		break;
	/*
	 * A comma's left really is discarded - that is what it is for -
	 * but its right is the value, and is wanted exactly as much as
	 * the comma itself.
	 */
	case COMMA:
		if (e->right->dest == DEST_NONE)
			e->right->dest = e->dest;
		break;
	/* a step is an assignment wearing an operator's clothes */
	case PREINC:
	case POSTINC:
	case PREDEC:
	case POSTDEC:
		break;
	/* everything else operates on values, the compound assignments
	 * excepted for the same reason as the steps */
	default:
		if (baseop(e->op))
			break;
		if (e->left && e->left->dest == DEST_NONE)
			e->left->dest = DEST_VALUE;
		if (e->right && e->right->dest == DEST_NONE)
			e->right->dest = DEST_VALUE;
		break;
	}
	normtree(e->left);
	normtree(e->right);
}

/*
 * Flip flag code: Z<->NZ, C<->NC
 */
unsigned char
flipflag(unsigned char f)
{
	return (f >= F_Z && f <= F_P) ? (f ^ 1) : f;
}

unsigned char
isflag(unsigned char r)
{
	return r >= F_Z && r <= F_P;
}

/*
 * Turn a condition into the number 0 or 1 in A, for when a comparison
 * was wanted as a value rather than as a branch.
 *
 * Carry is nearly free: ld a,0 leaves the flags alone, so adc a,a adds
 * the carry into a cleared A - three bytes, and one more for a ccf to
 * take the inverse.  The others need a branch over an inc, and jr can
 * only test NZ/Z/NC/C, so sign has to go through jp.
 */
void
matflag(unsigned char r)
{
	switch (r) {
	case F_C:
		out("\tld a,0\n\tadc a,a\n");
		return;
	case F_NC:
		out("\tccf\n\tld a,0\n\tadc a,a\n");
		return;
	/* jr is 2 bytes, so $+3 clears the inc; jp is 3, so $+4 does */
	case F_Z:
		out("\tld a,0\n\tjr nz,$+3\n\tinc a\n");
		return;
	case F_NZ:
		out("\tld a,0\n\tjr z,$+3\n\tinc a\n");
		return;
	case F_M:
		out("\tld a,0\n\tjp p,$+4\n\tinc a\n");
		return;
	case F_P:
		out("\tld a,0\n\tjp m,$+4\n\tinc a\n");
		return;
	}
}

/*
 * The index lives in ruleidx.c, which mkruleidx writes from the table
 * at build time - see the note at the head of that program.  It was
 * built here at startup once; a generated one cannot disagree with
 * the table and cannot be filed wrong, because the same pass that
 * writes it refuses a table whose runs are broken.
 */

/*
 * Apply one rewrite step to node (not children)
 * Returns new node if changed, 0 if no change
 */
Expr *
step(Expr *e)
{
	struct rulep *rp;
	Expr *n;
	unsigned short first;
	unsigned char slot, cnt;

	if (!e) return 0;

	normalize(e);

	/* BANG(CODE) in flag context: flip the flag */
	if (e->op == BANG && e->dest == DEST_FLAGS &&
	    e->left->op == CODE) {
		n = e->left;
		n->u.var.reg = flipflag(n->u.var.reg);
		n->dest = e->dest;
		e->left = 0;
		freeexpr(e);
		return n;
	}

	/*
	 * EQ(x, 0) in flag context: testing x is cheaper than comparing
	 * against zero, but the test is true when x is nonzero, so this
	 * is !x - the BANG below flips the flag once x has been reduced.
	 */
	if (e->op == EQ && e->dest == DEST_FLAGS &&
	    e->right->op == NUMBER && e->right->u.val == 0) {
		n = e->left;
		n->dest = DEST_FLAGS;
		e->left = 0;
		freeexpr(e);
		n = mkunary(BANG, 'b', n);
		n->dest = DEST_FLAGS;
		return n;
	}

	/*
	 * Shift by a count only known at runtime.  The Z80 has no
	 * variable shift, so it loops - add hl,hl shifts left by one,
	 * srl/sra h with rr l shifts right, arithmetic or logical
	 * depending on the sign of the value.
	 *
	 * The count arrives in A already, or in E as a byte, or in DE as
	 * a word of which only the low byte can matter; E is the low half
	 * of DE, so the last two are the same load.  The zero guard is
	 * not optional: C defines "x << 0" as x, and the loop body would
	 * otherwise run once.
	 */
	if ((e->op == LSHIFT || e->op == RSHIFT) &&
	    e->left && (e->left->op == INHL || e->left->op == INBC ||
	     (e->left->op == NUMBER && !ISBYTE(e->width))) &&
	    e->right &&
	    (e->right->op == INA || e->right->op == INE ||
	     e->right->op == INDE)) {
		/*
		 * The value shifts in HL, so a register variable comes over
		 * first - the same move the constant-count rules make with
		 * T_BC_HL.  Without it "v <<= n" on a variable the allocator
		 * had put in BC matched nothing here and had no rule either,
		 * and emitted nothing at all.
		 *
		 * A constant left never reduces - it stays a NUMBER for the
		 * ",N)" rules - so "1 << i" reached this point with nothing
		 * in HL and matched nothing, silently.  ispow2 in this very
		 * file is built from that shape, so the self-hosted c1
		 * answered "not a power of two" to everything and multiplied
		 * by 2 with a helper call.
		 */
		if (e->left->op == INBC)
			out(p2_ldlc);
		else if (e->left->op == NUMBER)
			outf(p2_ldhl, (int)e->left->u.val);
		if (e->right->op != INA)
			out(p2_ldae);
		/*
		 * $ is the address of the instruction it appears in, so the
		 * displacements below are counted from each jr itself:
		 *
		 *   J+0  jr z    2   skip the loop entirely
		 *   J+2  body    1 for add hl,hl, 4 for the CB-prefixed pair
		 *   J+3  dec a   1
		 *   J+4  jr nz   2   back to the body at J+2
		 *   J+6  ...
		 *
		 * Recount both if the body ever changes size.
		 */
		out(p2_ora);
		if (e->op == LSHIFT)
			out("\tjr z,$+6\n\tadd hl,hl\n");
		else if (ISSIGNED(e->width))
			out("\tjr z,$+9\n\tsra h\n\trr l\n");
		else
			out("\tjr z,$+9\n\tsrl h\n\trr l\n");
		out("\tdec a\n");
		out(e->op == LSHIFT ? "\tjr nz,$-2\n" : "\tjr nz,$-5\n");

		return donehl(e, INHL);
	}

	/* CALL is handled up in rewrite1() - args must be pushed one at a
	 * time, before the children are batch-rewritten. */

	/* Long unary operations */
	if ((e->width == 'l' || e->width == 'L') && e->left) {
		/* Long complement: ~HL':HL */
		if (e->op == NOT && e->left->op == INHL) {
			out("\tcall qcom\n");
			return donehl(e, CODE);
		}
		/*
		 * Long negation.  Twelve bytes inline against three for a
		 * call, so it is a call now: qneg is in the divide, which
		 * needs it anyway to put the sign back on a quotient.
		 */
		if (e->op == NEG && e->left->op == INHL) {
			out("\tcall qneg\n");
			return donehl(e, CODE);
		}
		/*
		 * Long shift by a count worked out at runtime.  The three
		 * forms - left, right signed, right unsigned - ask the same
		 * question of the tree and differ only in which helper they
		 * call.  The enclosing test has already established that the
		 * width is long, so 'l' against 'L' is the sign.  The count
		 * arrives in A, which is where the helpers want it - they
		 * count in B', so there is no ld b,a and no BC to protect.
		 */
		if ((e->op == LSHIFT || e->op == RSHIFT) &&
		    e->left->op == INHL && e->right->op == INA) {
			out(e->op == LSHIFT ? "\tcall qshl\n" :
			    e->width == 'l' ? "\tcall qsar\n" : "\tcall qshr\n");
			return donehl(e, CODE);
		}
	}

	/* CODE -> INHL/INDE/INBC/INA/INE: convert to typed register nodes */
	if (e->op == CODE) {
		unsigned char reg = e->u.var.reg;
		if (reg == R_HL) e->op = INHL;
		else if (reg == R_DE) e->op = INDE;
		else if (reg == R_BC) e->op = INBC;
		else if (reg == R_A) e->op = INA;
		else if (reg == R_E) e->op = INE;
		/*
		 * IX has no IN- node: the register is a variable's home,
		 * so the node that says "the value is in IX" is a REGVAR
		 * naming it - the same node valtohl and islocdesc already
		 * understand.  Without this a result left in IX stayed a
		 * bare CODE, which no operand pattern matches: the walk in
		 * malloc's coalesce loop
		 *
		 *	while (!testbusy(*(q = p->ptr)))
		 *
		 * reduced the assignment, then found no rule for (that + 2)
		 * and emitted neither the flag byte load nor the AND.  The
		 * jp nz below it tested whatever flags happened to be set,
		 * so the busy test never re-evaluated and the loop spun.
		 */
		else if (reg == R_IX || reg == R_IY) {
			e->op = REGVAR;
			e->u.var.off = 0;
		}
		else if (isflag(reg) && e->dest != DEST_FLAGS) {
			/* the condition was wanted as a number, not a jump */
			matflag(reg);
			e->op = INA;
			e->width = 'B';
			e->u.var.reg = R_A;
		}
		else goto no_regconv;
		return e;
	}
no_regconv:

	/*
	 * The table is sorted by root op and every rule is rooted at a
	 * real opcode, so the rules that can match this node are one
	 * run of it, and ruleidx says where that run starts.  What used
	 * to be a walk of all 760 rules asking each whether it was the
	 * right kind is now a subscript and a run of the ones that are:
	 * 11,996,703 rule examinations over nm.c became 454,914.
	 *
	 * Most of that is nodes with no rules at all - better than half
	 * of what arrives here is an already-reduced form like CODE or
	 * INBC, and each of those used to walk the whole table to learn
	 * there was nothing for it.  Now it is one failed subscript.
	 */
	if (e->op < OPMAP_LO)
		slot = ruleord_lo[e->op];
	else if (e->op >= OPMAP_BASE &&
	    e->op < OPMAP_BASE + OPMAP_HI)
		slot = ruleord_hi[e->op - OPMAP_BASE];
	else
		return 0;
	if (!slot)
		return 0;
	first = rulestart[slot - 1];
	cnt = rulecount[slot - 1];

	for (rp = &rules[first]; cnt; cnt--, rp++) {
		n = tryrule(rp, e);
		if (n) {
#ifdef DEBUG
			rulehit(rp - rules);
#endif
			return n;
		}
	}
	return 0;  /* no change */
}

/*
 * Rewrite node: depth-first, fixed-point at each level
 * ARGNODE handled specially: right chain processed after push
 */
/*
 * Does this node name a location outright, rather than work out an
 * address that a store then has to go through?
 */
