/*
 * Z280 core tests
 *
 * usersim/z280_test.c
 *
 * Standalone test for the Z280 control registers, MMU, system/user
 * stacks, traps, SC and interrupt entry in z280.c.  It links z280.c
 * directly with a flat physical memory and the byte I/O hooks, so it
 * does not need the rest of usersim or a Micronix filesystem.
 *
 * vim: tabstop=4 shiftwidth=4 expandtab:
 */

#include <stdio.h>
#include <string.h>
#include "../include/sim.h"
#include "../include/z280glue.h"

#define PHYS_SIZE (4 * 1024 * 1024)
static unsigned char phys[PHYS_SIZE];
static int failures;

byte status;
int int_pin;
int nmi_pin;
byte control;
byte unhalt;
unsigned long long sim_cycles;
static unsigned int ack_data;

byte get_byte(word a) { return phys[a]; }
void put_byte(word a, byte v) { phys[a] = v; }
byte input(portaddr p) { (void)p; return 0; }
void output(portaddr p, byte v) { (void)p; (void)v; }
byte int_ack(void) { return (byte)ack_data; }

byte z280_phys_read(paddr a)
{
	return a < PHYS_SIZE ? phys[a] : 0xff;
}

void z280_phys_write(paddr a, byte v)
{
	if (a < PHYS_SIZE)
		phys[a] = v;
}

static word phys_rd16(paddr a)
{
	return (word)(z280_phys_read(a) |
	    ((word)z280_phys_read(a + 1) << 8));
}

static void phys_wr16(paddr a, word v)
{
	z280_phys_write(a, (byte)v);
	z280_phys_write(a + 1, (byte)(v >> 8));
}

static void
check(const char *what, int ok)
{
	if (!ok) {
		printf("FAIL %s\n", what);
		failures++;
	} else {
		printf("ok   %s\n", what);
	}
}

static void
run(int n)
{
	while (n-- > 0)
		z280_step();
}

static void
run_to(word stop, int max)
{
	while (max-- > 0 && z80_get_reg16(pc_reg) != stop)
		z280_step();
}

static void
reset(void)
{
	memset(phys, 0, PHYS_SIZE);
	z280_init();
	status = 0;
	int_pin = 0;
	nmi_pin = 0;
	unhalt = 0;
	ack_data = 0;
}

static void
set_vector(paddr table, int offset, word msr, word pc)
{
	phys_wr16(table + offset, msr);
	phys_wr16(table + offset + 2, pc);
}

static word emit_ld_hl(word at, word v)
{
	phys[at++] = 0x21;
	phys[at++] = (byte)v;
	phys[at++] = (byte)(v >> 8);
	return at;
}

static word emit_ld_c(word at, byte v)
{
	phys[at++] = 0x0e;
	phys[at++] = v;
	return at;
}

static word emit_ldctl_wr_c(word at, byte cr)
{
	at = emit_ld_c(at, cr);
	phys[at++] = 0xed;
	phys[at++] = 0x6e;		/* ldctl (c),hl */
	return at;
}

static word emit_outw(word at, byte port, word v)
{
	at = emit_ld_hl(at, v);
	at = emit_ld_c(at, port);
	phys[at++] = 0xed;
	phys[at++] = 0xbf;		/* outw (c),hl */
	return at;
}

static word emit_out_ptr(word at, byte ptr)
{
	phys[at++] = 0x3e;
	phys[at++] = ptr;
	phys[at++] = 0xd3;
	phys[at++] = 0xf1;
	return at;
}

static word emit_setup_iop_itv(word at, word itv)
{
	at = emit_ld_hl(at, 0x00ff);
	at = emit_ldctl_wr_c(at, 0x08);
	at = emit_ld_hl(at, itv);
	at = emit_ldctl_wr_c(at, 0x06);
	return at;
}

