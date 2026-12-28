/*
 * Z280 CPU core for usersim's sim280 build
 *
 * usersim/z280.c
 *
 * A self-contained Z280 interpreter, written for the user-mode
 * simulator.  It implements the Z80-compatible base, the Z280
 * addressing modes and extensions the assembler accepts with -2,
 * the byte and word multiply/divide instructions, LDCTL/LDUD/LDUP,
 * TSET, the block instructions, the CPU control registers, the on-chip
 * MMU (4K flat and 8K program/data split translation), system/user
 * stacks, traps, SC and interrupt entry.
 *
 * Memory and I/O go through usersim's get_byte/put_byte/input/output
 * hooks so watchpoints, the gap check and retryable stores work the
 * same way they do for the chips Z80 core in sim.
 *
 * vim: tabstop=4 shiftwidth=4 expandtab:
 */

#include <stdint.h>
#include <string.h>

#include "../include/sim.h"
#include "../include/z280glue.h"

z80_t z80;

/* flag bits */
#define FS	0x80
#define FZ	0x40
#define FH	0x10
#define FPV	0x04
#define FN	0x02
#define FC	0x01

/* ------------------------------------------------------------------ */
/* CPU control registers and the MMU                                   */

#define CR_MSR	0x00
#define CR_BTC	0x02
#define CR_SLR	0x04
#define CR_ITV	0x06
#define CR_IOP	0x08
#define CR_TCR	0x10
#define CR_CCR	0x12
#define CR_LAR	0x14
#define CR_ISR	0x16
#define CR_BTI	0xff

#define MSR_US	0x4000		/* user/system */
#define MSR_BH	0x1000		/* breakpoint on halt */
#define MSR_SSP	0x0200		/* single-step pending */
#define MSR_SS	0x0100		/* single-step enable */
#define MSR_E	0x007f		/* interrupt enables */
#define MSR_MASK (MSR_US | MSR_BH | MSR_SSP | MSR_SS | MSR_E)

#define TCR_I	0x04		/* inhibit user I/O */
#define TCR_E	0x02		/* EPU enable */
#define TCR_S	0x01		/* stack overflow warning */

#define MMU_UTE	0x8000		/* user translate enable */
#define MMU_UPD	0x4000		/* user program/data separation */
#define MMU_STE	0x0800		/* system translate enable */
#define MMU_SPD	0x0400		/* system program/data separation */
#define MMU_CTL_MASK 0xcc00

#define PDR_M	0x01
#define PDR_C	0x02
#define PDR_WP	0x04
#define PDR_V	0x08

/* Interrupt/trap vector table offsets (Table 6-5). */
#define TV_NMI		0x04
#define TV_INTA		0x08
#define TV_INTB		0x0c
#define TV_INTC		0x10
#define TV_CT0		0x14
#define TV_CT1		0x18
#define TV_CT2		0x20
#define TV_DMA0		0x24
#define TV_DMA1		0x28
#define TV_DMA2		0x2c
#define TV_DMA3		0x30
#define TV_UARTRX	0x34
#define TV_UARTTX	0x38
#define TV_SINGLE	0x3c
#define TV_BREAK	0x40
#define TV_DIVIDE	0x44
#define TV_STACKOVF	0x48
#define TV_ACCESS	0x4c
#define TV_SYSCALL	0x50
#define TV_PRIV		0x54

static byte ctl[256];

static word mmu_ctl;
static byte pdr_ptr;
static word pdr[32];
static byte mmu_pfi;

/* An instruction that faults aborts before changing architectural state. */
static int trap_req;
static int trap_req_vec;
static int trap_req_keep;

static void request_abort_trap(int vec);

static word
msr_get(void)
{
	return (word)(ctl[CR_MSR] | ((word)ctl[CR_MSR + 1] << 8));
}

static int
in_user_mode(void)
{
	return (msr_get() & MSR_US) != 0;
}

static void
msr_raw_set(word v)
{
	v &= MSR_MASK;
	ctl[CR_MSR] = (byte)v;
	ctl[CR_MSR + 1] = (byte)(v >> 8);
	z80.iff1 = z80.iff2 = (v & MSR_E) != 0;
}

/*
 * Set MSR and, when U/S changes, make z80.sp point at the stack of the
 * new mode.  The inactive stack pointer lives in usp or ssp.
 */
static void
msr_set(word v)
{
	word old = msr_get();

	v &= MSR_MASK;
	if ((old ^ v) & MSR_US) {
		if (old & MSR_US) {
			z80.usp = z80.sp;
			z80.sp = z80.ssp;
		} else {
			z80.ssp = z80.sp;
			z80.sp = z80.usp;
		}
	}
	msr_raw_set(v);
}

static word
usp_get(void)
{
	return in_user_mode() ? z80.sp : z80.usp;
}

static void
usp_set(word v)
{
	z80.usp = v;
	if (in_user_mode())
		z80.sp = v;
}

static int
ctl_is16(byte r)
{
	return r == CR_MSR || r == CR_SLR || r == CR_ITV || r == CR_ISR;
}

static byte
isr_pending(void)
{
	/* Only the external INT pin is modelled so far; it is level A. */
	return int_pin ? 0x01 : 0x00;
}

static word
ctl_read(byte r)
{
	switch (r) {
	case CR_MSR:
		return msr_get();
	case CR_ISR:
		return (word)((((word)ctl[CR_ISR + 1] << 8) & 0xf000) |
		    ((word)(z80.im & 3) << 8) | isr_pending());
	case CR_ITV:
	case CR_SLR:
		return (word)(ctl[r] | ((word)ctl[(byte)(r + 1)] << 8));
	case CR_TCR:
		return (word)(ctl[r] & (TCR_I | TCR_E | TCR_S));
	default:
		return (word)ctl[r];
	}
}

static void
ctl_write(byte r, word v)
{
	switch (r) {
	case CR_MSR:
		msr_set(v);
		break;
	case CR_ISR:
		/* Only the vector-enable nibble is writable. */
		ctl[CR_ISR] = 0;
		ctl[CR_ISR + 1] = (byte)((v >> 8) & 0xf0);
		break;
	case CR_ITV:
	case CR_SLR:
		v &= 0xfff0;
		ctl[r] = (byte)v;
		ctl[(byte)(r + 1)] = (byte)(v >> 8);
		break;
	case CR_TCR:
		ctl[r] = (byte)(v & (TCR_I | TCR_E | TCR_S));
		break;
	default:
		if (ctl_is16(r)) {
			ctl[r] = (byte)v;
			ctl[(byte)(r + 1)] = (byte)(v >> 8);
		} else {
			ctl[r] = (byte)v;
		}
		break;
	}
}

/* ------------------------------------------------------------------ */
/* MMU address translation and physical bus access                     */

static int
mmu_enabled(int user)
{
	return (mmu_ctl & (user ? MMU_UTE : MMU_STE)) != 0;
}

/*
 * Translate a 16-bit logical address.  user selects the user or system
 * page descriptor bank; program selects the program half when the
 * applicable program/data separation bit is set.  Returns 0 and raises
 * an access violation trap on an invalid or write-protected page.
 */
static int
mmu_translate(word la, int user, int program, int is_write, paddr *pap)
{
	int split = (mmu_ctl & (user ? MMU_UPD : MMU_SPD)) != 0;
	int idx, off, pi, base;
	word d;

	if (!mmu_enabled(user)) {
		*pap = (paddr)la;
		return 1;
	}

	if (split) {
		idx = (la >> 13) & 7;
		off = la & 0x1fff;
		base = (user ? 0 : 16) + (program ? 8 : 0);
		pi = (base + idx) & 0x1f;
		d = pdr[pi];
		if (!(d & PDR_V) || (is_write && (d & PDR_WP))) {
			mmu_pfi = (byte)pi;
			request_abort_trap(TV_ACCESS);
			return 0;
		}
		if (is_write)
			pdr[pi] |= PDR_M;
		*pap = (((paddr)(d & 0xffe0)) << 8) | (paddr)off;
	} else {
		idx = (la >> 12) & 0xf;
		off = la & 0x0fff;
		pi = ((user ? 0 : 16) + idx) & 0x1f;
		d = pdr[pi];
		if (!(d & PDR_V) || (is_write && (d & PDR_WP))) {
			mmu_pfi = (byte)pi;
			request_abort_trap(TV_ACCESS);
			return 0;
		}
		if (is_write)
			pdr[pi] |= PDR_M;
		*pap = (((paddr)(d & 0xfff0)) << 8) | (paddr)off;
	}
	return 1;
}

static byte
read8_mode(word la, int user, int program)
{
	paddr pa;

	if (!mmu_translate(la, user, program, 0, &pa))
		return 0;
	return mmu_enabled(user) ? z280_phys_read(pa) : get_byte(la);
}

static void
write8_mode(word la, int user, int program, byte v)
{
	paddr pa;

	if (!mmu_translate(la, user, program, 1, &pa))
		return;
	if (mmu_enabled(user))
		z280_phys_write(pa, v);
	else
		put_byte(la, v);
}

static byte
data_rd8(word a)
{
	return read8_mode(a, in_user_mode(), 0);
}

static void
data_wr8(word a, byte v)
{
	write8_mode(a, in_user_mode(), 0, v);
}

static word
data_rd16(word a)
{
	return (word)(data_rd8(a) | ((word)data_rd8((word)(a + 1)) << 8));
}

static void
data_wr16(word a, word v)
{
	data_wr8(a, (byte)(v & 0xff));
	data_wr8((word)(a + 1), (byte)(v >> 8));
}

static byte
fetch8(void)
{
	byte v = read8_mode(z80.pc, in_user_mode(), 1);
	z80.pc = (word)(z80.pc + 1);
	return v;
}

/* Vector table accesses are physical and bypass the MMU. */
static word
phys_rd16(paddr a)
{
	return (word)(z280_phys_read(a) |
	    ((word)z280_phys_read(a + 1) << 8));
}

/* Stack accesses made while entering a trap are system-mode data. */
static void
sys_push16(word v)
{
	z80.sp = (word)(z80.sp - 2);
	write8_mode(z80.sp, 0, 0, (byte)(v & 0xff));
	write8_mode((word)(z80.sp + 1), 0, 0, (byte)(v >> 8));
}

/* ------------------------------------------------------------------ */
/* On-chip I/O: MMU ports and the on-chip interrupt/IO model           */

static int
mmu_port(word p, byte low)
{
	return ctl[CR_IOP] == 0xff && (byte)(p & 0xff) == low;
}

static byte
io_in8(word p)
{
	if (mmu_port(p, 0xf1))
		return pdr_ptr;
	if (mmu_port(p, 0xf2))
		return 0xff;
	return input(p);
}

