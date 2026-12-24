/*
 * Z80 instruction encoding
 * extracted from asm.c
 */
#ifdef linux
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#else
#include <stdio.h>
#endif

#include "asm.h"

/* instruction type codes */
#define IBASIC      1
#define IBASIC_EXT  2
#define IARITH      3
#define IINCR       4
#define IBITSH      5
#define ISTACK      6
#define IRET        7
#define IJMP        8
#define IJRL        9
#define ICALL       10
#define IRST        11
#define IIN         12
#define IOUT        13
#define IEXCH       14
#define IINTMODE    15
#define ILOAD       16
#define IEND        0

/* arithmetic sub-types */
#define ADD     0
#define UNARY   1
#define CARRY   2

struct instruct {
	unsigned char type;
	unsigned char opcode;
	char m0, m1, m2, m3;
};

struct instruct isr_table[] = {
	{ (IBASIC | (3 << 5)), 0x00, 'n', 'o', 'p', 0 },
	{ (IBASIC | (4 << 5)), 0x07, 'r', 'l', 'c', 'a' },
	{ (IBASIC | (4 << 5)), 0x0F, 'r', 'r', 'c', 'a' },
	{ (IBASIC | (3 << 5)), 0x17, 'r', 'l', 'a', 0 },
	{ (IBASIC | (3 << 5)), 0x1F, 'r', 'r', 'a', 0 },
	{ (IBASIC | (3 << 5)), 0x27, 'd', 'a', 'a', 0 },
	{ (IBASIC | (3 << 5)), 0x2F, 'c', 'p', 'l', 0 },
	{ (IBASIC | (3 << 5)), 0x37, 's', 'c', 'f', 0 },
	{ (IBASIC | (3 << 5)), 0x3F, 'c', 'c', 'f', 0 },
	{ (IBASIC | (4 << 5)), 0x76, 'h', 'a', 'l', 't' },
	{ (IBASIC | (3 << 5)), 0xD9, 'e', 'x', 'x', 0 },
	{ (IBASIC | (2 << 5)), 0xF3, 'd', 'i', 0, 0 },
	{ (IBASIC | (2 << 5)), 0xFB, 'e', 'i', 0, 0 },
	{ (IBASIC_EXT | (3 << 5)), 0x44, 'n', 'e', 'g', 0 },
	{ (IBASIC_EXT | (4 << 5)), 0x44, 'r', 'e', 't', 'n' },
	{ (IBASIC_EXT | (4 << 5)), 0x4D, 'r', 'e', 't', 'i' },
	{ (IBASIC_EXT | (3 << 5)), 0x67, 'r', 'r', 'd', 0 },
	{ (IBASIC_EXT | (3 << 5)), 0x6F, 'r', 'l', 'd', 0 },
	{ (IBASIC_EXT | (3 << 5)), 0xA0, 'l', 'd', 'i', 0 },
	{ (IBASIC_EXT | (3 << 5)), 0xA1, 'c', 'p', 'i', 0 },
	{ (IBASIC_EXT | (3 << 5)), 0xA2, 'i', 'n', 'i', 0 },
	{ (IBASIC_EXT | (4 << 5)), 0xA3, 'o', 'u', 't', 'i' },
	{ (IBASIC_EXT | (3 << 5)), 0xA8, 'l', 'd', 'd', 0 },
	{ (IBASIC_EXT | (3 << 5)), 0xA9, 'c', 'p', 'd', 0 },
	{ (IBASIC_EXT | (3 << 5)), 0xAA, 'i', 'n', 'd', 0 },
	{ (IBASIC_EXT | (4 << 5)), 0xAB, 'o', 'u', 't', 'd' },
	{ (IBASIC_EXT | (4 << 5)), 0xB0, 'l', 'd', 'i', 'r' },
	{ (IBASIC_EXT | (4 << 5)), 0xB1, 'c', 'p', 'i', 'r' },
	{ (IBASIC_EXT | (4 << 5)), 0xB2, 'i', 'n', 'i', 'r' },
	{ (IBASIC_EXT | (4 << 5)), 0xB3, 'o', 't', 'i', 'r' },
	{ (IBASIC_EXT | (4 << 5)), 0xB8, 'l', 'd', 'd', 'r' },
	{ (IBASIC_EXT | (4 << 5)), 0xB9, 'c', 'p', 'd', 'r' },
	{ (IBASIC_EXT | (4 << 5)), 0xBA, 'i', 'n', 'd', 'r' },
	{ (IBASIC_EXT | (4 << 5)), 0xBB, 'o', 't', 'd', 'r' },
	{ (IARITH | (3 << 5)), 0x80, 'a', 'd', 'd', 0 },
	{ (IARITH | (3 << 5)), 0x88, 'a', 'd', 'c', 0 },
	{ (IARITH | (3 << 5)), 0x90, 's', 'u', 'b', 0 },
	{ (IARITH | (3 << 5)), 0x98, 's', 'b', 'c', 0 },
	{ (IARITH | (3 << 5)), 0xA0, 'a', 'n', 'd', 0 },
	{ (IARITH | (3 << 5)), 0xA8, 'x', 'o', 'r', 0 },
	{ (IARITH | (2 << 5)), 0xB0, 'o', 'r', 0, 0 },
	{ (IARITH | (2 << 5)), 0xB8, 'c', 'p', 0, 0 },
	{ (IINCR | (3 << 5)), 0x04, 'i', 'n', 'c', 0 },
	{ (IINCR | (3 << 5)), 0x05, 'd', 'e', 'c', 0 },
	{ (IBITSH | (3 << 5)), 0x00, 'r', 'l', 'c', 0 },
	{ (IBITSH | (3 << 5)), 0x08, 'r', 'r', 'c', 0 },
	{ (IBITSH | (2 << 5)), 0x10, 'r', 'l', 0, 0 },
	{ (IBITSH | (2 << 5)), 0x18, 'r', 'r', 0, 0 },
	{ (IBITSH | (3 << 5)), 0x20, 's', 'l', 'a', 0 },
	{ (IBITSH | (3 << 5)), 0x28, 's', 'r', 'a', 0 },
	{ (IBITSH | (3 << 5)), 0x30, 's', 'l', 'l', 0 },
	{ (IBITSH | (3 << 5)), 0x38, 's', 'r', 'l', 0 },
	{ (IBITSH | (3 << 5)), 0x40, 'b', 'i', 't', 0 },
	{ (IBITSH | (3 << 5)), 0x80, 'r', 'e', 's', 0 },
	{ (IBITSH | (3 << 5)), 0xC0, 's', 'e', 't', 0 },
	{ (ISTACK | (3 << 5)), 0xC1, 'p', 'o', 'p', 0 },
	{ (ISTACK | (4 << 5)), 0xC5, 'p', 'u', 's', 'h' },
	{ (IRET | (3 << 5)), 0xC0, 'r', 'e', 't', 0 },
	{ (IJMP | (2 << 5)), 0xC2, 'j', 'p', 0, 0 },
	{ (IJRL | (2 << 5)), 0x18, 'j', 'r', 0, 0 },
	{ (IJRL | (4 << 5)), 0x10, 'd', 'j', 'n', 'z' },
	{ (ICALL | (4 << 5)), 0xC4, 'c', 'a', 'l', 'l' },
	{ (IRST | (3 << 5)), 0xC7, 'r', 's', 't', 0 },
	{ (IIN | (2 << 5)), 0xDB, 'i', 'n', 0, 0 },
	{ (IOUT | (3 << 5)), 0xD3, 'o', 'u', 't', 0 },
	{ (IEXCH | (2 << 5)), 0xE3, 'e', 'x', 0, 0 },
	{ (IINTMODE | (2 << 5)), 0x46, 'i', 'm', 0, 0 },
	{ (ILOAD | (2 << 5)), 0x00, 'l', 'd', 0, 0 },
	{ IEND, 0, 0, 0, 0, 0 }
};

