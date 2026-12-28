/*
 * Z280 CPU glue for usersim's sim280 build
 *
 * include/z280glue.h
 *
 * This is the Z280 counterpart of z80glue.h.  It defines the register
 * file the monitor, the debugger and usersim's system-call code speak
 * to, and the per-emulator accessors over it.  The CPU itself lives in
 * usersim/z280.c and is linked into sim280 only; sim still uses the
 * chips Z80 core.
 *
 * vim: tabstop=4 shiftwidth=4 noexpandtab:
 */

#ifndef Z280GLUE_H
#define Z280GLUE_H

/*
 * The visible Z280 register file.  It is a plain value struct because
 * usersim snapshots it (inst_start = z80) to retry a faulting store and
 * /dev/proc copies it between processes.
 */
typedef struct z80 {
	unsigned char a, f;
	unsigned char b, c, d, e, h, l;
	unsigned char a_, f_;
	unsigned char b_, c_, d_, e_, h_, l_;
	unsigned char i, r, im;
	unsigned char iff1, iff2;
	unsigned short ix, iy;
	unsigned short sp, pc;
	unsigned short usp, ssp;
	unsigned short wz;
} z80_t;

extern z80_t z80;

void z80_init(void);
void z80_run(void);
void z80_run_batch(void);

void z280_init(void);
void z280_step(void);

/*
 * Physical-memory access for the Z280 core when the on-chip MMU is
 * translating.  The address is the 24-bit physical address produced by
 * the MMU; each machine supplies these alongside its get_byte/put_byte
 * logical hooks.  When translation is off the core keeps using the
 * existing get_byte/put_byte accessors so watchpoints and the usersim
 * gap check still see logical addresses.
 */
byte z280_phys_read(paddr addr);
void z280_phys_write(paddr addr, byte v);

extern unsigned long long sim_cycles;
extern unsigned long long batch_stop;
extern byte status;
extern int int_pin;
extern int nmi_pin;
extern byte control;
extern byte unhalt;

static inline byte
z280_r8(const z80_t *c, int r, int rx)
{
	switch (r) {
	case 0: return c->b;
	case 1: return c->c;
	case 2: return c->d;
	case 3: return c->e;
	case 4:
		if (rx == 1) return (byte)(c->ix >> 8);
		if (rx == 2) return (byte)(c->iy >> 8);
		return c->h;
	case 5:
		if (rx == 1) return (byte)(c->ix & 0xff);
		if (rx == 2) return (byte)(c->iy & 0xff);
		return c->l;
	case 6: return 0;
	case 7: return c->a;
	}
	return 0;
}

static inline void
z280_w8(z80_t *c, int r, int rx, byte v)
{
	switch (r) {
	case 0: c->b = v; break;
	case 1: c->c = v; break;
	case 2: c->d = v; break;
	case 3: c->e = v; break;
	case 4:
		if (rx == 1) c->ix = (word)((c->ix & 0x00ff) | (v << 8));
		else if (rx == 2) c->iy = (word)((c->iy & 0x00ff) | (v << 8));
		else c->h = v;
		break;
	case 5:
		if (rx == 1) c->ix = (word)((c->ix & 0xff00) | v);
		else if (rx == 2) c->iy = (word)((c->iy & 0xff00) | v);
		else c->l = v;
		break;
	case 6: break;
	case 7: c->a = v; break;
	}
}

static inline byte z80_a(z80_t *c) { return c->a; }
static inline byte z80_f(z80_t *c) { return c->f; }
static inline byte z80_b(z80_t *c) { return c->b; }
static inline byte z80_c(z80_t *c) { return c->c; }
static inline byte z80_d(z80_t *c) { return c->d; }
static inline byte z80_e(z80_t *c) { return c->e; }
static inline byte z80_h(z80_t *c) { return c->h; }
static inline byte z80_l(z80_t *c) { return c->l; }
static inline void z80_set_a(z80_t *c, byte v) { c->a = v; }
static inline void z80_set_f(z80_t *c, byte v) { c->f = v; }
static inline void z80_set_b(z80_t *c, byte v) { c->b = v; }
static inline void z80_set_c(z80_t *c, byte v) { c->c = v; }
static inline void z80_set_d(z80_t *c, byte v) { c->d = v; }
static inline void z80_set_e(z80_t *c, byte v) { c->e = v; }
static inline void z80_set_h(z80_t *c, byte v) { c->h = v; }
static inline void z80_set_l(z80_t *c, byte v) { c->l = v; }

static inline word z80_af(z80_t *c) { return (word)((c->a << 8) | c->f); }
static inline word z80_bc(z80_t *c) { return (word)((c->b << 8) | c->c); }
static inline word z80_de(z80_t *c) { return (word)((c->d << 8) | c->e); }
static inline word z80_hl(z80_t *c) { return (word)((c->h << 8) | c->l); }
static inline void z80_set_af(z80_t *c, word v) { c->a = (byte)(v >> 8); c->f = (byte)v; }
static inline void z80_set_bc(z80_t *c, word v) { c->b = (byte)(v >> 8); c->c = (byte)v; }
static inline void z80_set_de(z80_t *c, word v) { c->d = (byte)(v >> 8); c->e = (byte)v; }
static inline void z80_set_hl(z80_t *c, word v) { c->h = (byte)(v >> 8); c->l = (byte)v; }