static void
test_control_and_stacks(void)
{
	word at = 0x100;
	word end;
	word badpc;
	word afterpc;

	reset();
	/* ld sp,0x9000; ld hl,0xa000; ldctl usp,hl */
	phys[at++] = 0x31; phys[at++] = 0x00; phys[at++] = 0x90;
	at = emit_ld_hl(at, 0xa000);
	phys[at++] = 0xed; phys[at++] = 0x8f;	/* ldctl usp,hl */
	at = emit_ld_hl(at, 0x407f);
	at = emit_ldctl_wr_c(at, 0x00);
	end = at;
	z80_set_pc(&z80, 0x100);
	run_to(end, 20);
	check("MSR write enters user mode", z80_get_reg16(sp_reg) == 0xa000);
	check("user stack is separate from system stack",
	    z80.usp == 0xa000 && z80.ssp == 0x9000);

	/* Vectored privileged trap from user mode and RETIL back. */
	reset();
	set_vector(0x100000, 0x54, 0x0000, 0x0200);
	at = 0x100;
	phys[at++] = 0x31; phys[at++] = 0x00; phys[at++] = 0x90;
	at = emit_ld_hl(at, 0xa000);
	phys[at++] = 0xed; phys[at++] = 0x8f;
	at = emit_setup_iop_itv(at, 0x1000);
	at = emit_ld_hl(at, 0x4000);
	at = emit_ldctl_wr_c(at, 0x00);	/* enter user */
	at = emit_ld_c(at, 0x00);
	badpc = at;
	phys[at++] = 0xed; phys[at++] = 0x66;	/* privileged ldctl hl,(c) */
	afterpc = at;
	phys[at++] = 0x00;			/* nop after */
	end = at;
	z80_set_pc(&z80, 0x100);
	run_to(0x0200, 40);
	check("privileged trap pc", z80_get_reg16(pc_reg) == 0x0200);
	check("privileged trap system sp", z80_get_reg16(sp_reg) == 0x8ffc);
	check("privileged trap saved msr", phys_rd16(0x8ffc) == 0x4000);
	check("privileged trap saved pc", phys_rd16(0x8ffe) == badpc);

	/* RETIL back to user mode, skipping the faulting instruction. */
	phys[0x0200] = 0xed; phys[0x0201] = 0x55;
	phys_wr16(0x8ffe, afterpc);
	run_to(end, 10);
	check("RETIL restores user mode and stack",
	    z80_get_reg16(pc_reg) == end &&
	    z80_get_reg16(sp_reg) == 0xa000);
}

static void
test_syscall(void)
{
	word at;
	word scpc;
	word after;

	reset();
	set_vector(0x100000, 0x50, 0x0000, 0x0300);
	at = 0x100;
	phys[at++] = 0x31; phys[at++] = 0x00; phys[at++] = 0x90;
	at = emit_ld_hl(at, 0xa000);
	phys[at++] = 0xed; phys[at++] = 0x8f;
	at = emit_setup_iop_itv(at, 0x1000);
	at = emit_ld_hl(at, 0x4000);
	at = emit_ldctl_wr_c(at, 0x00);
	scpc = at;
	phys[at++] = 0xed; phys[at++] = 0x71;
	phys[at++] = 0x34; phys[at++] = 0x12;	/* sc 0x1234 */
	after = at;
	z80_set_pc(&z80, 0x100);
	run_to(0x0300, 40);
	check("SC enters system handler", z80_get_reg16(pc_reg) == 0x0300);
	check("SC saves reason on system stack",
	    phys_rd16(0x8ffa) == 0x1234);
	check("SC saves MSR",
	    phys_rd16(0x8ffc) == 0x4000);
	check("SC saves next PC",
	    phys_rd16(0x8ffe) == after);
	(void)scpc;
}