/* Token definitions needed */
#define T_BIAS  0x80

#define T_B     (T_BIAS + 0)
#define T_C     (T_BIAS + 1)
#define T_D     (T_BIAS + 2)
#define T_E     (T_BIAS + 3)
#define T_H     (T_BIAS + 4)
#define T_L     (T_BIAS + 5)
#define T_HL_I  (T_BIAS + 6)
#define T_A     (T_BIAS + 7)

#define T_BC    (T_BIAS + 8)
#define T_DE    (T_BIAS + 9)
#define T_HL    (T_BIAS + 10)
#define T_SP    (T_BIAS + 11)
#define T_AF    (T_BIAS + 12)
#define T_IX    (T_BIAS + 13)
#define T_IY    (T_BIAS + 14)

#define T_NZ    (T_BIAS + 15)
#define T_Z     (T_BIAS + 16)
#define T_NC    (T_BIAS + 17)
#define T_CR    (T_BIAS + 18)
#define T_PO    (T_BIAS + 19)
#define T_PE    (T_BIAS + 20)
#define T_P     (T_BIAS + 21)
#define T_M     (T_BIAS + 22)

#define T_IXH   (T_BIAS + 23)
#define T_IXL   (T_BIAS + 24)
#define T_IX_D  (T_BIAS + 25)
#define T_IYH   (T_BIAS + 26)
#define T_IYL   (T_BIAS + 27)
#define T_IY_D  (T_BIAS + 28)