static void
io_out8(word p, byte v)
{
	if (mmu_port(p, 0xf1)) {
		pdr_ptr = v;
		return;
	}
	if (mmu_port(p, 0xf2)) {
		int i;
		switch (v & 0x0f) {
		case 0x01: for (i = 16; i < 24; i++) pdr[i] &= ~PDR_V; break;
		case 0x02: for (i = 24; i < 32; i++) pdr[i] &= ~PDR_V; break;
		case 0x03: for (i = 16; i < 32; i++) pdr[i] &= ~PDR_V; break;
		case 0x04: for (i = 0; i < 8; i++) pdr[i] &= ~PDR_V; break;
		case 0x08: for (i = 8; i < 16; i++) pdr[i] &= ~PDR_V; break;
		case 0x0c: for (i = 0; i < 16; i++) pdr[i] &= ~PDR_V; break;
		}
		return;
	}
	output(p, v);
}

static word
io_in16(word p)
{
	if (mmu_port(p, 0xf0))
		return (word)((mmu_ctl & MMU_CTL_MASK) | (mmu_pfi & 0x1f));
	if (mmu_port(p, 0xf5) || mmu_port(p, 0xf4)) {
		word v = pdr[pdr_ptr & 0x1f];
		if (mmu_port(p, 0xf4))
			pdr_ptr = (byte)((pdr_ptr + 1) & 0x1f);
		return v;
	}
	{
		byte lo = input(p);
		byte hi = input(p);
		return (word)(lo | ((word)hi << 8));
	}
}

static void
io_out16(word p, word v)
{
	if (mmu_port(p, 0xf0)) {
		mmu_ctl = v & MMU_CTL_MASK;
		return;
	}
	if (mmu_port(p, 0xf5) || mmu_port(p, 0xf4)) {
		pdr[pdr_ptr & 0x1f] = v;
		if (mmu_port(p, 0xf4))
			pdr_ptr = (byte)((pdr_ptr + 1) & 0x1f);
		return;
	}
	output(p, (byte)(v & 0xff));
	output(p, (byte)(v >> 8));
}

static int
io_priv_trapped(void)
{
	if (in_user_mode() && (ctl[CR_TCR] & TCR_I)) {
		request_abort_trap(TV_PRIV);
		return 1;
	}
	return 0;
}

/* ------------------------------------------------------------------ */
/* Traps, system calls and interrupt entry                             */

static void
request_abort_trap(int vec)
{
	if (!trap_req) {
		trap_req = 1;
		trap_req_vec = vec;
	}
}

static int
need_system(void)
{
	if (in_user_mode()) {
		request_abort_trap(TV_PRIV);
		return 1;
	}
	return 0;
}

static void
request_divide_trap(void)
{
	if (!trap_req) {
		trap_req = 1;
		trap_req_vec = TV_DIVIDE;
		trap_req_keep = 1;	/* flags hold the exception reason */
	}
}

static void
fatal_halt(void)
{
	/* Fatal condition during status save: HL=PC, DE=MSR, halt. */
	word msr = msr_get();
	z80.h = (byte)(z80.pc >> 8);
	z80.l = (byte)z80.pc;
	z80.d = (byte)(msr >> 8);
	z80.e = (byte)msr;
	msr_raw_set(0);
	status |= S_HLTA;
}

static void
take_trap_status(int vec_msr, int vec_pc, word saved_pc,
    int has_extra, word extra, int clear_ssp)
{
	paddr tbl;
	word old_msr = msr_get();
	word save_msr = old_msr;
	word old_usp = z80.usp;
	word new_msr, new_pc;

	tbl = ((paddr)(ctl[CR_ITV] | ((word)ctl[CR_ITV + 1] << 8)) & 0xfff0) << 8;

	if (clear_ssp)
		save_msr &= ~MSR_SSP;

	/* Switch to the system stack to save the old status. */
	if (old_msr & MSR_US) {
		old_usp = z80.sp;
		z80.sp = z80.ssp;
	}
	sys_push16(saved_pc);
	sys_push16(save_msr);
	if (has_extra)
		sys_push16(extra);
	if (trap_req) {
		/* An access violation while saving status is the fatal case. */
		trap_req = 0;
		z80.ssp = z80.sp;
		z80.usp = old_usp;
		fatal_halt();
		return;
	}
	z80.ssp = z80.sp;

	new_msr = phys_rd16(tbl + (paddr)vec_msr);
	new_pc = phys_rd16(tbl + (paddr)vec_pc);
	msr_raw_set(new_msr);
	z80.usp = old_usp;
	z80.sp = (new_msr & MSR_US) ? old_usp : z80.ssp;
	z80.pc = new_pc;
}

static void
take_trap(int vec, word saved_pc, int has_extra, word extra, int clear_ssp)
{
	take_trap_status(vec, vec + 2, saved_pc, has_extra, extra, clear_ssp);
}

static int
trap_clears_ssp(int vec)
{
	return vec == TV_SINGLE || vec == TV_BREAK || vec == TV_DIVIDE ||
	    vec == TV_ACCESS || vec == TV_PRIV;
}

static int
take_interrupt(void)
{
	word msr = msr_get();
	byte reason;

	/* Only level A (external INT pin, group 0) is wired here. */
	if (!int_pin || !(msr & 0x01))
		return 0;

	if (z80.im == 3) {
		word isrvect = (word)((ctl[CR_ISR + 1] << 8) & 0xf000);
		reason = int_ack();
		if (isrvect & 0x2000) {
			/* Line A vectored: PC comes from the vector list. */
			take_trap_status(TV_INTA,
			    (int)(0x70 + (reason & 0xfe)), z80.pc,
			    1, (word)(reason & 0xff), 0);
		} else {
			take_trap(TV_INTA, z80.pc, 1,
			    (word)(reason & 0xff), 0);
		}
		return 1;
	}

	/*
	 * Modes 0/1/2 save only PC and enter system mode with
	 * interrupts disabled; there is no reason word and no saved MSR.
	 */
	{
		word old_msr = msr;
		word old_usp = z80.usp;
		word target;

		if (old_msr & MSR_US) {
			old_usp = z80.sp;
			z80.sp = z80.ssp;
		}
		sys_push16(z80.pc);
		if (trap_req) {
			trap_req = 0;
			z80.ssp = z80.sp;
			z80.usp = old_usp;
			fatal_halt();
			return 1;
		}
		z80.ssp = z80.sp;
		msr_raw_set(old_msr & ~(MSR_US | MSR_SS | MSR_E));
		z80.usp = old_usp;
		z80.sp = z80.ssp;

		if (z80.im == 0) {
			reason = int_ack();
			if ((reason & 0xc7) == 0xc7) {
				z80.pc = (word)(reason & 0x38);
			} else {
				z80.pc = 0x0066;
			}
		} else if (z80.im == 1) {
			z80.pc = 0x0038;
		} else {
			reason = int_ack();
			target = (word)(((word)z80.i << 8) | reason);
			z80.pc = data_rd16(target);
		}
	}
	return 1;
}

/* ------------------------------------------------------------------ */
/* small helpers                                                       */

static byte rd8(word a) { return data_rd8(a); }
static void wr8(word a, byte v) { data_wr8(a, v); }

static word rd16(word a)
{
	return data_rd16(a);
}

static void wr16(word a, word v)
{
	data_wr16(a, v);
}

static word fetch16(void)
{
	byte lo = fetch8();
	byte hi = fetch8();
	return (word)(lo | ((word)hi << 8));
}

static int parity_even(unsigned v)
{
	v &= 0xff;
	v ^= v >> 4;
	v ^= v >> 2;
	v ^= v >> 1;
	return (v & 1) == 0;
}

static int cond(int cc)
{
	switch (cc & 7) {
	case 0: return !(z80.f & FZ);
	case 1: return (z80.f & FZ) != 0;
	case 2: return !(z80.f & FC);
	case 3: return (z80.f & FC) != 0;
	case 4: return !(z80.f & FPV);
	case 5: return (z80.f & FPV) != 0;
	case 6: return !(z80.f & FS);
	case 7: return (z80.f & FS) != 0;
	}
	return 0;
}

static word get_hl(void)
{
	return (word)(((word)z80.h << 8) | z80.l);
}

static void set_hl(word v)
{
	z80.h = (byte)(v >> 8);
	z80.l = (byte)v;
}

static word get_bc(void) { return (word)(((word)z80.b << 8) | z80.c); }
static void set_bc(word v) { z80.b = (byte)(v >> 8); z80.c = (byte)v; }
static word get_de(void) { return (word)(((word)z80.d << 8) | z80.e); }
static void set_de(word v) { z80.d = (byte)(v >> 8); z80.e = (byte)v; }
static word get_af(void) { return (word)(((word)z80.a << 8) | z80.f); }
static void set_af(word v) { z80.a = (byte)(v >> 8); z80.f = (byte)v; }

static word get_rr(int r)
{
	switch (r & 3) {
	case 0: return get_bc();
	case 1: return get_de();
	case 2: return get_hl();
	case 3: return z80.sp;
	}
	return 0;
}

static void set_rr(int r, word v)
{
	switch (r & 3) {
	case 0: set_bc(v); break;
	case 1: set_de(v); break;
	case 2: set_hl(v); break;
	case 3: z80.sp = v; break;
	}
}

/* prefix 0 = HL, 1 = IX, 2 = IY */
static word get_idx(int p)
{
	if (p == 1) return z80.ix;
	if (p == 2) return z80.iy;
	return get_hl();
}

static void set_idx(int p, word v)
{
	if (p == 1) z80.ix = v;
	else if (p == 2) z80.iy = v;
	else set_hl(v);
}

static void push16(word v)
{
	z80.sp = (word)(z80.sp - 2);
	wr16(z80.sp, v);
}

static word pop16(void)
{
	word v = rd16(z80.sp);
	z80.sp = (word)(z80.sp + 2);
	return v;
}

/* ------------------------------------------------------------------ */
/* 8-bit flags and arithmetic                                          */

static void flags_szp(byte v)
{
	byte f = 0;
	if (v & 0x80) f |= FS;
	if (v == 0) f |= FZ;
	if (parity_even(v)) f |= FPV;
	z80.f = f;
}

static void flags_logic(byte v, int h)
{
	flags_szp(v);
	if (h) z80.f |= FH;
}

static byte add8_flags(byte x, byte y, int ci)
{
	unsigned sum = (unsigned)x + y + (ci ? 1 : 0);
	byte r = (byte)sum;
	byte f = 0;
	if (r & 0x80) f |= FS;
	if (r == 0) f |= FZ;
	if (((x & 0x0f) + (y & 0x0f) + (ci ? 1 : 0)) > 0x0f) f |= FH;
	if ((~((x ^ y)) & (x ^ r)) & 0x80) f |= FPV;
	if (sum > 0xff) f |= FC;
	z80.f = f;
	return r;
}

static byte sub8_flags(byte x, byte y, int ci, int keep_a)
{
	int sum = (int)x - (int)y - (ci ? 1 : 0);
	byte r = (byte)sum;
	byte f = FN;
	if (r & 0x80) f |= FS;
	if (r == 0) f |= FZ;
	if (((int)(x & 0x0f) - (int)(y & 0x0f) - (ci ? 1 : 0)) < 0) f |= FH;
	if (((x ^ y) & (x ^ r)) & 0x80) f |= FPV;
	if (sum < 0) f |= FC;
	z80.f = f;
	if (!keep_a) z80.a = r;
	return r;
}

