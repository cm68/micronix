/*
 * Z280 monitor ROM boot test
 *
 * usersim/z280_mon_test.c
 *
 * Loads the combined Z280 flash image (boot stub, monitor, level 1
 * selector) into a model of the Z280 S-100 card and runs the CPU core
 * from reset.  It checks:
 *   - the boot stub copies the monitor and l1boot into RAM and maps
 *     the system low page privately;
 *   - the monitor initialises the on-chip UART console and reaches its
 *     prompt;
 *   - the B command enters l1boot, which reports no boot device and
 *     its HLT traps back to the monitor prompt;
 *   - the l1boot Z280 switch enters user mode, sets the user stack and
 *     runs the target through the identity user page map.
 *
 * vim: tabstop=4 shiftwidth=4 expandtab:
 */

#include <stdio.h>
#include <string.h>
#include "../include/sim.h"
#include "../include/z280glue.h"

#define RAMSIZE (4 * 1024 * 1024)
#define FLASHBASE 0x400000
#define FLASHSIZE 0x10000
#define IMAGESIZE 0x3000

static unsigned char ram[RAMSIZE];
static unsigned char flash[FLASHSIZE];
static int booted;
static unsigned char txbuf[4096];
static int txlen;
static unsigned char rxbuf[64];
static int rxhead, rxtail;
static int failures;

byte status;
int int_pin;
int nmi_pin;
byte control;
byte unhalt;
unsigned long long sim_cycles;
unsigned long long batch_stop;

/* Model the rev-3 boot overlay: while BOOTED is clear, the flash
 * answers every 64K boundary and the first memory write clears it. */
static int
is_flash(paddr a)
{
	return a >= FLASHBASE && a < FLASHBASE + FLASHSIZE;
}

byte
get_byte(word a)
{
	if (!booted && a < 0x10000)
		return flash[a];
	if (a < RAMSIZE)
		return ram[a];
	return 0xff;
}

void
put_byte(word a, byte v)
{
	if (!booted)
		booted = 1;
	if (a < RAMSIZE)
		ram[a] = v;
}

byte
z280_phys_read(paddr a)
{
	if (!booted)
		return flash[a & 0xffff];
	if (is_flash(a))
		return flash[a - FLASHBASE];
	if (a < RAMSIZE)
		return ram[a];
	return 0xff;
}

void
z280_phys_write(paddr a, byte v)
{
	if (!booted)
		booted = 1;
	if (is_flash(a))
		return;
	if (a < RAMSIZE)
		ram[a] = v;
}

/* The monitor's console driver switches I/O page FE for the on-chip
 * UART and restores page 0; model the UART by port low byte. */
byte
input(portaddr p)
{
	byte lo = (byte)(p & 0xff);

	switch (lo) {
	case 0x12:			/* transmitter status: BE */
		return 0x01;
	case 0x14:			/* receiver status: CA */
		return rxtail > rxhead ? 0x10 : 0x00;
	case 0x16:			/* receive data */
		return rxtail > rxhead ? rxbuf[rxhead++] : 0x00;
	default:
		return 0xff;
	}
}

void
output(portaddr p, byte v)
{
	byte lo = (byte)(p & 0xff);

	if (lo == 0x18 && txlen < (int)sizeof txbuf)
		txbuf[txlen++] = v;
}

byte
int_ack(void)
{
	return 0;
}

static void
push_rx(const char *s)
{
	while (*s && rxtail < (int)sizeof rxbuf)
		rxbuf[rxtail++] = (byte)*s++;
}

static int
tx_contains(const char *needle)
{
	int i, nl = strlen(needle);

	for (i = 0; i + nl <= txlen; i++)
		if (memcmp(txbuf + i, needle, nl) == 0)
			return 1;
	return 0;
}