#define T_PLAIN (T_BIAS + 29)
#define T_INDIR (T_BIAS + 30)

#define T_SP_I  (T_BIAS + 31)
#define T_BC_I  (T_BIAS + 32)
#define T_DE_I  (T_BIAS + 33)
#define T_IX_I  (T_BIAS + 34)
#define T_IY_I  (T_BIAS + 35)

#define T_I     (T_BIAS + 40)
#define T_R     (T_BIAS + 41)

/* External functions from asm.c */
extern void need(unsigned char);
extern unsigned char operand(struct expval *);
extern void emitbyte(unsigned char);
extern void emit_exp(unsigned short, struct expval *);
extern void emit_imm(struct expval *);
extern unsigned char tok2reg(unsigned char);
extern char match(char *, char *);
extern void gripe(char *);
extern void gripe2(char *, char *);
extern unsigned short cur_address;
extern char pass;
extern char no_relax;
extern void add_jump(unsigned short, struct symbol *, unsigned short, unsigned char);
extern int is_relaxed(void);   /* the jump add_jump has just counted */
extern unsigned char skipwhite(void);

#define T_NUM   (T_BIAS + 43)
#define T_C_I   (T_BIAS + 36)

/*
 * store indirect
 * load indirect
 */
int
do_stax(vp)
struct expval *vp;
{
	unsigned char arg;
	struct expval value;

	need(',');
	arg = operand(&value);

	switch (arg) {
	case T_HL:					/* ld (nn), hl */
		emitbyte(0x22);
		break;

	case T_A:					/* ld (nn), a */
		emitbyte(0x32);
		break;

	case T_IX:					/* ld (nn), ix */
	case T_IY:					/* ld (nn), iy */
		emitbyte(arg == T_IX ? 0xDD : 0xFD);
		emitbyte(0x22);
		break;

	case T_BC:					/* ld (nn), bc */
	case T_DE:					/* ld (nn), de */
	case T_SP:					/* ld (nn), sp */
		emitbyte(0xED);
		emitbyte(0x43 + ((arg - T_BC) << 4));
		break;

	default:
		return 1;
	}
	emit_exp(2, vp);
	return 0;
}

/*
 * 16 bit load
 */