static void add8(byte v) { z80.a = add8_flags(z80.a, v, 0); }
static void adc8(byte v) { z80.a = add8_flags(z80.a, v, z80.f & FC); }
static void sub8(byte v) { sub8_flags(z80.a, v, 0, 0); }
static void sbc8(byte v) { sub8_flags(z80.a, v, z80.f & FC, 0); }
static void cp8(byte v) { sub8_flags(z80.a, v, 0, 1); }
static void and8(byte v) { z80.a &= v; flags_logic(z80.a, 1); }
static void xor8(byte v) { z80.a ^= v; flags_logic(z80.a, 0); }
static void or8(byte v) { z80.a |= v; flags_logic(z80.a, 0); }

static byte inc8_val(byte x)
{
	byte r = (byte)(x + 1);
	byte f = z80.f & FC;
	if (r & 0x80) f |= FS;
	if (r == 0) f |= FZ;
	if ((x & 0x0f) == 0x0f) f |= FH;
	if (x == 0x7f) f |= FPV;
	z80.f = f;
	return r;
}

static byte dec8_val(byte x)
{
	byte r = (byte)(x - 1);
	byte f = (byte)((z80.f & FC) | FN);
	if (r & 0x80) f |= FS;
	if (r == 0) f |= FZ;
	if ((x & 0x0f) == 0) f |= FH;
	if (x == 0x80) f |= FPV;
	z80.f = f;
	return r;
}

static void daa(void)
{
	byte a = z80.a;
	byte v = a;
	byte f = z80.f;
	byte nf;

	if (f & FN) {
		if (((a & 0x0f) > 9) || (f & FH)) v = (byte)(v - 0x06);
		if ((a > 0x99) || (f & FC)) v = (byte)(v - 0x60);
	} else {
		if (((a & 0x0f) > 9) || (f & FH)) v = (byte)(v + 0x06);
		if ((a > 0x99) || (f & FC)) v = (byte)(v + 0x60);
	}
	nf = (byte)(f & (FC | FN));
	if (a > 0x99) nf |= FC;
	if ((a ^ v) & 0x10) nf |= FH;
	if (v & 0x80) nf |= FS;
	if (v == 0) nf |= FZ;
	if (parity_even(v)) nf |= FPV;
	z80.a = v;
	z80.f = nf;
}

static byte neg8_val(byte x)
{
	byte r = (byte)(0 - x);
	byte f = FN;
	if (r & 0x80) f |= FS;
	if (r == 0) f |= FZ;
	if ((x & 0x0f) != 0) f |= FH;
	if (x == 0x80) f |= FPV;
	if (x != 0) f |= FC;
	z80.f = f;
	return r;
}

/* ------------------------------------------------------------------ */
/* 16-bit arithmetic                                                   */

static void add_hl_std(int prefix, word v)
{
	word x = get_idx(prefix);
	uint32_t r = (uint32_t)x + v;
	byte f = z80.f & (byte)~(FH | FN | FC);
	if (((x & 0x0fff) + (v & 0x0fff)) > 0x0fff) f |= FH;
	if (r > 0xffff) f |= FC;
	z80.f = f;
	set_idx(prefix, (word)r);
}

static word adc16_word(word x, word v, int ci)
{
	uint32_t r = (uint32_t)x + v + ci;
	word res = (word)r;
	byte f = 0;
	if (res & 0x8000) f |= FS;
	if (res == 0) f |= FZ;
	if (((x & 0x0fff) + (v & 0x0fff) + ci) > 0x0fff) f |= FH;
	if (((~(x ^ v)) & (x ^ res)) & 0x8000) f |= FPV;
	if (r > 0xffff) f |= FC;
	z80.f = f;
	return res;
}

static word sbc16_word(word x, word v, int ci)
{
	int32_t r = (int32_t)x - (int32_t)v - ci;
	word res = (word)r;
	byte f = FN;
	if (res & 0x8000) f |= FS;
	if (res == 0) f |= FZ;
	if (((int)(x & 0x0fff) - (int)(v & 0x0fff) - ci) < 0) f |= FH;
	if (((x ^ v) & (x ^ res)) & 0x8000) f |= FPV;
	if (r < 0) f |= FC;
	z80.f = f;
	return res;
}

static void adc_hl_std(int prefix, word v)
{
	word x = get_idx(prefix);
	word res = adc16_word(x, v, z80.f & FC);
	set_idx(prefix, res);
}

static void sbc_idx_std(int prefix, word v)
{
	word x = get_idx(prefix);
	word res = sbc16_word(x, v, z80.f & FC);
	set_idx(prefix, res);
}

static void sbc_hl_std(word v)
{
	sbc_idx_std(0, v);
}

static word addw_word(word x, word v)
{
	uint32_t r = (uint32_t)x + v;
	word res = (word)r;
	byte f = 0;
	if (res & 0x8000) f |= FS;
	if (res == 0) f |= FZ;
	if (((x & 0x0fff) + (v & 0x0fff)) > 0x0fff) f |= FH;
	if (((~(x ^ v)) & (x ^ res)) & 0x8000) f |= FPV;
	if (r > 0xffff) f |= FC;
	z80.f = f;
	return res;
}

static void addw16(word v)
{
	set_hl(addw_word(get_hl(), v));
}

static void addw_prefix(int prefix, word v)
{
	set_idx(prefix, addw_word(get_idx(prefix), v));
}

static void subw16(word v)
{
	word x = get_hl();
	word res = sbc16_word(x, v, 0);
	set_hl(res);
}

static void cpw16(word v)
{
	(void)sbc16_word(get_hl(), v, 0);
}

/* ------------------------------------------------------------------ */
/* multiply and divide                                                 */

static void mult8_s(byte src)
{
	int a = (int8_t)z80.a;
	int b = (int8_t)src;
	int p = a * b;
	word prod = (word)((uint16_t)p);
	byte f = z80.f & (byte)(FH | FN);
	if (p < -128 || p > 127) f |= FC;
	if (prod & 0x8000) f |= FS;
	if (prod == 0) f |= FZ;
	z80.f = f;
	set_hl(prod);
}

static void mult8_u(byte src)
{
	unsigned p = (unsigned)z80.a * src;
	byte f = z80.f & (byte)(FH | FN);
	if (p >= 0x100) f |= FC;
	if (p == 0) f |= FZ;
	z80.f = f;
	set_hl((word)p);
}

static void div8_s(byte src)
{
	int d = (int8_t)src;
	int dividend = (int16_t)get_hl();
	byte f = z80.f & (byte)(FH | FN | FC);
	if (d == 0) {
		f |= FZ | FPV;
		z80.f = f;
		request_divide_trap();
		return;
	}
	if (dividend == -32768 && d == -1) {
		f |= FPV;
		z80.f = f;
		request_divide_trap();
		return;
	}
	{
		int q = dividend / d;
		int r = dividend % d;
		if (q < -128 || q > 127) {
			f |= FPV;
			z80.f = f;
			request_divide_trap();
			return;
		}
		z80.a = (byte)q;
		z80.l = (byte)r;
		if (q & 0x80) f |= FS;
		if (q == 0) f |= FZ;
		z80.f = f;
	}
}

static void div8_u(byte src)
{
	unsigned d = src;
	unsigned dividend = get_hl();
	byte f = z80.f & (byte)(FH | FN | FC);
	if (d == 0) {
		f |= FZ | FPV;
		z80.f = f;
		request_divide_trap();
		return;
	}
	{
		unsigned q = dividend / d;
		unsigned r = dividend % d;
		if (q >= 256) {
			f |= FPV;
			z80.f = f;
			request_divide_trap();
			return;
		}
		z80.a = (byte)q;
		z80.l = (byte)r;
		if (q == 0) f |= FZ;
		z80.f = f;
	}
}

static void multw_s(word src)
{
	int32_t a = (int16_t)get_hl();
	int32_t b = (int16_t)src;
	int32_t p = a * b;
	uint32_t up = (uint32_t)p;
	byte f = z80.f & (byte)(FH | FN);
	if (p < -32768 || p > 32767) f |= FC;
	if (up & 0x80000000UL) f |= FS;
	if (up == 0) f |= FZ;
	z80.f = f;
	set_de((word)(up >> 16));
	set_hl((word)up);
}

static void multw_u(word src)
{
	uint32_t p = (uint32_t)get_hl() * (uint32_t)src;
	byte f = z80.f & (byte)(FH | FN);
	if (p >= 0x10000UL) f |= FC;
	if (p == 0) f |= FZ;
	z80.f = f;
	set_de((word)(p >> 16));
	set_hl((word)p);
}

static void divw_s(word src)
{
	int32_t dividend = (int32_t)(((uint32_t)get_de() << 16) | get_hl());
	int32_t d = (int16_t)src;
	byte f = z80.f & (byte)(FH | FN | FC);
	if (d == 0) {
		f |= FZ | FPV;
		z80.f = f;
		request_divide_trap();
		return;
	}
	if (dividend == (int32_t)0x80000000UL && d == -1) {
		f |= FPV;
		z80.f = f;
		request_divide_trap();
		return;
	}
	{
		int32_t q = dividend / d;
		int32_t r = dividend % d;
		if (q < -32768 || q > 32767) {
			f |= FPV;
			z80.f = f;
			request_divide_trap();
			return;
		}
		set_hl((word)q);
		set_de((word)r);
		if (q & 0x8000) f |= FS;
		if (q == 0) f |= FZ;
		z80.f = f;
	}
}

static void divw_u(word src)
{
	uint32_t dividend = ((uint32_t)get_de() << 16) | get_hl();
	uint32_t d = src;
	byte f = z80.f & (byte)(FH | FN | FC);
	if (d == 0) {
		f |= FZ | FPV;
		z80.f = f;
		request_divide_trap();
		return;
	}
	{
		uint32_t q = dividend / d;
		uint32_t r = dividend % d;
		if (q >= 0x10000UL) {
			f |= FPV;
			z80.f = f;
			request_divide_trap();
			return;
		}
		set_hl((word)q);
		set_de((word)r);
		if (q == 0) f |= FZ;
		z80.f = f;
	}
}

/* ------------------------------------------------------------------ */
/* addressing mode operand for byte operations                         */

typedef struct {
	int ismem;
	int isimm;
	int reg;
	int rx;
	word addr;
	byte imm;
} Op8;