static void
test_mmu_flat(void)
{
	word at;
	word end;
	word badpc;

	/* Flat translation and physical read/write. */
	reset();
	set_vector(0x100000, 0x4c, 0x0000, 0x0400);
	at = 0x100;
	phys[at++] = 0x31; phys[at++] = 0x00; phys[at++] = 0x90;
	at = emit_setup_iop_itv(at, 0x1000);
	at = emit_out_ptr(at, 0x10);
	at = emit_outw(at, 0xf4, 0x000a);	/* sys PDR0 phys 0 */
	at = emit_outw(at, 0xf4, 0x000a);	/* sys PDR1 phys 0 */
	at = emit_outw(at, 0xf4, 0x030a);	/* sys PDR2 phys 0x30000 */
	at = emit_outw(at, 0xf4, 0x0002);	/* sys PDR3 invalid */
	at = emit_outw(at, 0xf4, 0x000e);	/* sys PDR4 phys 0 WP */
	at = emit_outw(at, 0xf0, 0x0800);	/* STE, flat 4K */
	/* ld a,0x5a; ld (0x2000),a; ld a,(0x2001) */
	phys[at++] = 0x3e; phys[at++] = 0x5a;
	phys[at++] = 0x32; phys[at++] = 0x00; phys[at++] = 0x20;
	phys[at++] = 0x3a; phys[at++] = 0x01; phys[at++] = 0x20;
	end = at;
	phys[0x30001] = 0xa5;
	z80_set_pc(&z80, 0x100);
	run_to(end, 60);
	check("flat MMU write lands at physical page",
	    phys[0x30000] == 0x5a && phys[0x2000] == 0);
	check("flat MMU read comes from physical page", z80.a == 0xa5);

	/* Descriptor select read. */
	reset();
	at = 0x100;
	phys[at++] = 0x31; phys[at++] = 0x00; phys[at++] = 0x90;
	at = emit_setup_iop_itv(at, 0x1000);
	at = emit_out_ptr(at, 0x12);		/* sys PDR2 */
	at = emit_outw(at, 0xf5, 0x030a);	/* select port */
	at = emit_ld_c(at, 0xf5);
	phys[at++] = 0xed; phys[at++] = 0xb7;	/* inw hl,(c) */
	end = at;
	z80_set_pc(&z80, 0x100);
	run_to(end, 30);
	check("descriptor select port reads PDR", z80.h == 0x03 && z80.l == 0x0a);

	/* Access violation on invalid page. */
	reset();
	set_vector(0x100000, 0x4c, 0x0000, 0x0400);
	at = 0x100;
	phys[at++] = 0x31; phys[at++] = 0x00; phys[at++] = 0x90;
	at = emit_setup_iop_itv(at, 0x1000);
	at = emit_out_ptr(at, 0x10);
	at = emit_outw(at, 0xf4, 0x000a);
	at = emit_outw(at, 0xf4, 0x000a);
	at = emit_outw(at, 0xf4, 0x000a);
	at = emit_outw(at, 0xf4, 0x0002);	/* PDR3 invalid */
	at = emit_out_ptr(at, 0x18);		/* sys PDR8: stack page 8 */
	at = emit_outw(at, 0xf4, 0x008a);
	at = emit_out_ptr(at, 0x19);		/* sys PDR9: stack page 9 */
	at = emit_outw(at, 0xf4, 0x009a);
	at = emit_outw(at, 0xf0, 0x0800);
	badpc = at;
	phys[at++] = 0x3a; phys[at++] = 0x00; phys[at++] = 0x30;
	z80_set_pc(&z80, 0x100);
	run_to(0x0400, 60);
	check("access violation jumps to handler",
	    z80_get_reg16(pc_reg) == 0x0400);
	check("access violation saved pc", phys_rd16(0x8ffe) == badpc);
	check("access violation saved MSR", phys_rd16(0x8ffc) == 0x0000);
	at = 0x0400;
	at = emit_ld_c(at, 0xf0);
	phys[at++] = 0xed; phys[at++] = 0xb7;	/* inw hl,(c) */
	end = at;
	run_to(end, 5);
	check("PFI names system PDR3", (z80.l & 0x1f) == 0x13);

	/* Write-protected page. */
	reset();
	set_vector(0x100000, 0x4c, 0x0000, 0x0400);
	at = 0x100;
	phys[at++] = 0x31; phys[at++] = 0x00; phys[at++] = 0x90;
	at = emit_setup_iop_itv(at, 0x1000);
	at = emit_out_ptr(at, 0x10);
	at = emit_outw(at, 0xf4, 0x000a);
	at = emit_outw(at, 0xf4, 0x000a);
	at = emit_outw(at, 0xf4, 0x000a);
	at = emit_outw(at, 0xf4, 0x000a);
	at = emit_outw(at, 0xf4, 0x000e);	/* PDR4 valid WP */
	at = emit_out_ptr(at, 0x18);		/* sys PDR8: stack page 8 */
	at = emit_outw(at, 0xf4, 0x008a);
	at = emit_out_ptr(at, 0x19);		/* sys PDR9: stack page 9 */
	at = emit_outw(at, 0xf4, 0x009a);
	at = emit_outw(at, 0xf0, 0x0800);
	phys[at++] = 0x3e; phys[at++] = 0x33;
	badpc = at;
	phys[at++] = 0x32; phys[at++] = 0x00; phys[at++] = 0x40;
	z80_set_pc(&z80, 0x100);
	run_to(0x0400, 60);
	check("write-protect traps", z80_get_reg16(pc_reg) == 0x0400);
	check("write-protect saved pc", phys_rd16(0x8ffe) == badpc);
	check("write-protect leaves physical unchanged", phys[0x40000] == 0);
	at = 0x0400;
	at = emit_ld_c(at, 0xf0);
	phys[at++] = 0xed; phys[at++] = 0xb7;
	end = at;
	run_to(end, 5);
	check("PFI names system PDR4", (z80.l & 0x1f) == 0x14);
}