int
do_16i(reg)
unsigned char reg;
{
	unsigned char arg;
	struct expval value;

	/*
	 * correct for ix,iy into hl
	 */
	if (reg == T_IX || reg == T_IY) {
		emitbyte(reg == T_IX ? 0xDD : 0xFD);
		reg = T_HL;
	}

	/*
	 * grab a direct or deferred word
	 */
	need(',');
	arg = operand(&value);

	if (arg == T_PLAIN) {
		/*
		 * ld bc|de|hl|sp, nn
		 */
		emitbyte(0x01 + ((reg - T_BC) << 4));
		emit_exp(2, &value);
	} else if (arg == T_INDIR) {
		if (reg == T_HL) {
			emitbyte(0x2A);
		} else {
			/*
			 * ld bc|de|sp, (nn)
			 */
			emitbyte(0xED);
			emitbyte(0x4B + ((reg - T_BC) << 4));
		}
		emit_exp(2, &value);
	} else if (reg == T_SP) {
		/*
		 * ld sp,hl|ix|iy specials
		 */
		if (arg == T_IX || arg == T_IY) {
			emitbyte(arg == T_IX ? 0xDD : 0xFD);
			emitbyte(0xF9);
		} else if (arg == T_HL)
			emitbyte(0xF9);
		else
			return 1;
	} else
		return 1;
	return 0;
}

/*
 * if there is a passed in expval, it's a displacement for the first arg
 * cases:
 * ld a|b|c|d|e|h|l|(hl)|(ix+d)|(iy+d), a|b|c|d|e|h|l|(hl)|(ix+d)|(iy+d)
 * ld a,(bc)|(de)|(nnnn)|i|r
 */
int
do_ldr8(arg, disp)
unsigned char arg;
struct expval *disp;
{
	unsigned char reg;
    struct expval value;
	struct expval *disp_ptr;
	unsigned char arg_reg, reg_reg;
    value.sym = 0;
    disp->sym = 0;

	disp_ptr = 0;

	if (arg == T_IX_D || arg == T_IY_D) {
        disp_ptr = disp;
	}
	need(',');

	reg = operand(&value);
	arg_reg = tok2reg(arg);
	reg_reg = tok2reg(reg);

	if (arg >= T_IXH && arg <= T_IY_D) {
		if (arg <= T_IX_D) {
			emitbyte(0xDD);
            /* lose on ld ix*, iy* or ld ix[hl], (ix+d) */
            if (reg >= T_IYH && reg <= T_IY_D)
                return 1;
            if (arg != T_IX_D && reg == T_IX_D)
                return 1;
		} else {
			emitbyte(0xFD);
            /* lose on ld iy*, ix* or ld iy[hl], (iy+d) */
            if (reg >= T_IXH && reg <= T_IX_D)
                return 1;
            if (arg != T_IY_D && reg == T_IY_D)
                return 1;
		}
	} else if (reg >= T_IXH && reg <= T_IY_D) {
		if (arg == T_HL_I)
			return 1;

		if (reg <= T_IX_D) {
			emitbyte(0xDD);
		} else {
			emitbyte(0xFD);
		}
		if (reg == T_IX_D || reg == T_IY_D) {
            disp_ptr = &value;
		} else if (arg_reg == 4 || arg_reg == 5)
            /* lose on ld [hl], ix[hl] */
			return 1;
	}

	/*
	 * no (hl),(hl)
	 */
	if (arg == T_HL_I && reg == T_HL_I)
		return 1;

	if (arg_reg <= 7 && reg_reg <= 7) {
		/* reg8->reg8 */
		emitbyte(0x40 + (arg_reg << 3) + reg_reg);
		if (disp_ptr)
			emit_imm(disp_ptr);
	} else if (arg_reg <= 7 && (reg == T_PLAIN)) {
		/* ld reg8, n */
		emitbyte(0x06 + (arg_reg << 3));
		if (disp_ptr)
			emit_imm(disp_ptr);
		emit_imm(&value);
	} else if (arg == T_A) {
		/*
		 * special a loads
		 */
		switch (reg) {
		case T_BC_I:
			emitbyte(0x0A);
			break;

		case T_DE_I:
			emitbyte(0x1A);
			break;

		case T_INDIR:
			emitbyte(0x3A);
			emit_exp(2, &value);
			break;

		case T_I:
			emitbyte(0xED);
			emitbyte(0x57);
			break;

		case T_R:
			emitbyte(0xED);
			emitbyte(0x5F);
			break;

		default:
			return 1;
		}
	} else
		return 1;
	return 0;
}