/* field is the 3-bit register/mode field */
static Op8 fetch_op8(int prefix, int field, int fd7_imm)
{
	Op8 o;
	int16_t d;
	word w;

	memset(&o, 0, sizeof o);
	o.reg = -1;
	if (prefix == 0) {
		if (field == 6) {
			o.ismem = 1;
			o.addr = get_hl();
		} else {
			o.reg = field;
		}
		return o;
	}
	switch (field) {
	case 0:
		o.ismem = 1;
		d = (int16_t)fetch16();
		if (prefix == 1)
			o.addr = (word)(z80.sp + d);
		else
			o.addr = (word)(z80.pc + d);
		break;
	case 1:
		if (prefix == 1) {
			o.ismem = 1;
			o.addr = (word)(get_hl() + z80.ix);
		} else {
			o.ismem = 1;
			d = (int16_t)fetch16();
			o.addr = (word)(z80.ix + d);
		}
		break;
	case 2:
		if (prefix == 1) {
			o.ismem = 1;
			o.addr = (word)(get_hl() + z80.iy);
		} else {
			o.ismem = 1;
			d = (int16_t)fetch16();
			o.addr = (word)(z80.iy + d);
		}
		break;
	case 3:
		if (prefix == 1) {
			o.ismem = 1;
			o.addr = (word)(z80.ix + z80.iy);
		} else {
			o.ismem = 1;
			d = (int16_t)fetch16();
			o.addr = (word)(get_hl() + d);
		}
		break;
	case 4:
		o.reg = 4;
		o.rx = prefix;
		break;
	case 5:
		o.reg = 5;
		o.rx = prefix;
		break;
	case 6:
		o.ismem = 1;
		d = (int8_t)fetch8();
		o.addr = (word)((prefix == 1 ? z80.ix : z80.iy) + d);
		break;
	case 7:
		if (fd7_imm && prefix == 2) {
			o.isimm = 1;
			o.imm = fetch8();
		} else {
			o.ismem = 1;
			w = fetch16();
			o.addr = w;
		}
		break;
	}
	return o;
}

static byte read_op8(Op8 *o)
{
	if (o->isimm) return o->imm;
	if (o->ismem) return rd8(o->addr);
	return z280_r8(&z80, o->reg, o->rx);
}

static void write_op8(Op8 *o, byte v)
{
	if (o->isimm) return;
	if (o->ismem) { wr8(o->addr, v); return; }
	z280_w8(&z80, o->reg, o->rx, v);
}

/* ------------------------------------------------------------------ */
/* CB prefix                                                           */

static void exec_cb_plain(byte cb)
{
	int x = (cb >> 6) & 3;
	int y = (cb >> 3) & 7;
	int z = cb & 7;
	byte v, r;

	if (z == 6) {
		v = rd8(get_hl());
	} else {
		v = z280_r8(&z80, z, 0);
	}

	if (x == 0) {
		if (y == 6) {			/* TSET */
			if (v & 0x80) z80.f |= FS;
			else z80.f &= (byte)~FS;
			if (z == 6) wr8(get_hl(), 0xff);
			else z280_w8(&z80, z, 0, 0xff);
			return;
		}
		{
			byte c;
			switch (y) {
			case 0: c = (byte)(v >> 7); r = (byte)((v << 1) | c); break;
			case 1: c = (byte)(v & 1); r = (byte)((v >> 1) | (c << 7)); break;
			case 2: c = (byte)(v >> 7); r = (byte)((v << 1) | (z80.f & FC)); break;
			case 3: c = (byte)(v & 1); r = (byte)((v >> 1) | ((z80.f & FC) << 7)); break;
			case 4: c = (byte)(v >> 7); r = (byte)(v << 1); break;
			case 5: c = (byte)(v & 1); r = (byte)((v >> 1) | (v & 0x80)); break;
			case 7: c = (byte)(v & 1); r = (byte)(v >> 1); break;
			default: c = 0; r = v; break;
			}
			flags_szp(r);
			if (c) z80.f |= FC;
			if (z == 6) wr8(get_hl(), r);
			else z280_w8(&z80, z, 0, r);
		}
		return;
	}
	if (x == 1) {
		byte f = (byte)(z80.f & (byte)~(FZ | FH | FN));
		if (!(v & (1 << y))) f |= FZ;
		f |= FH;
		z80.f = f;
		return;
	}
	/* RES or SET */
	if (x == 2)
		r = (byte)(v & ~(1 << y));
	else
		r = (byte)(v | (1 << y));
	if (z == 6) wr8(get_hl(), r);
	else z280_w8(&z80, z, 0, r);
}

static void exec_cb_indexed(int prefix, word addr)
{
	byte cb = fetch8();
	int x = (cb >> 6) & 3;
	int y = (cb >> 3) & 7;
	int z = cb & 7;
	byte v = rd8(addr);
	byte r;
	byte c;

	if (x == 0) {
		if (y == 6) {			/* TSET */
			if (v & 0x80) z80.f |= FS;
			else z80.f &= (byte)~FS;
			wr8(addr, 0xff);
			if (z != 6) z280_w8(&z80, z, 0, 0xff);
			return;
		}
		switch (y) {
		case 0: c = (byte)(v >> 7); r = (byte)((v << 1) | c); break;
		case 1: c = (byte)(v & 1); r = (byte)((v >> 1) | (c << 7)); break;
		case 2: c = (byte)(v >> 7); r = (byte)((v << 1) | (z80.f & FC)); break;
		case 3: c = (byte)(v & 1); r = (byte)((v >> 1) | ((z80.f & FC) << 7)); break;
		case 4: c = (byte)(v >> 7); r = (byte)(v << 1); break;
		case 5: c = (byte)(v & 1); r = (byte)((v >> 1) | (v & 0x80)); break;
		case 7: c = (byte)(v & 1); r = (byte)(v >> 1); break;
		default: c = 0; r = v; break;
		}
		flags_szp(r);
		if (c) z80.f |= FC;
		wr8(addr, r);
		if (z != 6) z280_w8(&z80, z, 0, r);
		return;
	}
	if (x == 1) {
		byte f = (byte)(z80.f & (byte)~(FZ | FH | FN));
		if (!(v & (1 << y))) f |= FZ;
		f |= FH;
		z80.f = f;
		return;
	}
	if (x == 2)
		r = (byte)(v & ~(1 << y));
	else
		r = (byte)(v | (1 << y));
	wr8(addr, r);
	if (z != 6) z280_w8(&z80, z, 0, r);
	(void)prefix;
}

/* ------------------------------------------------------------------ */
/* block instructions                                                  */

static void do_ldx(int dir, int repeat)
{
	word bc = get_bc();
	word hl = get_hl();
	word de = get_de();
	byte f;

	do {
		byte v = rd8(hl);
		wr8(de, v);
		hl = (word)(hl + dir);
		de = (word)(de + dir);
		bc = (word)(bc - 1);
	} while (repeat && bc != 0);

	set_hl(hl);
	set_de(de);
	set_bc(bc);
	f = (byte)(z80.f & (byte)~(FH | FPV | FN));
	if (!repeat && bc != 0) f |= FPV;
	z80.f = f;
}

static void do_cpx(int dir, int repeat)
{
	word bc = get_bc();
	word hl = get_hl();

	do {
		byte v = rd8(hl);
		byte res;
		byte f;
		int diff;

		hl = (word)(hl + dir);
		diff = (int)z80.a - (int)v;
		res = (byte)diff;
		bc = (word)(bc - 1);
		f = (byte)((z80.f & FC) | FN);
		if (res & 0x80) f |= FS;
		if (res == 0) f |= FZ;
		if (((int)(z80.a & 0x0f) - (int)(v & 0x0f)) < 0) f |= FH;
		if (bc != 0) f |= FPV;
		z80.f = f;
	} while (repeat && bc != 0 && !(z80.f & FZ));

	set_hl(hl);
	set_bc(bc);
}

static void do_io_block(int dir, int word_io, int is_out, int repeat)
{
	byte b = z80.b;
	word hl = get_hl();
	byte c = z80.c;

	if (io_priv_trapped())
		return;

	do {
		word port = (word)(((word)b << 8) | c);
		if (!is_out) {
			if (word_io) {
				word v = io_in16(port);
				wr8(hl, (byte)(v & 0xff));
				wr8((word)(hl + 1), (byte)(v >> 8));
				hl = (word)(hl + (dir * 2));
			} else {
				wr8(hl, io_in8(port));
				hl = (word)(hl + dir);
			}
		} else {
			if (word_io) {
				word v = (word)(rd8(hl) |
				    ((word)rd8((word)(hl + 1)) << 8));
				io_out16(port, v);
				hl = (word)(hl + (dir * 2));
			} else {
				io_out8(port, rd8(hl));
				hl = (word)(hl + dir);
			}
		}
		b = (byte)(b - 1);
	} while (repeat && b != 0 && !trap_req);

	z80.b = b;
	set_hl(hl);
	z80.f &= (byte)~(FZ | FN);
	z80.f |= FN;
	if (b == 0) z80.f |= FZ;
}

/* ------------------------------------------------------------------ */
/* ED prefix, no DD/FD prefix                                          */