static void
test_mmu_split_user(void)
{
	word at;
	word end;
	int i;

	reset();
	/* user code in 8K program page 0 physical 0x60000 */
	phys[0x61000] = 0x3e; phys[0x61001] = 0x77;
	phys[0x61002] = 0x32; phys[0x61003] = 0x00; phys[0x61004] = 0x10;
	phys[0x61005] = 0x00;

	at = 0x100;
	phys[at++] = 0x31; phys[at++] = 0x00; phys[at++] = 0x90;
	at = emit_setup_iop_itv(at, 0x1000);
	at = emit_ld_hl(at, 0x9000);
	phys[at++] = 0xed; phys[at++] = 0x8f;		/* usp = 0x9000 */
	at = emit_out_ptr(at, 0x00);
	for (i = 0; i < 8; i++)
		at = emit_outw(at, 0xf4, 0x050a);	/* user data 0x50000 */
	at = emit_out_ptr(at, 0x08);
	for (i = 0; i < 8; i++)
		at = emit_outw(at, 0xf4, 0x060a);	/* user program 0x60000 */
	at = emit_outw(at, 0xf0, 0xc000);		/* UTE|UPD */
	at = emit_ld_hl(at, 0x1000);
	phys[at++] = 0xe5;				/* push PC */
	at = emit_ld_hl(at, 0x4000);
	phys[at++] = 0xe5;				/* push MSR */
	phys[at++] = 0xed; phys[at++] = 0x55;		/* retil */
	end = at;
	z80_set_pc(&z80, 0x100);
	run_to(0x1005, 120);
	check("split user code fetched from program page",
	    z80_get_reg16(pc_reg) == 0x1005 &&
	    z80_get_reg16(sp_reg) == 0x9000);
	check("split user store lands in data page",
	    phys[0x51000] == 0x77 && phys[0x61000] != 0x77);
	(void)end;
}

