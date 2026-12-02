#
# cross build for stevie
#
# cmd/stevie/GNUmakefile
#
# STevie, Tim Thompson's screen editor.  The port went in as "vi" and
# the source has always called itself stevie; the directory and the
# primary name say so now.  vi remains an installed alias so the
# editor the rest of the system already names keeps working.
#
# The only command here that needs a library beyond the ones ccc links
# by itself: hexdump and logmsg come out of lib/libutil.
#
# vim: tabstop=4 shiftwidth=4 noexpandtab:

DEPTH	= ../..
DIR	= stevie
CLASS	= cmd

LIBS	= $(DEPTH)/lib/libutil/libutil.a

CSRCS	= cmdline.c edit.c linefunc.c main.c misccmds.c normal.c window.c

HSRCS	= stevie.h

#
# vi is the same program under the name the system used before the
# rename.  A copy, one of the names the framework's ALIAS handles.
#
ALIAS	= vi

MANSRCS	= stevie.1 vi.1

include $(DEPTH)/GNUmakefile.inc