static void exec_ed_plain(void)
{
	byte op = fetch8();

	if (op < 0x40) {
		int lo = op & 7;
		int idx = (op >> 3) & 7;
		if (lo == 2 || lo == 4 || lo == 3 || lo == 5) {
			word addr = 0;
			int16_t d;
			switch (idx) {
			case 0:
				d = (int16_t)fetch16();
				addr = (word)(z80.sp + d);
				break;
			case 1:
				addr = (word)(get_hl() + z80.ix);
				break;
			case 2:
				addr = (word)(get_hl() + z80.iy);
				break;
			case 3:
				addr = (word)(z80.ix + z80.iy);
				break;
			case 4:
				d = (int16_t)fetch16();
				addr = (word)(z80.pc + d);
				break;
			case 5:
				d = (int16_t)fetch16();
				addr = (word)(z80.ix + d);
				break;
			case 6:
				d = (int16_t)fetch16();
				addr = (word)(z80.iy + d);
				break;
			case 7:
				d = (int16_t)fetch16();
				addr = (word)(get_hl() + d);
				break;
			}
			if (lo == 2) {			/* LDA HL,src */
				set_hl(addr);
			} else if (lo == 4) {		/* LD HL,(src) */
				set_hl(rd16(addr));
			} else if (lo == 3) {		/* LD (src),A */
				wr8(addr, z80.a);
			} else {			/* LD (src),HL */
				wr16(addr, get_hl());
			}
			return;
		}
		if (lo == 6) {
			int rr = (op >> 4) & 3;
			if ((op & 0x08) == 0) {
				/* ED 06/16/26/36: LD RR,(HL) */
				set_rr(rr, rd16(get_hl()));
			} else {
				/* ED 0E/1E/2E/3E: LD (HL),RR */
				wr16(get_hl(), get_rr(rr));
			}
			return;
		}
		if (lo == 7) {
			int field = (op >> 3) & 7;
			byte v;
			if (field == 6) {
				word a = get_hl();
				v = rd8(a);
				wr8(a, z80.a);
			} else {
				v = z280_r8(&z80, field, 0);
				z280_w8(&z80, field, 0, z80.a);
			}
			z80.a = v;
			return;
		}
		return;
	}

	if (op >= 0x80 && op < 0xC0) {
		switch (op) {
		case 0x82: do_io_block(1, 1, 0, 0); return;	/* INIW */
		case 0x83: do_io_block(1, 1, 1, 0); return;	/* OUTIW */
		case 0x8A: do_io_block(-1, 1, 0, 0); return;	/* INDW */
		case 0x8B: do_io_block(-1, 1, 1, 0); return;	/* OUTDW */
		case 0x92: do_io_block(1, 1, 0, 1); return;	/* INIRW */
		case 0x93: do_io_block(1, 1, 1, 1); return;	/* OTIRW */
		case 0x9A: do_io_block(-1, 1, 0, 1); return;	/* INDRW */
		case 0x9B: do_io_block(-1, 1, 1, 1); return;	/* OTDRW */
		case 0x86: {					/* LDUD A,(HL) */
			if (need_system()) return;
			z80.a = read8_mode(get_hl(), 1, 0);
			z80.f &= (byte)~FC;
			return;
		}
		case 0x8E: {					/* LDUD (HL),A */
			if (need_system()) return;
			write8_mode(get_hl(), 1, 0, z80.a);
			z80.f &= (byte)~FC;
			return;
		}
		case 0x96: {					/* LDUP A,(HL) */
			if (need_system()) return;
			z80.a = read8_mode(get_hl(), 1, 1);
			z80.f &= (byte)~FC;
			return;
		}
		case 0x9E: {					/* LDUP (HL),A */
			if (need_system()) return;
			write8_mode(get_hl(), 1, 1, z80.a);
			z80.f &= (byte)~FC;
			return;
		}
		case 0x87:					/* LDCTL HL,USP */
			if (need_system()) return;
			set_hl(usp_get());
			return;
		case 0x8F:					/* LDCTL USP,HL */
			if (need_system()) return;
			usp_set(get_hl());
			return;
		case 0xA0: do_ldx(1, 0); return;		/* LDI */
		case 0xA8: do_ldx(-1, 0); return;		/* LDD */
		case 0xB0: do_ldx(1, 1); return;		/* LDIR */
		case 0xB8: do_ldx(-1, 1); return;		/* LDDR */
		case 0xA1: do_cpx(1, 0); return;		/* CPI */
		case 0xA9: do_cpx(-1, 0); return;		/* CPD */
		case 0xB1: do_cpx(1, 1); return;		/* CPIR */
		case 0xB9: do_cpx(-1, 1); return;		/* CPDR */
		case 0xA2: do_io_block(1, 0, 0, 0); return;	/* INI */
		case 0xAA: do_io_block(-1, 0, 0, 0); return;	/* IND */
		case 0xB2: do_io_block(1, 0, 0, 1); return;	/* INIR */
		case 0xBA: do_io_block(-1, 0, 0, 1); return;	/* INDR */
		case 0xA3: do_io_block(1, 0, 1, 0); return;	/* OUTI */
		case 0xAB: do_io_block(-1, 0, 1, 0); return;	/* OUTD */
		case 0xB3: do_io_block(1, 0, 1, 1); return;	/* OTIR */
		case 0xBB: do_io_block(-1, 0, 1, 1); return;	/* OTDR */
		case 0xB7: {					/* INW HL,(C) */
			if (io_priv_trapped()) return;
			set_hl(io_in16(get_bc()));
			return;
		}
		case 0xBF: {					/* OUTW (C),HL */
			if (io_priv_trapped()) return;
			io_out16(get_bc(), get_hl());
			return;
		}
		default:
			return;
		}
	}

	if (op >= 0x40 && op < 0x80) {
		/* Z280 specials in this range */
		if (op == 0x44 || op == 0x54 || op == 0x5C ||
		    op == 0x74 || op == 0x7C) {
			z80.a = neg8_val(z80.a);
			return;
		}
		if (op == 0x4C) {				/* NEG HL */
			word x = get_hl();
			word r = (word)(0 - x);
			byte f = FN;
			if (r & 0x8000) f |= FS;
			if (r == 0) f |= FZ;
			if (x & 0x0fff) f |= FH;
			if (x == 0x8000) f |= FPV;
			if (x != 0) f |= FC;
			z80.f = f;
			set_hl(r);
			return;
		}
		if (op == 0x64) {				/* EXTS A */
			set_hl((word)((int16_t)(int8_t)z80.a));
			return;
		}
		if (op == 0x6C) {				/* EXTS HL */
			set_de((get_hl() & 0x8000) ? 0xffff : 0x0000);
			return;
		}
		if (op == 0x55) {				/* RETIL */
			word msr, npc;
			if (need_system()) return;
			msr = rd16(z80.sp);
			npc = rd16((word)(z80.sp + 2));
			z80.sp = (word)(z80.sp + 4);
			msr_set(msr);
			z80.pc = npc;
			return;
		}
		if (op == 0x65) return;				/* PCACHE */
		if (op == 0x6D) {				/* ADD HL,A */
			word v = (word)(int16_t)(int8_t)z80.a;
			addw_prefix(0, v);
			return;
		}
		if (op == 0x45 || op == 0x4D || op == 0x5D ||
		    op == 0x75 || op == 0x7D) {
			if (need_system()) return;
			z80.pc = pop16();
			return;
		}
		if (op == 0x46) { if (!need_system()) z80.im = 0; return; }
		if (op == 0x56) { if (!need_system()) z80.im = 1; return; }
		if (op == 0x5E) { if (!need_system()) z80.im = 2; return; }
		if (op == 0x4E) { if (!need_system()) z80.im = 3; return; }
		if (op == 0x47) { if (!need_system()) z80.i = z80.a; return; }
		if (op == 0x4F) { if (!need_system()) z80.r = z80.a; return; }
		if (op == 0x57 || op == 0x5F) {
			byte v = (op == 0x57) ? z80.i : z80.r;
			byte f = (byte)(z80.f & FC);
			if (v & 0x80) f |= FS;
			if (v == 0) f |= FZ;
			if (z80.iff2) f |= FPV;
			z80.f = f;
			z80.a = v;
			return;
		}
		if (op == 0x67 || op == 0x6F) {		/* RRD / RLD */
			word a = get_hl();
			byte m = rd8(a);
			byte olda = z80.a;
			byte na, nm;
			if (op == 0x67) {
				na = (byte)((olda & 0xf0) | (m & 0x0f));
				nm = (byte)((m >> 4) | ((olda & 0x0f) << 4));
			} else {
				na = (byte)((olda & 0xf0) | (m >> 4));
				nm = (byte)((m << 4) | (olda & 0x0f));
			}
			wr8(a, nm);
			z80.a = na;
			flags_szp(na);
			return;
		}
		if (op == 0x66) {				/* LDCTL HL,(C) */
			if (need_system()) return;
			set_hl(ctl_read(z80.c));
			return;
		}
		if (op == 0x6E) {				/* LDCTL (C),HL */
			if (need_system()) return;
			ctl_write(z80.c, get_hl());
			return;
		}
		if (op == 0x70) {				/* TSTI (C) */
			byte v;
			byte f;
			if (io_priv_trapped()) return;
			v = io_in8(get_bc());
			f = (byte)(z80.f & FC);
			if (v & 0x80) f |= FS;
			if (v == 0) f |= FZ;
			if (parity_even(v)) f |= FPV;
			z80.f = f;
			return;
		}
		if (op == 0x71) {				/* SC nn */
			word nn = fetch16();
			take_trap(TV_SYSCALL, z80.pc, 1, nn, 0);
			return;
		}
		if (op == 0x77 || op == 0x7E) {		/* DI mask */
			byte mask;
			if (need_system()) return;
			mask = fetch8();
			msr_set((word)(msr_get() & ~(mask & MSR_E)));
			return;
		}
		if (op == 0x7F) {				/* EI mask */
			byte mask;
			if (need_system()) return;
			mask = fetch8();
			msr_set((word)(msr_get() | (mask & MSR_E)));
			return;
		}
		if ((op & 7) == 0) {				/* IN R,(C), field != 6 */
			int field = (op >> 3) & 7;
			byte v;
			byte f;
			if (io_priv_trapped()) return;
			v = io_in8(get_bc());
			f = (byte)(z80.f & FC);
			if (v & 0x80) f |= FS;
			if (v == 0) f |= FZ;
			if (parity_even(v)) f |= FPV;
			z80.f = f;
			if (field == 7) z80.a = v;
			else z280_w8(&z80, field, 0, v);
			return;
		}
		if ((op & 7) == 1) {				/* OUT (C),R */
			int field = (op >> 3) & 7;
			byte v;
			if (io_priv_trapped()) return;
			v = (field == 6) ? 0 : z280_r8(&z80, field, 0);
			if (field == 7) v = z80.a;
			io_out8(get_bc(), v);
			return;
		}
		if ((op & 0x0f) == 0x02 && op >= 0x42 && op <= 0x72) {
			int rr = (op >> 4) & 3;
			sbc_hl_std(get_rr(rr));
			return;
		}
		if ((op & 0x0f) == 0x0a && op >= 0x4a && op <= 0x7a) {
			int rr = (op >> 4) & 3;
			adc_hl_std(0, get_rr(rr));
			return;
		}
		if ((op & 0x0f) == 0x03 && op >= 0x43 && op <= 0x73) {
			int rr = (op >> 4) & 3;
			word a = fetch16();
			wr16(a, get_rr(rr));
			return;
		}
		if ((op & 0x0f) == 0x0b && op >= 0x4b && op <= 0x7b) {
			int rr = (op >> 4) & 3;
			word a = fetch16();
			set_rr(rr, rd16(a));
			return;
		}
		return;
	}

	if (op == 0xef) {				/* EX H,L */
		byte t = z80.h;
		z80.h = z80.l;
		z80.l = t;
		return;
	}
	if (op >= 0xC0) {
		int lo = op & 7;
		if (lo == 0 || lo == 1 || lo == 4 || lo == 5) {
			int field = (op >> 3) & 7;
			byte v;
			Op8 o = fetch_op8(0, field, 0);
			v = read_op8(&o);
			if (lo == 0) mult8_s(v);
			else if (lo == 1) mult8_u(v);
			else if (lo == 4) div8_s(v);
			else div8_u(v);
			return;
		}
		if (lo == 2 || lo == 3 || lo == 6 || lo == 7) {
			int pair = (op >> 4) & 3;
			int odd = (op & 0x08) != 0;
			word v = get_rr(pair);
			switch (lo) {
			case 2:
				if (!odd) multw_s(v); else divw_s(v);
				break;
			case 3:
				if (!odd) multw_u(v); else divw_u(v);
				break;
			case 6:
				if (!odd) addw16(v); else subw16(v);
				break;
			case 7:
				if (!odd) cpw16(v);
				break;
			}
			return;
		}
	}
}

/* ------------------------------------------------------------------ */
/* ED prefix with DD/FD prefix                                         */