static inline word z80_af_(z80_t *c) { return (word)((c->a_ << 8) | c->f_); }
static inline word z80_bc_(z80_t *c) { return (word)((c->b_ << 8) | c->c_); }
static inline word z80_de_(z80_t *c) { return (word)((c->d_ << 8) | c->e_); }
static inline word z80_hl_(z80_t *c) { return (word)((c->h_ << 8) | c->l_); }
static inline void z80_set_af_(z80_t *c, word v) { c->a_ = (byte)(v >> 8); c->f_ = (byte)v; }
static inline void z80_set_bc_(z80_t *c, word v) { c->b_ = (byte)(v >> 8); c->c_ = (byte)v; }
static inline void z80_set_de_(z80_t *c, word v) { c->d_ = (byte)(v >> 8); c->e_ = (byte)v; }
static inline void z80_set_hl_(z80_t *c, word v) { c->h_ = (byte)(v >> 8); c->l_ = (byte)v; }

static inline word z80_ix(z80_t *c) { return c->ix; }
static inline word z80_iy(z80_t *c) { return c->iy; }
static inline word z80_sp(z80_t *c) { return c->sp; }
static inline word z80_pc(z80_t *c) { return c->pc; }
static inline word z80_ir(z80_t *c) { return (word)((c->i << 8) | c->r); }
static inline byte z80_i(z80_t *c) { return c->i; }
static inline byte z80_r(z80_t *c) { return c->r; }
static inline byte z80_im(z80_t *c) { return c->im; }
static inline int z80_iff1(z80_t *c) { return c->iff1 != 0; }
static inline int z80_iff2(z80_t *c) { return c->iff2 != 0; }
static inline void z80_set_ix(z80_t *c, word v) { c->ix = v; }
static inline void z80_set_iy(z80_t *c, word v) { c->iy = v; }
static inline void z80_set_sp(z80_t *c, word v) { c->sp = v; }
static inline void z80_set_pc(z80_t *c, word v) { c->pc = v; }
static inline void z80_set_i(z80_t *c, byte v) { c->i = v; }
static inline void z80_set_r(z80_t *c, byte v) { c->r = v; }
static inline void z80_set_im(z80_t *c, byte v) { c->im = v; }

static inline byte
z80_get_reg8(enum reg8 r8)
{
	switch (r8) {
	case iff_reg:
		return (byte)((z80.iff1 ? IFF1 : 0) | (z80.iff2 ? IFF2 : 0));
	case a_reg: return z80.a;
	case f_reg: return z80.f;
	case b_reg: return z80.b;
	case c_reg: return z80.c;
	case d_reg: return z80.d;
	case e_reg: return z80.e;
	case h_reg: return z80.h;
	case l_reg: return z80.l;
	case a1_reg: return z80.a_;
	case f1_reg: return z80.f_;
	case b1_reg: return z80.b_;
	case c1_reg: return z80.c_;
	case d1_reg: return z80.d_;
	case e1_reg: return z80.e_;
	case h1_reg: return z80.h_;
	case l1_reg: return z80.l_;
	case i_reg: return z80.i;
	case r_reg: return z80.r;
	case im_reg: return z80.im;
	case status_reg: return status;
	default: return 0;
	}
}

static inline void
z80_set_reg8(enum reg8 r8, byte v)
{
	switch (r8) {
	case a_reg: z80.a = v; break;
	case f_reg: z80.f = v; break;
	case b_reg: z80.b = v; break;
	case c_reg: z80.c = v; break;
	case d_reg: z80.d = v; break;
	case e_reg: z80.e = v; break;
	case h_reg: z80.h = v; break;
	case l_reg: z80.l = v; break;
	case a1_reg: z80.a_ = v; break;
	case f1_reg: z80.f_ = v; break;
	case b1_reg: z80.b_ = v; break;
	case c1_reg: z80.c_ = v; break;
	case d1_reg: z80.d_ = v; break;
	case e1_reg: z80.e_ = v; break;
	case h1_reg: z80.h_ = v; break;
	case l1_reg: z80.l_ = v; break;
	case i_reg: z80.i = v; break;
	case r_reg: z80.r = v; break;
	case im_reg: z80.im = v; break;
	case status_reg:
		if (v == 0 && (status & S_HLTA))
			unhalt = 1;
		break;
	default:
		break;
	}
}

static inline word
z80_get_reg16(enum reg16 r16)
{
	switch (r16) {
	case bc_reg: return z80_bc(&z80);
	case de_reg: return z80_de(&z80);
	case hl_reg: return z80_hl(&z80);
	case bc1_reg: return z80_bc_(&z80);
	case de1_reg: return z80_de_(&z80);
	case hl1_reg: return z80_hl_(&z80);
	case ix_reg: return z80.ix;
	case iy_reg: return z80.iy;
	case sp_reg: return z80.sp;
	case pc_reg: return z80.pc;
	default: return 0;
	}
}

static inline void
z80_set_reg16(enum reg16 r16, word v)
{
	switch (r16) {
	case bc_reg: z80_set_bc(&z80, v); break;
	case de_reg: z80_set_de(&z80, v); break;
	case hl_reg: z80_set_hl(&z80, v); break;
	case bc1_reg: z80_set_bc_(&z80, v); break;
	case de1_reg: z80_set_de_(&z80, v); break;
	case hl1_reg: z80_set_hl_(&z80, v); break;
	case ix_reg: z80.ix = v; break;
	case iy_reg: z80.iy = v; break;
	case sp_reg: z80.sp = v; break;
	case pc_reg: z80.pc = v; break;
	default: break;
	}
}

#endif