static char
do_basic(isr)
struct instruct *isr;
{
	emitbyte(isr->opcode);
	return 0;
}

static char
do_basic_ext(isr)
struct instruct *isr;
{
	emitbyte(0xED);
	emitbyte(isr->opcode);
	return 0;
}

static char
do_arith(isr)
struct instruct *isr;
{
	unsigned char prim = 0, arg, reg;
	struct expval value;

	arg = operand(&value);

	if (isr->opcode == 0x88 || isr->opcode == 0x98) {
		if (arg == T_HL) {
			prim = 1;
		} else if (arg != T_A)
			return 1;

		need(',');
		arg = operand(&value);
	} else if (isr->opcode == 0x80) {
		if (arg == T_HL) {
			prim = 2;
		} else if (arg == T_IX || arg == T_IY) {
			prim = 3;
			reg = arg;
		} else if (arg != T_A)
			return 1;

		need(',');
		arg = operand(&value);

		if (prim == 3 && arg == T_HL)
			return 1;

		if (prim == 3 && arg == reg)
			arg = T_HL;
	} else if (skipwhite() == ',') {
		/*
		 * sub, and, xor, or and cp take one operand - the
		 * accumulator is implicit in Z80 syntax.  "cp a,32" is
		 * the 8080-ish spelling and is not accepted, but it used
		 * to be read as "cp a" with the 32 dropped in silence,
		 * which assembles cleanly and compares the accumulator
		 * with itself.  Two of those were sitting in this tree:
		 * one made every character look like a space to the CP/M
		 * argv parser, the other took the bound off perror's
		 * error-table lookup.  Say so instead.
		 */
		return 1;
	}

	if (prim == 0) {
		if (arg <= T_A) {
			emitbyte(isr->opcode + (arg - T_B));
		} else if (arg >= T_IXH && arg <= T_IY_D) {
			if (arg <= T_IX_D) {
				emitbyte(0xDD);
				arg = arg - T_IXH + 4;
			} else {
				emitbyte(0xFD);
				arg = arg - T_IYH + 4;
			}
			emitbyte(isr->opcode + arg);
			if (arg == 6)
				emitbyte(value.num.b);
		} else if (arg == T_PLAIN) {
			emitbyte(isr->opcode + 0x46);
			emitbyte(value.num.b);
		} else
			return 1;
	} else if (prim == 1) {
		if (arg < T_BC || arg > T_SP)
			return 1;
		emitbyte(0xED);
		emitbyte((0x42 + (isr->opcode == 0x88 ? 8 : 0)) +
				 ((arg - 8) << 4));
	} else {
		if (prim == 3) {
			if (arg == T_HL)
				arg = reg;
			if (arg == reg)
				arg = T_HL;
			emitbyte(reg == T_IX ? 0xDD : 0xFD);
		}
		if (arg < T_BC || arg > T_SP)
			return 1;
		emitbyte(0x09 + ((arg - 8) << 4));
	}
	return 0;
}

static char
do_incr(isr)
struct instruct *isr;
{
	unsigned char arg;
	struct expval value;

	unsigned char base;

	arg = operand(&value);
	base = isr->opcode == 0x04 ? 0x03 : 0x0B;

	if (arg <= T_A) {
		emitbyte(isr->opcode + ((arg) << 3));
	} else if (arg <= T_SP) {
		emitbyte(base + ((arg - T_BC) << 4));
	} else if (arg == T_IX || arg == T_IY) {
		emitbyte(arg == T_IX ? 0xDD : 0xFD);
		emitbyte(base + 0x20);
	} else if (arg >= T_IXH && arg <= T_IY_D) {
		if (arg <= T_IX_D) {
			emitbyte(0xDD);
			arg = arg - T_IXH + 4;
		} else {
			emitbyte(0xFD);
			arg = arg - T_IYH + 4;
		}
		emitbyte(isr->opcode + (arg << 3));
		if (arg == 6)
			emitbyte(value.num.b);
	} else
		return 1;
	return 0;
}

static char
do_bitsh(isr)
struct instruct *isr;
{
	unsigned char arg, reg;
	struct expval value;