static void exec_ed_prefixed(int prefix, byte op)
{
	/* low < 0x40: word loads/stores, LDA, EX A,src */
	if (op < 0x40) {
		int lo = op & 7;
		int idx = (op >> 3) & 7;
		if (lo == 7) {				/* EX A,src */
			Op8 o = fetch_op8(prefix, idx, 0);
			byte v = read_op8(&o);
			write_op8(&o, z80.a);
			z80.a = v;
			return;
		}
		if (lo == 2 || lo == 4 || lo == 3 || lo == 5) {
			word addr = 0;
			int16_t d;
			switch (idx) {
			case 0:
				d = (int16_t)fetch16();
				addr = (word)(z80.sp + d);
				break;
			case 1: addr = (word)(get_hl() + z80.ix); break;
			case 2: addr = (word)(get_hl() + z80.iy); break;
			case 3: addr = (word)(z80.ix + z80.iy); break;
			case 4:
				d = (int16_t)fetch16();
				addr = (word)(z80.pc + d);
				break;
			case 5:
				d = (int16_t)fetch16();
				addr = (word)(z80.ix + d);
				break;
			case 6:
				d = (int16_t)fetch16();
				addr = (word)(z80.iy + d);
				break;
			case 7:
				d = (int16_t)fetch16();
				addr = (word)(get_hl() + d);
				break;
			}
			if (lo == 2) {			/* LDA */
				set_idx(prefix, addr);
			} else if (lo == 4) {		/* LD dst,(src) */
				set_idx(prefix, rd16(addr));
			} else if (lo == 3) {		/* LD (src),A */
				wr8(addr, z80.a);
			} else {
				wr16(addr, get_idx(prefix));
			}
			return;
		}
		if (lo == 6) {
			int rr = (op >> 4) & 3;
			int8_t d = (int8_t)fetch8();
			word addr = (word)((prefix == 1 ? z80.ix : z80.iy) + d);
			if ((op & 0x08) == 0)
				set_rr(rr, rd16(addr));
			else
				wr16(addr, get_rr(rr));
			return;
		}
		return;
	}

	if (op >= 0x40 && op < 0x80) {
		if (op == 0x6D) {			/* ADD IX/IY,A */
			word v = (word)(int16_t)(int8_t)z80.a;
			addw_prefix(prefix, v);
			return;
		}
		if (op == 0x66) {			/* LDCTL dst,(C) */
			if (need_system()) return;
			set_idx(prefix, ctl_read(z80.c));
			return;
		}
		if (op == 0x6E) {			/* LDCTL (C),src */
			if (need_system()) return;
			ctl_write(z80.c, get_idx(prefix));
			return;
		}
		if ((op & 0x0f) == 0x0a && op >= 0x4a && op <= 0x7a) {
			int rr = (op >> 4) & 3;
			word v = (rr == 2) ? get_idx(prefix) : get_rr(rr);
			adc_hl_std(prefix, v);
			return;
		}
		if ((op & 0x0f) == 0x02 && op >= 0x42 && op <= 0x72) {
			int rr = (op >> 4) & 3;
			word v = (rr == 2) ? get_idx(prefix) : get_rr(rr);
			sbc_idx_std(prefix, v);
			return;
		}
		if ((op & 7) == 0) {			/* IN dst,(C) */
			int field = (op >> 3) & 7;
			Op8 o = fetch_op8(prefix, field, 0);
			byte v;
			byte f;
			if (io_priv_trapped()) return;
			v = io_in8(get_bc());
			f = (byte)(z80.f & FC);
			if (v & 0x80) f |= FS;
			if (v == 0) f |= FZ;
			if (parity_even(v)) f |= FPV;
			z80.f = f;
			write_op8(&o, v);
			return;
		}
		if ((op & 7) == 1) {			/* OUT (C),src */
			int field = (op >> 3) & 7;
			Op8 o = fetch_op8(prefix, field, 0);
			byte v;
			if (io_priv_trapped()) return;
			v = read_op8(&o);
			io_out8(get_bc(), v);
			return;
		}
		return;
	}

	if (op >= 0x80 && op < 0xC0) {
		if (op == 0x87) {			/* LDCTL dst,USP */
			if (need_system()) return;
			set_idx(prefix, usp_get());
			return;
		}
		if (op == 0x8F) {			/* LDCTL USP,src */
			if (need_system()) return;
			usp_set(get_idx(prefix));
			return;
		}
		if (op == 0x86 || op == 0x96) {		/* LDUD/LDUP A,(XY+d) */
			int8_t d = (int8_t)fetch8();
			word addr = (word)((prefix == 1 ? z80.ix : z80.iy) + d);
			if (need_system()) return;
			z80.a = read8_mode(addr, 1, op == 0x96);
			z80.f &= (byte)~FC;
			return;
		}
		if (op == 0x8E || op == 0x9E) {		/* LDUD/LDUP (XY+d),A */
			int8_t d = (int8_t)fetch8();
			word addr = (word)((prefix == 1 ? z80.ix : z80.iy) + d);
			if (need_system()) return;
			write8_mode(addr, 1, op == 0x9E, z80.a);
			z80.f &= (byte)~FC;
			return;
		}
		return;
	}

	if (op == 0xef) {				/* EX H,L */
		byte t = z80.h;
		z80.h = z80.l;
		z80.l = t;
		return;
	}
	if (op >= 0xC0) {
		int lo = op & 7;
		if (lo == 0 || lo == 1 || lo == 4 || lo == 5) {
			int field = (op >> 3) & 7;
			Op8 o = fetch_op8(prefix, field, 1);
			byte v = read_op8(&o);
			if (lo == 0) mult8_s(v);
			else if (lo == 1) mult8_u(v);
			else if (lo == 4) div8_s(v);
			else div8_u(v);
			return;
		}
		if (lo == 2 || lo == 3 || lo == 6 || lo == 7) {
			int mode = (op >> 4) & 3;
			int odd = (op & 0x08) != 0;
			word src = 0;
			if (prefix == 1) {
				switch (mode) {
				case 0: src = rd16(get_hl()); break;
				case 1: src = rd16(fetch16()); break;
				case 2: src = z80.ix; break;
				case 3: {
					int16_t d = (int16_t)fetch16();
					src = rd16((word)(z80.pc + d));
					break;
				}
				}
			} else {
				int16_t d;
				switch (mode) {
				case 0:
					d = (int16_t)fetch16();
					src = rd16((word)(z80.ix + d));
					break;
				case 1:
					d = (int16_t)fetch16();
					src = rd16((word)(z80.iy + d));
					break;
				case 2: src = z80.iy; break;
				case 3: src = fetch16(); break;
				}
			}
			switch (lo) {
			case 2:
				if (!odd) multw_s(src); else divw_s(src);
				break;
			case 3:
				if (!odd) multw_u(src); else divw_u(src);
				break;
			case 6:
				if (!odd) addw16(src); else subw16(src);
				break;
			case 7:
				if (!odd) cpw16(src);
				break;
			}
			return;
		}
	}
}

/* ------------------------------------------------------------------ */
/* DD/FD prefixed base opcodes                                         */

static void
do_halt(void)
{
	if (msr_get() & MSR_BH) {
		request_abort_trap(TV_BREAK);
		return;
	}
	if (in_user_mode()) {
		request_abort_trap(TV_PRIV);
		return;
	}
	z80.pc = (word)(z80.pc - 1);
	status |= S_HLTA;
}

