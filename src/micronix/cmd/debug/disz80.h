/*
 * Local declaration for the lib disassembler entry point.
 *
 * The host build compiles lib/disz80.c into z80lib.c and its own header
 * supplies this; the guest native build has no host lib source and uses
 * the local z80dis.c fallback.  debug.c only needs the entry point.
 */
#ifndef _DBGDIS_H
#define _DBGDIS_H

int format_instr(unsigned short addr, char *outbuf);

#endif

/* vim: tabstop=4 shiftwidth=4 expandtab: */