	arg = operand(&value);

	reg = 0;
	if (isr->opcode >= 0x40) {
		if (arg != T_PLAIN || value.sym)
			return 1;

		if (value.num.b > 7)
			return 1;

		reg = value.num.b;

		need(',');
		arg = operand(&value);
	}

	if (arg == T_IX_D || arg == T_IY_D) {
		emitbyte(arg == T_IX_D ? 0xDD : 0xFD);
		emitbyte(0xCB);

		emitbyte(value.num.b);

		arg = T_HL_I;
		if (peekchar() == ',') {
			need(',');
			arg = operand(&value);

			if (arg == 6)
				arg = 8;
		}
	} else
		emitbyte(0xCB);

	/* Convert register token to register code (0-7) */
	if (arg >= T_B && arg <= T_A)
		arg -= T_B;
	else if (arg == T_HL_I)
		arg = 6;
	else if (arg > 7)
		return 1;

	emitbyte(isr->opcode + arg + (reg << 3));
	return 0;
}

static char
do_stack(isr)
struct instruct *isr;
{
	unsigned char arg;
	struct expval value;

	arg = operand(&value);
	if (arg == T_AF)
		arg = T_SP;

	if (arg >= T_BC && arg <= T_SP) {
		emitbyte(isr->opcode + ((arg - T_BC) << 4));
	} else if (arg == T_IX || arg == T_IY) {
		emitbyte(arg == T_IX ? 0xDD : 0xFD);
		emitbyte(isr->opcode + 0x20);
	} else
		return 1;
	return 0;
}

static char
do_ret(isr)
struct instruct *isr;
{
	unsigned char arg;
	struct expval value;

	arg = operand(&value);

	if (arg == T_C) arg = T_CR;  /* 'c' means carry, not register C */
	if (arg >= T_NZ && arg <= T_M) {
		emitbyte(isr->opcode + ((arg - T_NZ) << 3));
	} else if (arg == 255) {
		emitbyte(0xC9);
	} else
		return 1;
	return 0;
}

static int
reloff(vp)
struct expval *vp;
{
	int target;

	if (vp->sym)
		target = vp->sym->value + vp->num.w;
	else
		target = vp->num.w;
	return target - (cur_address + 1);
}

static char
do_jmp(isr)
struct instruct *isr;
{
	unsigned char arg, cond;
	struct expval value;
	unsigned short addr;

	arg = operand(&value);

	if (arg == T_C) arg = T_CR;
	cond = 0;
	if (arg >= T_NZ && arg <= T_M) {
		cond = arg;
		need(',');
		arg = operand(&value);
	}
	if (cond || arg == T_NUM || arg == T_PLAIN) {
		/* record jump for relaxation */
		addr = cur_address;
		add_jump(addr, value.sym, value.num.w, cond);

		/* check if relaxed to jr */
		if (is_relaxed()) {
			/* emit jr cc, offset */
			/* jr nz=20, z=28, nc=30, c=38; unconditional 18 */
			if (cond)
				emitbyte(0x20 + ((cond - T_NZ) << 3));
			else
				emitbyte(0x18);
			/* calculate relative offset */
			emitbyte(reloff(&value) & 0xff);
		} else {
			if (cond)
				emitbyte(isr->opcode + ((cond - T_NZ) << 3));
			else
				emitbyte(isr->opcode + 1);
			emit_exp(2, &value);
		}
	} else if (arg == T_HL_I) {
		emitbyte(0xE9);
	} else if (arg == T_IX_I || arg == T_IY_I) {
		emitbyte(arg == T_IX_I ? 0xDD : 0xFD);
		emitbyte(0xE9);
	} else
		return 1;
	return 0;
}

static char
do_jrl(isr)
struct instruct *isr;
{
	unsigned char arg, reg;
	struct expval value;
	int dist;

	arg = operand(&value);

