#
# cross build for mince
#
# cmd/mince/GNUmakefile
#
# MINCE, the Mark of the Unicorn screen editor, in its SMALL shape.
# The source is the Whitesmiths/SDCC port; the system-dependent file
# beside it is the Micronix one.  Everything else is in GNUmakefile.inc.
#
# vim: tabstop=4 shiftwidth=4 noexpandtab:

DEPTH	= ../..
DIR	= mince
CLASS	= cmd

CSRCS	= bind.c comm1.c comm2.c comm3.c mince.c supp.c term.c \
	  vbuff.c vbuff1.c vbuff2.c support.c sysdep.c

HSRCS	= std.h flags.h trace.h proto.h mince.h vbuff.h

MANSRCS	= mince.1

include $(DEPTH)/GNUmakefile.inc