static void
test_interrupt(void)
{
	word at;
	word end;

	reset();
	set_vector(0x100000, 0x08, 0x0000, 0x0500);
	at = 0x100;
	phys[at++] = 0x31; phys[at++] = 0x00; phys[at++] = 0x90;
	at = emit_setup_iop_itv(at, 0x1000);
	phys[at++] = 0xed; phys[at++] = 0x4e;	/* im 3 */
	phys[at++] = 0xed; phys[at++] = 0x7f;	/* ei mask */
	phys[at++] = 0x01;
	phys[at++] = 0x00;			/* nop */
	end = at;
	z80_set_pc(&z80, 0x100);
	run_to(end, 30);
	int_pin = 1;
	ack_data = 0x55;
	run(1);
	check("interrupt enters mode 3 vector", z80_get_reg16(pc_reg) == 0x0500);
	check("interrupt saves reason", phys_rd16(0x8ffa) == 0x0055);
	check("interrupt saves MSR", phys_rd16(0x8ffc) == 0x0001);
	check("interrupt saves next PC", phys_rd16(0x8ffe) == end);

	/* Vectored line A interrupt: MSR at 08, PC in the vector list. */
	reset();
	set_vector(0x100000, 0x08, 0x0000, 0x0500);
	phys_wr16(0x100000 + 0x70 + 0x54, 0x0600);
	at = 0x100;
	phys[at++] = 0x31; phys[at++] = 0x00; phys[at++] = 0x90;
	at = emit_setup_iop_itv(at, 0x1000);
	at = emit_ld_hl(at, 0x2000);
	at = emit_ldctl_wr_c(at, 0x16);		/* ISR: vector line A */
	phys[at++] = 0xed; phys[at++] = 0x4e;
	phys[at++] = 0xed; phys[at++] = 0x7f;
	phys[at++] = 0x01;
	phys[at++] = 0x00;
	end = at;
	z80_set_pc(&z80, 0x100);
	run_to(end, 30);
	int_pin = 1;
	ack_data = 0x54;
	run(1);
	check("vectored interrupt uses vector list",
	    z80_get_reg16(pc_reg) == 0x0600 &&
	    phys_rd16(0x8ffa) == 0x0054);
}

static void
test_divide_single_step(void)
{
	word at;
	word end;
	word badpc;
	word steppc;

	/* Division by zero takes TV_DIVIDE with flags preserved. */
	reset();
	set_vector(0x100000, 0x44, 0x0000, 0x0700);
	at = 0x100;
	phys[at++] = 0x31; phys[at++] = 0x00; phys[at++] = 0x90;
	at = emit_setup_iop_itv(at, 0x1000);
	phys[at++] = 0x06; phys[at++] = 0x00;	/* ld b,0 */
	badpc = at;
	phys[at++] = 0xed; phys[at++] = 0xc5;	/* divu b */
	z80_set_pc(&z80, 0x100);
	run_to(0x0700, 30);
	check("divide by zero traps", z80_get_reg16(pc_reg) == 0x0700);
	check("divide trap saves pc", phys_rd16(0x8ffe) == badpc);
	check("divide trap saves MSR", phys_rd16(0x8ffc) == 0x0000);
	check("divide trap flags distinguish zero",
	    (z80.f & 0x40) && (z80.f & 0x04));

	/* Single-step trap after the instruction with SS set. */
	reset();
	set_vector(0x100000, 0x3c, 0x0000, 0x0600);
	at = 0x100;
	phys[at++] = 0x31; phys[at++] = 0x00; phys[at++] = 0x90;
	at = emit_setup_iop_itv(at, 0x1000);
	at = emit_ld_hl(at, 0x0100);
	at = emit_ldctl_wr_c(at, 0x00);		/* SS enable */
	phys[at++] = 0x00;			/* first nop */
	steppc = at;
	phys[at++] = 0x00;			/* second nop */
	end = at;
	z80_set_pc(&z80, 0x100);
	run_to(0x0600, 30);
	check("single-step traps", z80_get_reg16(pc_reg) == 0x0600);
	check("single-step saves next pc", phys_rd16(0x8ffe) == steppc);
	check("single-step saves MSR with SSP clear",
	    phys_rd16(0x8ffc) == 0x0100);
	(void)end;
}

int
main(void)
{
	test_control_and_stacks();
	test_syscall();
	test_mmu_flat();
	test_mmu_split_user();
	test_interrupt();
	test_divide_single_step();
	printf("\n%s\n", failures ? "FAILED" : "all z280 checks passed");
	return failures != 0;
}