	reg = 0;
	if (isr->opcode == 0x18) {
		if (arg == T_C) arg = T_CR;  /* 'c' means carry, not register C */
		if (arg >= T_NZ && arg <= T_CR) {
			/* conditional jr: base opcode 0x20 + (cond * 8) */
			reg = 0x08 + ((arg - T_NZ) << 3);
			need(',');
			arg = operand(&value);
		} else if (arg != T_NUM && arg != T_PLAIN)
			return 1;
	}

	if (arg != T_PLAIN)
		return 1;

	emitbyte(isr->opcode + reg);
	/* compute PC-relative offset: target - (PC after 2-byte jr) */
	dist = reloff(&value);
	if (pass == 1 && (dist < -128 || dist > 127))
		gripe("relative jump out of range");
	emitbyte(dist & 0xff);
	return 0;
}

static char
do_call(isr)
struct instruct *isr;
{
	unsigned char arg, op;
	int callbits;
	struct expval value;

	arg = operand(&value);
	op = 0xCD;

	if (arg == T_C || arg == 1) arg = T_CR;  /* 'c' means carry, not register C */
	if (arg >= T_NZ && arg <= T_M) {
		op = isr->opcode + ((arg - T_NZ) << 3);
		need(',');
		operand(&value);  /* get the address */
		/*
		 * A local target is resolved in this object: the assembler
		 * knows the callee's .abi bits, so the convention check
		 * the marker exists for can be made here, and a match
		 * emitted as an ordinary call.  The linker cannot make it
		 * for a local - the relocation is a segment one and the
		 * object carries no symbol for the callee - so a marker
		 * left here would become CALL PO/PE/P at run time.
		 *
		 * po, pe and p are reserved for this; the other
		 * conditional calls are real conditions and stay as they
		 * are, but a local callee still has to agree with the
		 * ordinary convention.
		 */
		if (pass && value.sym && value.sym->index == 0xffff) {
			if (op == 0xE4)
				callbits = 3;
			else if (op == 0xEC)
				callbits = 1;
			else if (op == 0xF4)
				callbits = 2;
			else
				callbits = 0;
			if (callbits != (value.sym->abi & 3))
				gripe2("call ABI mismatch: ",
				    value.sym->name);
			if (callbits > 0)
				op = 0xCD;	/* ordinary call */
		}
	} else if (arg == T_PLAIN) {
		/* a local callee still has to be the ordinary convention */
		if (pass && value.sym && value.sym->index == 0xffff &&
		    (value.sym->abi & 3) != 0)
			gripe2("call ABI mismatch: ", value.sym->name);
	} else
		return 1;
	emitbyte(op);
	emit_exp(2, &value);
	return 0;
}
static char
do_rst(isr)
struct instruct *isr;
{
	unsigned char arg;
	struct expval value;

	arg = operand(&value);

	if (arg != T_PLAIN || value.num.b & 0x7 || value.num.b > 0x38)
		return 1;

	emitbyte(isr->opcode + value.num.b);
	return 0;
}

static char
do_in(isr)
struct instruct *isr;
{
	unsigned char arg, reg;
	struct expval value;

	arg = operand(&value);

	if (arg == T_C_I) {
		emitbyte(0xED);
		emitbyte(0x70);
		return 0;
	}

	if (arg == T_HL_I || arg > T_A)
		return 1;

	reg = arg;
	need(',');
	arg = operand(&value);

	if (reg == T_A && arg == T_INDIR) {
		emitbyte(isr->opcode);
		emitbyte(value.num.b);
	} else if (arg == T_C_I) {
		emitbyte(0xED);
		emitbyte(0x40 + (reg << 3));
	} else
		return 1;
	return 0;
}

static char
do_out(isr)
struct instruct *isr;
{
	unsigned char arg, reg;
	struct expval value;

	arg = operand(&value);

	if (arg == T_INDIR) {
		reg = value.num.b;
		need(',');
		arg = operand(&value);

		if (arg != T_A)
			return 1;

		emitbyte(isr->opcode);
		emitbyte(reg);
	} else if (arg == T_C_I) {
		need(',');
		arg = operand(&value);

		if (arg == T_HL_I)
			return 1;
		if (arg == T_PLAIN && !value.num.w)
			arg = T_HL_I;

		if (arg > T_A)
			return 1;

		emitbyte(0xED);
		emitbyte(0x41 + (arg << 3));
	} else
		return 1;
	return 0;
}

