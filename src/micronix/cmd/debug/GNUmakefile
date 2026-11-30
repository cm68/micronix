#
# cross build for debug
#
# cmd/debug/GNUmakefile
#
# vim: tabstop=4 shiftwidth=4 noexpandtab:

DEPTH	= ../..
DIR	= debug
CLASS	= cmd

CSRCS	= debug.c z80lib.c mnixlib.c

# z80dis.c is the native build's fallback; it is included by z80lib.c,
# not compiled on its own, but it must travel with the sources.
EXTRA	= z80dis.c

HSRCS	= disz80.h

MANSRCS	= debug.1

include $(DEPTH)/GNUmakefile.inc

# The host build can reach the source tree's lib/disz80.c; the guest
# native build uses the local z80dis.c fallback in z80lib.c.
CCFLAGS	+= -DHAVE_LIBDIS
INC	+= -I$(DEPTH)/../include