static void exec_prefixed(int prefix, byte op)
{
	/* HALT */
	if (op == 0x76) {
		do_halt();
		return;
	}

	if (op < 0x40) {
		int lo = op & 7;
		if (lo == 4 || lo == 5) {		/* INC/DEC byte mode */
			int field = (op >> 3) & 7;
			Op8 o = fetch_op8(prefix, field, 0);
			byte v = read_op8(&o);
			v = (lo == 4) ? inc8_val(v) : dec8_val(v);
			write_op8(&o, v);
			return;
		}
		if (lo == 6) {				/* LD dst,n */
			int field = (op >> 3) & 7;
			if (prefix == 2 && field == 0) {
				int16_t d = (int16_t)fetch16();
				byte imm = fetch8();
				word addr = (word)(z80.pc + d);
				wr8(addr, imm);
				return;
			}
			{
				Op8 o = fetch_op8(prefix, field, 0);
				byte imm = fetch8();
				write_op8(&o, imm);
			}
			return;
		}
		switch (op) {
		case 0x01: set_rr(0, fetch16()); return;
		case 0x11: set_rr(1, fetch16()); return;
		case 0x21: set_idx(prefix, fetch16()); return;
		case 0x31: z80.sp = fetch16(); return;
		case 0x02: wr8(get_bc(), z80.a); return;
		case 0x0A: z80.a = rd8(get_bc()); return;
		case 0x12: wr8(get_de(), z80.a); return;
		case 0x1A: z80.a = rd8(get_de()); return;
		case 0x22: { word a = fetch16(); wr16(a, get_idx(prefix)); return; }
		case 0x2A: { word a = fetch16(); set_idx(prefix, rd16(a)); return; }
		case 0x32: { word a = fetch16(); wr8(a, z80.a); return; }
		case 0x3A: { word a = fetch16(); z80.a = rd8(a); return; }
		case 0x07: {
			byte c = (byte)(z80.a >> 7);
			z80.a = (byte)((z80.a << 1) | c);
			z80.f = (byte)((z80.f & ~(FH | FN | FC)) | (c ? FC : 0));
			return;
		}
		case 0x0F: {
			byte c = (byte)(z80.a & 1);
			z80.a = (byte)((z80.a >> 1) | (c << 7));
			z80.f = (byte)((z80.f & ~(FH | FN | FC)) | (c ? FC : 0));
			return;
		}
		case 0x17: {
			byte c = (byte)(z80.a >> 7);
			z80.a = (byte)((z80.a << 1) | (z80.f & FC));
			z80.f = (byte)((z80.f & ~(FH | FN | FC)) | (c ? FC : 0));
			return;
		}
		case 0x1F: {
			byte c = (byte)(z80.a & 1);
			z80.a = (byte)((z80.a >> 1) | ((z80.f & FC) << 7));
			z80.f = (byte)((z80.f & ~(FH | FN | FC)) | (c ? FC : 0));
			return;
		}
		case 0x27: daa(); return;
		case 0x2F:
			z80.a = (byte)~z80.a;
			z80.f = (byte)((z80.f & ~(FN | FH)) | FN | FH);
			return;
		case 0x37:
			z80.f = (byte)((z80.f & ~(FH | FN)) | FC);
			return;
		case 0x3F: {
			byte c = (byte)(z80.f & FC);
			z80.f = (byte)((z80.f & ~(FH | FC | FN)) |
				       (c ? 0 : FC) | (c ? FH : 0));
			return;
		}
		case 0x08: {
			byte t;
			t = z80.a; z80.a = z80.a_; z80.a_ = t;
			t = z80.f; z80.f = z80.f_; z80.f_ = t;
			return;
		}
		case 0x10: {
			int8_t d = (int8_t)fetch8();
			z80.b = (byte)(z80.b - 1);
			if (z80.b) z80.pc = (word)(z80.pc + d);
			return;
		}
		case 0x18: {
			int8_t d = (int8_t)fetch8();
			z80.pc = (word)(z80.pc + d);
			return;
		}
		case 0x20: case 0x28: case 0x30: case 0x38: {
			int8_t d = (int8_t)fetch8();
			if (cond((op - 0x20) >> 3))
				z80.pc = (word)(z80.pc + d);
			return;
		}
		case 0x03: case 0x0B: case 0x13:
		case 0x1B: case 0x23: case 0x2B:
		case 0x33: case 0x3B: {
			int inc = (op & 0x08) == 0;
			if (op == 0x23) {
				set_idx(prefix, (word)(get_idx(prefix) + 1));
				return;
			}
			if (op == 0x2B) {
				set_idx(prefix, (word)(get_idx(prefix) - 1));
				return;
			}
			{
				word addr = 0;
				int16_t d;
				if (prefix == 1) {
					if (op == 0x03 || op == 0x0B)
						addr = get_hl();
					else if (op == 0x13 || op == 0x1B)
						addr = fetch16();
					else {
						d = (int16_t)fetch16();
						addr = (word)(z80.pc + d);
					}
				} else {
					if (op == 0x03 || op == 0x0B) {
						d = (int16_t)fetch16();
						addr = (word)(z80.ix + d);
					} else if (op == 0x13 || op == 0x1B) {
						d = (int16_t)fetch16();
						addr = (word)(z80.iy + d);
					} else {
						return;
					}
				}
				{
					word v = rd16(addr);
					v = (word)(v + (inc ? 1 : -1));
					wr16(addr, v);
				}
				return;
			}
		}
		case 0x09: case 0x19: case 0x29: case 0x39: {
			word v;
			if (op == 0x09) v = get_bc();
			else if (op == 0x19) v = get_de();
			else if (op == 0x29) v = get_idx(prefix);
			else v = z80.sp;
			add_hl_std(prefix, v);
			return;
		}
		default:
			return;
		}
	}

	if (op >= 0x40 && op <= 0x7F) {
		if (op >= 0x78) {			/* LD A,src extension */
			Op8 o = fetch_op8(prefix, op & 7, 0);
			z80.a = read_op8(&o);
			return;
		}
		if (op >= 0x70) {			/* LD (XY+d),R */
			int8_t d = (int8_t)fetch8();
			word addr = (word)((prefix == 1 ? z80.ix : z80.iy) + d);
			int src = op & 7;
			byte v;
			if (src == 4) v = z80.h;
			else if (src == 5) v = z80.l;
			else v = z280_r8(&z80, src, 0);
			wr8(addr, v);
			return;
		}
		if (op >= 0x40) {			/* LD r,r' / (IX+d) */
			int dst = (op >> 3) & 7;
			int src = op & 7;
			if (src == 6) {
				int8_t d = (int8_t)fetch8();
				word addr = (word)((prefix == 1 ? z80.ix : z80.iy) + d);
				byte v = rd8(addr);
				if (dst == 4) z80.h = v;
				else if (dst == 5) z80.l = v;
				else z280_w8(&z80, dst, 0, v);
				return;
			}
			if (dst == 6) {
				int8_t d = (int8_t)fetch8();
				word addr = (word)((prefix == 1 ? z80.ix : z80.iy) + d);
				byte v;
				if (src == 4) v = z80.h;
				else if (src == 5) v = z80.l;
				else v = z280_r8(&z80, src, 0);
				wr8(addr, v);
				return;
			}
			{
				byte v = z280_r8(&z80, src, prefix);
				z280_w8(&z80, dst, prefix, v);
			}
			return;
		}
	}

	if (op >= 0x80 && op <= 0xBF) {
		Op8 o = fetch_op8(prefix, op & 7, 0);
		byte v = read_op8(&o);
		switch ((op >> 3) & 7) {
		case 0: add8(v); break;
		case 1: adc8(v); break;
		case 2: sub8(v); break;
		case 3: sbc8(v); break;
		case 4: and8(v); break;
		case 5: xor8(v); break;
		case 6: or8(v); break;
		case 7: cp8(v); break;
		}
		return;
	}

	/* 0xC0..0xFF */
	switch (op) {
	case 0xC1: {					/* POP (HL) */
		word v = pop16();
		wr16(get_hl(), v);
		return;
	}
	case 0xC5: {					/* PUSH (HL) */
		word v = rd16(get_hl());
		push16(v);
		return;
	}
	case 0xE1:
		if (prefix == 1) z80.ix = pop16();
		else z80.iy = pop16();
		return;
	case 0xE5:
		if (prefix == 1) push16(z80.ix);
		else push16(z80.iy);
		return;
	case 0xD1:
		if (prefix == 1) {
			word a = fetch16();
			word v = pop16();
			wr16(a, v);
		} else {
			set_de(pop16());
		}
		return;
	case 0xD5:
		if (prefix == 1) {
			word a = fetch16();
			word v = rd16(a);
			push16(v);
		} else {
			push16(get_de());
		}
		return;
	case 0xF1:
		if (prefix == 1) {
			int16_t d = (int16_t)fetch16();
			word a = (word)(z80.pc + d);
			word v = pop16();
			wr16(a, v);
		} else {
			set_af(pop16());
		}
		return;
	case 0xF5:
		if (prefix == 1) {
			int16_t d = (int16_t)fetch16();
			word a = (word)(z80.pc + d);
			word v = rd16(a);
			push16(v);
		} else {
			word v = fetch16();
			push16(v);
		}
		return;
	case 0xE3: {					/* EX (SP),HL/IX/IY */
		word v = rd16(z80.sp);
		word w = get_idx(prefix);
		wr16(z80.sp, w);
		set_idx(prefix, v);
		return;
	}
	case 0xE9:					/* JP (HL/IX/IY) */
		z80.pc = get_idx(prefix);
		return;
	case 0xEB: {					/* EX IX/IY,HL */
		word h = get_hl();
		word x = get_idx(prefix);
		set_hl(x);
		set_idx(prefix, h);
		return;
	}
	case 0xF9:					/* LD SP,HL/IX/IY */
		z80.sp = get_idx(prefix);
		return;
	case 0xF3:
		if (need_system()) return;
		msr_set((word)(msr_get() & ~MSR_E));
		return;
	case 0xFB:
		if (need_system()) return;
		msr_set((word)(msr_get() | 0x7f));
		return;
	case 0xD9: {					/* EXX */
		byte t;
		t = z80.b; z80.b = z80.b_; z80.b_ = t;
		t = z80.c; z80.c = z80.c_; z80.c_ = t;
		t = z80.d; z80.d = z80.d_; z80.d_ = t;
		t = z80.e; z80.e = z80.e_; z80.e_ = t;
		t = z80.h; z80.h = z80.h_; z80.h_ = t;
		t = z80.l; z80.l = z80.l_; z80.l_ = t;
		return;
	}
	case 0xC9:					/* RET */
		z80.pc = pop16();
		return;
	case 0xC0: case 0xC8: case 0xD0: case 0xD8:
	case 0xE0: case 0xE8: case 0xF0: case 0xF8:
		if (cond((op >> 3) & 7))
			z80.pc = pop16();
		return;
	case 0xC2: case 0xCA: case 0xD2: case 0xDA:
	case 0xE2: case 0xEA: case 0xF2: case 0xFA:
		if (prefix == 1) {
			if (cond((op >> 3) & 7))
				z80.pc = get_hl();
		} else {
			int16_t d = (int16_t)fetch16();
			word target = (word)(z80.pc + d);
			if (cond((op >> 3) & 7))
				z80.pc = target;
		}
		return;
	case 0xC3:
		if (prefix == 1) {
			z80.pc = get_hl();
		} else {
			int16_t d = (int16_t)fetch16();
			z80.pc = (word)(z80.pc + d);
		}
		return;
	case 0xC4: case 0xCC: case 0xD4: case 0xDC:
	case 0xE4: case 0xEC: case 0xF4: case 0xFC:
		if (prefix == 1) {
			if (cond((op >> 3) & 7)) {
				push16(z80.pc);
				z80.pc = get_hl();
			}
		} else {
			int16_t d = (int16_t)fetch16();
			word target = (word)(z80.pc + d);
			if (cond((op >> 3) & 7)) {
				push16(z80.pc);
				z80.pc = target;
			}
		}
		return;
	case 0xCD:
		if (prefix == 1) {
			push16(z80.pc);
			z80.pc = get_hl();
		} else {
			int16_t d = (int16_t)fetch16();
			word target = (word)(z80.pc + d);
			push16(z80.pc);
			z80.pc = target;
		}
		return;
	case 0xC6: case 0xCE: case 0xD6: case 0xDE:
	case 0xE6: case 0xEE: case 0xF6: case 0xFE: {
		byte v = fetch8();
		switch ((op >> 3) & 7) {
		case 0: add8(v); break;
		case 1: adc8(v); break;
		case 2: sub8(v); break;
		case 3: sbc8(v); break;
		case 4: and8(v); break;
		case 5: xor8(v); break;
		case 6: or8(v); break;
		case 7: cp8(v); break;
		}
		return;
	}
	case 0xC7: case 0xCF: case 0xD7: case 0xDF:
	case 0xE7: case 0xEF: case 0xF7: case 0xFF:
		push16(z80.pc);
		z80.pc = (word)(op & 0x38);
		return;
	case 0xD3: {
		byte n = fetch8();
		if (io_priv_trapped()) return;
		io_out8((word)(((word)z80.a << 8) | n), z80.a);
		return;
	}
	case 0xDB: {
		byte n = fetch8();
		if (io_priv_trapped()) return;
		z80.a = io_in8((word)(((word)z80.a << 8) | n));
		return;
	}
	default:
		return;
	}
}

/* ------------------------------------------------------------------ */
/* base (unprefixed) opcodes                                           */