static char
do_exch(isr)
struct instruct *isr;
{
	unsigned char arg, reg;
	struct expval value;

	reg = operand(&value);
	need(',');
	arg = operand(&value);

	if (reg == T_AF) {
		if (arg == T_AF) {
			need('\'');
			emitbyte(0x08);
		} else
			return 1;
	}
	else if (reg == T_DE) {
		if (arg == T_HL) {
			emitbyte(isr->opcode + 0x08);
		} else
			return 1;
	}
	else if (reg == T_SP_I) {
		if (arg == T_IX || arg == T_IY)
			emitbyte(arg == T_IX ? 0xDD : 0xFD);
		else if (arg != T_HL)
			return 1;
		emitbyte(isr->opcode);
	}
	return 0;
}

static char
do_intmode(isr)
struct instruct *isr;
{
	unsigned char arg;
	struct expval value;

	arg = operand(&value);

	if (arg != T_PLAIN)
		return 1;

	emitbyte(0xED);
	if (value.num.w > 2)
		return 1;
	if (value.num.w == 2)
		emitbyte(0x5E);
	else
		emitbyte(isr->opcode + (value.num.b << 4));
	return 0;
}

static char
do_load(isr)
struct instruct *isr;
{
	unsigned char arg, reg;
	struct expval value;

	arg = operand(&value);

	if (arg == T_INDIR) {
		return do_stax(&value);
	}

	if (arg <= T_A || (arg >= T_IXH && arg <= T_IY_D)) {
		return do_ldr8(arg, &value);
	}

	if ((arg >= T_BC && arg <= T_SP) || (arg == T_IX || arg == T_IY)) {
		return do_16i(arg);
	}

	if (arg >= T_BC_I && arg <= T_R) {
		need(',');
		reg = operand(&value);
		if (reg != T_A)
			return 1;

		if (arg == T_BC_I || arg == T_DE_I)
			emitbyte(arg == T_BC_I ? 0x02 : 0x12);
		else if (arg == T_I || arg == T_R) {
			emitbyte(0xED);
			emitbyte(arg == T_I ? 0x47 : 0x4F);
		}
	} else
		return 1;
	return 0;
}

static char (*isr_handlers[])(struct instruct *) = {
	0,
	do_basic,
	do_basic_ext,
	do_arith,
	do_incr,
	do_bitsh,
	do_stack,
	do_ret,
	do_jmp,
	do_jrl,
	do_call,
	do_rst,
	do_in,
	do_out,
	do_exch,
	do_intmode,
	do_load
};

/*
 * attempts to assemble an instruction assuming a symbol has just been tokenized
 *
 * in = pointer to string
 * returns 0 if an instruction is not matched, 1 if it is
 */
static char
matchn(a, b, n)
char *a;
char *b;
int n;
{
	while (n--)
		if (*a++ != *b++)
			return 0;
	return *a == 0;
}

char
asm_instr(in)
char *in;
{
	register struct instruct *isr;

	/*
	 * Every mnemonic in isr_table begins with a lowercase letter.
	 * A label - and compiler output is mostly labels: "L1024",
	 * "_f2", "_cinit.3" - never does, so one test settles the
	 * whole table for the common case.  The loop is what remains
	 * for the names that could be instructions.
	 */
	if (*in < 'a' || *in > 'z')
		return 0;

	/*
	 * The first character decides sixty-eight of the sixty-nine.
	 * This walked the whole table for every instruction in the
	 * file and called match on each entry to be told no; the test
	 * match makes first is the one made here, without the call.
	 */
	for (isr = isr_table; isr->type != IEND; isr++) {
		if (*in != isr->m0)
			continue;
		if (matchn(in, &isr->m0, isr->type >> 5)) {
			if ((*isr_handlers[isr->type & 31])(isr))
				gripe("invalid operand");
			return 1;
		}
	}
	return 0;
}

/* vim: set tabstop=4 shiftwidth=4 noexpandtab: */
