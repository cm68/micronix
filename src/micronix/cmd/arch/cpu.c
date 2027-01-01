/*
 * architecture predicate
 *
 * cmd/arch/cpu.c
 *
 * The program is installed once for every instruction set the compiler
 * can target: /bin/z80 is a Z80 executable, /bin/z280 a Z280 one, and
 * so on.  Running it says this processor can execute that architecture:
 * the kernel refuses an object whose CONF_ARCH it does not support, and
 * a Z280 runs the Z80 objects too.  The program itself only has to
 * succeed.
 *
 * vim: tabstop=4 shiftwidth=4 noexpandtab:
 */

#include <stdlib.h>
main()
{
	exit(0);
}