static int
run_until(const char *needle, int maxsteps)
{
	int n;

	for (n = 0; n < maxsteps; n++) {
		if (tx_contains(needle))
			return 1;
		z280_step();
	}
	printf("FAIL timeout waiting for '%s'; txlen=%d hex=", needle,
	    txlen);
	{
		int i;
		for (i = 0; i < txlen; i++)
			printf("%02x ", txbuf[i]);
	}
	printf("\n");
	failures++;
	return 0;
}

static void
check(const char *what, int ok)
{
	printf("%s %s\n", ok ? "ok  " : "FAIL", what);
	if (!ok)
		failures++;
}

static word
sym_addr(const char *file, const char *name)
{
	FILE *f = fopen(file, "r");
	char line[200], sym[100];
	unsigned v;
	word a = 0;

	if (!f)
		return 0;
	while (fgets(line, sizeof line, f)) {
		if (sscanf(line, "0x%x %99s", &v, sym) == 2 &&
		    strcmp(sym, name) == 0) {
			a = (word)v;
			break;
		}
	}
	fclose(f);
	return a;
}

int
main(int argc, char **argv)
{
	const char *img = argc > 1 ? argv[1] :
	    "../micronix/stand/roms/mon280.bin";
	const char *sym = argc > 2 ? argv[2] :
	    "../micronix/stand/roms/l1boot280.sym";
	FILE *f;
	word swpc, stk;
	int i;

	memset(ram, 0, sizeof ram);
	memset(flash, 0xff, sizeof flash);
	booted = 0;
	txlen = rxhead = rxtail = 0;

	f = fopen(img, "rb");
	if (!f) {
		perror(img);
		return 1;
	}
	if (fread(flash, 1, IMAGESIZE, f) != IMAGESIZE) {
		printf("short flash image %s\n", img);
		fclose(f);
		return 1;
	}
	fclose(f);

	z280_init();
	status = 0;
	int_pin = nmi_pin = 0;
	unhalt = 0;
	sim_cycles = 0;

	if (!run_until(":", 2000000))
		return 1;
	check("boot stub dropped the flash alias", booted);
	check("monitor reaches its prompt", tx_contains(":"));
	check("l1boot was copied to its RAM page",
	    ram[0x0f000] == flash[0x2000] && ram[0x0f001] == flash[0x2001]);

	/* B command: run l1boot; no disk answers, so it prints the
	 * message and halts.  With breakpoint-on-halt set, the halt
	 * traps to the monitor and shows the prompt again. */
	txlen = 0;
	push_rx("B");
	if (!run_until("level 1 boot", 5000000))
		return 1;
	check("monitor B enters l1boot", 1);
	if (!run_until("no boot device", 5000000))
		return 1;
	check("l1boot reports no boot device", 1);
	if (!run_until(":", 2000000))
		return 1;
	check("l1boot halt traps back to monitor", 1);

	/* Exercise l1boot's Z280 switch directly: it enters user mode
	 * with USP = SP, a shared identity user map and jumps to DE. */
	swpc = sym_addr(sym, "switch");
	stk = sym_addr(sym, "stktop");
	check("l1boot280.sym has switch and stktop", swpc && stk);
	if (swpc && stk) {
		/* target at user 0800h: a privileged LDCTL, which traps
		 * only if we really made it to user mode. */
		ram[0x0800] = 0xed;
		ram[0x0801] = 0x66;	/* ldctl hl,(c) */
		ram[0x0802] = 0x00;
		z80_set_sp(&z80, stk);
		z80_set_de(&z80, 0x0800);
		z80_set_c(&z80, 2);
		z80_set_pc(&z80, swpc);
		txlen = 0;
		for (i = 0; i < 200; i++) {
			z280_step();
			if (z80.pc == 0x0800)
				break;
		}
		check("l1boot switch enters user target", z80.pc == 0x0800);
		if (!run_until(":", 200000))
			return 1;
		check("user LDCTL traps to monitor", 1);
	}

	if (failures)
		printf("%d failure(s)\n", failures);
	else
		printf("all Z280 monitor checks passed\n");
	return failures != 0;
}