static void exec_base(byte op)
{
	if (op >= 0x40 && op <= 0x7F) {
		int dst = (op >> 3) & 7;
		int src = op & 7;
		byte v;
		if (op == 0x76) {
			do_halt();
			return;
		}
		if (src == 6)
			v = rd8(get_hl());
		else
			v = z280_r8(&z80, src, 0);
		if (dst == 6)
			wr8(get_hl(), v);
		else
			z280_w8(&z80, dst, 0, v);
		return;
	}

	if (op >= 0x80 && op <= 0xBF) {
		byte v;
		int src = op & 7;
		if (src == 6)
			v = rd8(get_hl());
		else
			v = z280_r8(&z80, src, 0);
		switch ((op >> 3) & 7) {
		case 0: add8(v); break;
		case 1: adc8(v); break;
		case 2: sub8(v); break;
		case 3: sbc8(v); break;
		case 4: and8(v); break;
		case 5: xor8(v); break;
		case 6: or8(v); break;
		case 7: cp8(v); break;
		}
		return;
	}

	switch (op) {
	case 0x00: return;
	case 0x01: set_bc(fetch16()); return;
	case 0x11: set_de(fetch16()); return;
	case 0x21: set_hl(fetch16()); return;
	case 0x31: z80.sp = fetch16(); return;
	case 0x02: wr8(get_bc(), z80.a); return;
	case 0x12: wr8(get_de(), z80.a); return;
	case 0x22: { word a = fetch16(); wr16(a, get_hl()); return; }
	case 0x32: { word a = fetch16(); wr8(a, z80.a); return; }
	case 0x0A: z80.a = rd8(get_bc()); return;
	case 0x1A: z80.a = rd8(get_de()); return;
	case 0x2A: { word a = fetch16(); set_hl(rd16(a)); return; }
	case 0x3A: { word a = fetch16(); z80.a = rd8(a); return; }
	case 0x03: set_bc((word)(get_bc() + 1)); return;
	case 0x13: set_de((word)(get_de() + 1)); return;
	case 0x23: set_hl((word)(get_hl() + 1)); return;
	case 0x33: z80.sp = (word)(z80.sp + 1); return;
	case 0x0B: set_bc((word)(get_bc() - 1)); return;
	case 0x1B: set_de((word)(get_de() - 1)); return;
	case 0x2B: set_hl((word)(get_hl() - 1)); return;
	case 0x3B: z80.sp = (word)(z80.sp - 1); return;
	case 0x04: z80.b = inc8_val(z80.b); return;
	case 0x0C: z80.c = inc8_val(z80.c); return;
	case 0x14: z80.d = inc8_val(z80.d); return;
	case 0x1C: z80.e = inc8_val(z80.e); return;
	case 0x24: z80.h = inc8_val(z80.h); return;
	case 0x2C: z80.l = inc8_val(z80.l); return;
	case 0x3C: z80.a = inc8_val(z80.a); return;
	case 0x34: wr8(get_hl(), inc8_val(rd8(get_hl()))); return;
	case 0x05: z80.b = dec8_val(z80.b); return;
	case 0x0D: z80.c = dec8_val(z80.c); return;
	case 0x15: z80.d = dec8_val(z80.d); return;
	case 0x1D: z80.e = dec8_val(z80.e); return;
	case 0x25: z80.h = dec8_val(z80.h); return;
	case 0x2D: z80.l = dec8_val(z80.l); return;
	case 0x3D: z80.a = dec8_val(z80.a); return;
	case 0x35: wr8(get_hl(), dec8_val(rd8(get_hl()))); return;
	case 0x06: z80.b = fetch8(); return;
	case 0x0E: z80.c = fetch8(); return;
	case 0x16: z80.d = fetch8(); return;
	case 0x1E: z80.e = fetch8(); return;
	case 0x26: z80.h = fetch8(); return;
	case 0x2E: z80.l = fetch8(); return;
	case 0x3E: z80.a = fetch8(); return;
	case 0x36: wr8(get_hl(), fetch8()); return;
	case 0x07: {
		byte c = (byte)(z80.a >> 7);
		z80.a = (byte)((z80.a << 1) | c);
		z80.f = (byte)((z80.f & ~(FH | FN | FC)) | (c ? FC : 0));
		return;
	}
	case 0x0F: {
		byte c = (byte)(z80.a & 1);
		z80.a = (byte)((z80.a >> 1) | (c << 7));
		z80.f = (byte)((z80.f & ~(FH | FN | FC)) | (c ? FC : 0));
		return;
	}
	case 0x17: {
		byte c = (byte)(z80.a >> 7);
		z80.a = (byte)((z80.a << 1) | (z80.f & FC));
		z80.f = (byte)((z80.f & ~(FH | FN | FC)) | (c ? FC : 0));
		return;
	}
	case 0x1F: {
		byte c = (byte)(z80.a & 1);
		z80.a = (byte)((z80.a >> 1) | ((z80.f & FC) << 7));
		z80.f = (byte)((z80.f & ~(FH | FN | FC)) | (c ? FC : 0));
		return;
	}
	case 0x08: {
		byte t;
		t = z80.a; z80.a = z80.a_; z80.a_ = t;
		t = z80.f; z80.f = z80.f_; z80.f_ = t;
		return;
	}
	case 0x09: add_hl_std(0, get_bc()); return;
	case 0x19: add_hl_std(0, get_de()); return;
	case 0x29: add_hl_std(0, get_hl()); return;
	case 0x39: add_hl_std(0, z80.sp); return;
	case 0x10: {
		int8_t d = (int8_t)fetch8();
		z80.b = (byte)(z80.b - 1);
		if (z80.b) z80.pc = (word)(z80.pc + d);
		return;
	}
	case 0x18: {
		int8_t d = (int8_t)fetch8();
		z80.pc = (word)(z80.pc + d);
		return;
	}
	case 0x20: case 0x28: case 0x30: case 0x38: {
		int8_t d = (int8_t)fetch8();
		if (cond((op - 0x20) >> 3))
			z80.pc = (word)(z80.pc + d);
		return;
	}
	case 0x27: daa(); return;
	case 0x2F:
		z80.a = (byte)~z80.a;
		z80.f = (byte)((z80.f & ~(FN | FH)) | FN | FH);
		return;
	case 0x37:
		z80.f = (byte)((z80.f & ~(FH | FN)) | FC);
		return;
	case 0x3F: {
		byte c = (byte)(z80.f & FC);
		z80.f = (byte)((z80.f & ~(FH | FC | FN)) |
			       (c ? 0 : FC) | (c ? FH : 0));
		return;
	}
	case 0xC0: case 0xC8: case 0xD0: case 0xD8:
	case 0xE0: case 0xE8: case 0xF0: case 0xF8:
		if (cond((op >> 3) & 7)) z80.pc = pop16();
		return;
	case 0xC1: set_bc(pop16()); return;
	case 0xD1: set_de(pop16()); return;
	case 0xE1: set_hl(pop16()); return;
	case 0xF1: set_af(pop16()); return;
	case 0xC5: push16(get_bc()); return;
	case 0xD5: push16(get_de()); return;
	case 0xE5: push16(get_hl()); return;
	case 0xF5: push16(get_af()); return;
	case 0xC2: case 0xCA: case 0xD2: case 0xDA:
	case 0xE2: case 0xEA: case 0xF2: case 0xFA: {
		word a = fetch16();
		if (cond((op >> 3) & 7)) z80.pc = a;
		return;
	}
	case 0xC3: z80.pc = fetch16(); return;
	case 0xC4: case 0xCC: case 0xD4: case 0xDC:
	case 0xE4: case 0xEC: case 0xF4: case 0xFC: {
		word a = fetch16();
		if (cond((op >> 3) & 7)) {
			push16(z80.pc);
			z80.pc = a;
		}
		return;
	}
	case 0xCD: {
		word a = fetch16();
		push16(z80.pc);
		z80.pc = a;
		return;
	}
	case 0xC6: add8(fetch8()); return;
	case 0xCE: adc8(fetch8()); return;
	case 0xD6: sub8(fetch8()); return;
	case 0xDE: sbc8(fetch8()); return;
	case 0xE6: and8(fetch8()); return;
	case 0xEE: xor8(fetch8()); return;
	case 0xF6: or8(fetch8()); return;
	case 0xFE: cp8(fetch8()); return;
	case 0xC7: case 0xCF: case 0xD7: case 0xDF:
	case 0xE7: case 0xEF: case 0xF7: case 0xFF:
		push16(z80.pc);
		z80.pc = (word)(op & 0x38);
		return;
	case 0xC9: z80.pc = pop16(); return;
	case 0xD9: {
		byte t;
		t = z80.b; z80.b = z80.b_; z80.b_ = t;
		t = z80.c; z80.c = z80.c_; z80.c_ = t;
		t = z80.d; z80.d = z80.d_; z80.d_ = t;
		t = z80.e; z80.e = z80.e_; z80.e_ = t;
		t = z80.h; z80.h = z80.h_; z80.h_ = t;
		t = z80.l; z80.l = z80.l_; z80.l_ = t;
		return;
	}
	case 0xD3: {
		byte n = fetch8();
		if (io_priv_trapped()) return;
		io_out8((word)(((word)z80.a << 8) | n), z80.a);
		return;
	}
	case 0xDB: {
		byte n = fetch8();
		if (io_priv_trapped()) return;
		z80.a = io_in8((word)(((word)z80.a << 8) | n));
		return;
	}
	case 0xE3: {
		word v = rd16(z80.sp);
		word h = get_hl();
		wr16(z80.sp, h);
		set_hl(v);
		return;
	}
	case 0xE9: z80.pc = get_hl(); return;
	case 0xEB: {
		word h = get_hl();
		word d = get_de();
		set_hl(d);
		set_de(h);
		return;
	}
	case 0xF9: z80.sp = get_hl(); return;
	case 0xF3:
		if (need_system()) return;
		msr_set((word)(msr_get() & ~MSR_E));
		return;
	case 0xFB:
		if (need_system()) return;
		msr_set((word)(msr_get() | 0x7f));
		return;
	default:
		return;
	}
}

/* ------------------------------------------------------------------ */
/* init and single-step                                                */

void
z280_init(void)
{
	memset(&z80, 0, sizeof z80);
	memset(ctl, 0, sizeof ctl);
	memset(pdr, 0, sizeof pdr);
	mmu_ctl = 0;
	pdr_ptr = 0;
	mmu_pfi = 0;
	trap_req = 0;
	trap_req_vec = 0;
	trap_req_keep = 0;
	ctl[CR_BTC] = 0x30;	/* Bus Timing and Control reset value */
	ctl[CR_BTI] = 0x80;	/* Bus Timing and Initialization */
	ctl[CR_CCR] = 0x20;	/* Cache Control */
	z80.a = z80.f = 0xff;
	z80.b = z80.c = z80.d = z80.e = z80.h = z80.l = 0xff;
	z80.a_ = z80.f_ = 0xff;
	z80.b_ = z80.c_ = z80.d_ = z80.e_ = z80.h_ = z80.l_ = 0xff;
	z80.ix = z80.iy = 0xffff;
	z80.sp = 0xffff;
	z80.wz = 0xffff;
	z80.pc = 0;
	z80.usp = 0;
	z80.ssp = 0xffff;
	z80.im = 0;
	z80.iff1 = z80.iff2 = 0;
}

void
z280_step(void)
{
	int prefix = 0;
	byte op;
	z80_t saved;

	if (unhalt) {
		status &= (byte)~S_HLTA;
		unhalt = 0;
	}
	if (msr_get() & MSR_SSP) {
		take_trap(TV_SINGLE, z80.pc, 0, 0, 1);
		return;
	}
	if (take_interrupt())
		return;
	if (msr_get() & MSR_SS) {
		word m = msr_get();
		msr_set((word)(m | MSR_SSP));
	}

	saved = z80;
	trap_req = 0;
	trap_req_keep = 0;

	op = fetch8();
	while (op == 0xDD || op == 0xFD) {
		prefix = (op == 0xDD) ? 1 : 2;
		op = fetch8();
	}
	if (op == 0xCB) {
		if (prefix) {
			int8_t d = (int8_t)fetch8();
			word addr = (word)((prefix == 1 ? z80.ix : z80.iy) + d);
			exec_cb_indexed(prefix, addr);
		} else {
			exec_cb_plain(fetch8());
		}
	} else if (op == 0xED) {
		if (prefix)
			exec_ed_prefixed(prefix, fetch8());
		else
			exec_ed_plain();
	} else if (prefix)
		exec_prefixed(prefix, op);
	else
		exec_base(op);

	if (trap_req) {
		int vec = trap_req_vec;
		int keep = trap_req_keep;
		trap_req = 0;
		trap_req_keep = 0;
		if (keep)
			z80.pc = saved.pc;
		else
			z80 = saved;
		take_trap(vec, saved.pc, 0, 0, trap_clears_ssp(vec));
	}
}

void
z80_run_batch(void)
{
	z280_step();
}
