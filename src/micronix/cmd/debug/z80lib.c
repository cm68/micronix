/*
 * The disassembler debug uses.
 *
 * On the host build this is the lib/disz80.c the simulators and nm use;
 * it calls the get_reloc/get_symname/dis_byte hooks debug.c supplies.
 * The guest native build has no host lib source tree, so it falls back
 * to the local symbol-aware z80dis.c.
 */
#ifdef HAVE_LIBDIS
#include "../../../lib/disz80.c"
#else
#include "z80dis.c"

int
format_instr(addr, buf)
unsigned short addr;
char *buf;
{
    return disasm((long)addr, (int)addr, buf);
}
#endif

/* vim: tabstop=4 shiftwidth=4 expandtab: */
