/*
 * peep.h - peephole optimizer for ccc
 *
 * Reads a .s file and writes a .s file.  Nothing else in the compiler
 * knows it exists; the driver runs it between c1 and asz when -O is
 * given, and the output is the same assembly with cheaper encodings
 * substituted for sequences that pass2's rules table cannot see past.
 *
 * pass2 emits one rule at a time and cannot know what the next rule
 * will do, so a value it materialises for a push is materialised again
 * for the next one, and stack cleanup after a call is counted out one
 * byte at a time.  Those are the patterns here.
 */

#define WINDOW	65			/* lines held for matching: 64 of
					 * lookahead plus one slot of slack, so
					 * a rule may grow its match by one line */

/*
 * How long a KEY can be - not a line.  The rules match against keys,
 * and normalise() truncates to this, so any scratch buffer built from
 * a key is safe at KLEN plus room for what the rule adds.  The
 * longest key the compiler's own output produces is a .db carrying a
 * whole rule template, 273 bytes in today's rules.s; the rules
 * themselves only ever match instructions, whose keys are a couple of
 * dozen bytes.
 *
 * A line is a different matter and has no bound here.  Comments are
 * not in a key - normalise drops them - and c1 writes expression
 * dumps over a kilobyte long, so the text a window slot holds is
 * allocated to fit what arrived.
 */
#define KLEN	320

/*
 * A window line.  The original text is kept so that lines nothing
 * matched come out byte for byte as they went in - the assembler does
 * not care, but a diff of two .s files is how this gets debugged, and
 * gratuitous reformatting would bury the real changes.  The key is the
 * same line with tabs and runs of blanks squeezed to one space and the
 * comment removed, which is what the rules match against.
 *
 * Both are pointers, not arrays.  Sixteen slots of two kilobyte
 * buffers is 32K of bss - half the address space on the machine this
 * has to run on, and more than four times what a struct may be when
 * its members are addressed at (ix+d).  Pointers also make the window
 * shuffle a pointer move rather than two strcpys of a kilobyte each.
 */
struct line {
	char *text;				/* as read, newline and all */
	char *key;				/* normalised for matching, at most KLEN */
	unsigned char kind;		/* L_* below */
};

#define L_INSN		0		/* an instruction */
#define L_LABEL		1		/* a label definition */
#define L_DIRECT	2		/* .db, .text, and the like */
#define L_BLANK		3		/* blank or comment-only */

/*
 * Registers, as a bitmask so that one call can ask about a pair.  A
 * and the flags are separate because most of what is worth proving
 * here is "is A still wanted", and the answer usually turns on an
 * instruction that writes A without reading it.
 */
#define R_A		0x01
#define R_B		0x02
#define R_C		0x04
#define R_D		0x08
#define R_E		0x10
#define R_H		0x20
#define R_L		0x40
#define R_IX	0x80
#define R_IY	0x100
#define R_F		0x200		/* the flags */

#define R_BC	(R_B | R_C)
#define R_DE	(R_D | R_E)
#define R_HL	(R_H | R_L)

/* what a call may destroy: everything not callee saved */
#define R_CALL	(R_A | R_BC | R_DE | R_HL | R_F)

/* peep.c */
extern struct line *win;	/* the window head, a pointer into winbuf */
extern int nwin;					/* lines currently in the window */
extern int verbose;
extern void delline(int i, int n);
extern void insline(int i, char *s);

/* regs.c */
extern int isalnum_(char c);	/* a character a symbol name may contain */
extern int regat(char *p);	/* the register named at p, or 0 */
extern int reads(char *insn);
extern int writes(char *insn);
extern int isdead(int reg, int from);
extern int isbranch(char *insn);
extern int branchoffset(char *insn, int *off);
extern int memok(char *p);
extern void mnemof(char *insn, char *buf, int n);
extern char *operof(char *insn);
extern char *oper2(char *op);

/* value.c */
struct vstate {
	unsigned short r[7];	/* A B C D E H L: value number, 0 = unknown */
	unsigned char c;		/* carry: 0 unknown, 1 clear, 2 set */
};
#define VA 0
#define VB 1
#define VC 2
#define VD 3
#define VE 4
#define VH 5
#define VL 6
extern struct vstate vbase;
extern void vinit(struct vstate *s);
extern void vreset(struct vstate *s);
extern void vnext(struct vstate *s, char *insn);
extern int viszero(struct vstate *s, int idx);
extern int visclear(struct vstate *s);
extern int vredundant(struct vstate *s, char *insn);
extern int vnumber(char *p, int *out);
extern int vpairconst(struct vstate *s, int hi, int lo, int n);

/* rules.c */
extern int applyrules(void);
extern void report(void);

/* pool.c */
extern void poolscan(void);
extern int poolskip(char *line);
extern int isdata(char *line);
extern void poolmap(char *line, char *out, int outsz);
extern long poolmerged;

/* raw input/output, peep.c */
extern int infd, outfd;
extern long intell(void);
extern void inseek(long pos);
extern char *ingets(char *buf, int size);
extern void errout(char *s);
extern char *fmtstr(char *buf, char *fmt, ...);
extern char *fmtlong(char *buf, long v);


/* shared strings defined in peep.c */
extern char pstr0[];
extern char pstr1[];
extern char pstr2[];
extern char pstr3[];
extern char pstr4[];
extern char pstr5[];
extern char pstr6[];
extern char pstr7[];
extern char pstr8[];
extern char pstr9[];
extern char pstr10[];
extern char pstr11[];
extern char pstr12[];
extern char pstr13[];
extern char pstr14[];
extern char pstr15[];
extern char pstr16[];
extern char pstr17[];
extern char pstr18[];
extern char pstr19[];
extern char pstr20[];
extern char pstr21[];
extern char pstr22[];
extern char pstr23[];
extern char pstr24[];
extern char pstr25[];
extern char pstr26[];
extern char pstr27[];
extern char pstr28[];
extern char pstr29[];
extern char pstr30[];
extern char pstr31[];
extern char pstr32[];
extern char pstr33[];
extern char pstr34[];
extern char pstr35[];
extern char pstr36[];
extern char pstr37[];
extern char pstr38[];
extern char pstr39[];
extern char pstr40[];
extern char pstr41[];
extern char pstr42[];
extern char pstr43[];
extern char pstr44[];
extern char pstr45[];
extern char pstr46[];
extern char pstr47[];

/* vim: set tabstop=4 shiftwidth=4 noexpandtab: */
