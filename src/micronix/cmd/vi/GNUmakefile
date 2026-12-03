#
# cross build for vi
#
# cmd/vi/GNUmakefile
#
# The vi command layer over MINCE's virtual buffer.  The buffer,
# terminal and system sources beside this file are MINCE's; vi.c is
# the command set and viex.c the ex layer behind the colon prompt.
# STevie remains a separate, flat-buffer command.
#
# vim: tabstop=4 shiftwidth=4 noexpandtab:

DEPTH	= ../..
DIR	= vi
CLASS	= cmd

CSRCS	= vi.c viex.c vbuff.c vbuff1.c vbuff2.c term.c sysdep.c support.c regex.c

HSRCS	= vi.h std.h flags.h trace.h proto.h mince.h vbuff.h

MANSRCS	= vi.1

include $(DEPTH)/GNUmakefile.inc
