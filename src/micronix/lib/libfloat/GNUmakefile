#
# libfloat - the float helpers and the float-aware formatted I/O
#
# lib/libfloat/GNUmakefile
#
# THE CROSS BUILD.  A float is a four-byte long in the format
# lib/libc/float.s defines.  pass0 rewrites its operators to the
# helpers here; c0, c1 and peep see only ordinary long calls.
#
# The formatted I/O is the same _doprnt and _doscan as libc's, built
# here as well so that a program that says "-lfloat" gets these copies
# before the driver reaches libc.a.  The difference is _fnum and _atof:
# libc's are stubs that print '?' and store nothing; these are real.
# A program that does not name -lfloat keeps the smaller ones.
#
# float.s lives with libc because it is the representation's own
# history.  Building it here rather than copying it keeps one source.
#
# vim: tabstop=4 shiftwidth=4 noexpandtab:
#

DEPTH	= ../..
DIR	= libfloat
CLASS	= lib
TARGET	= libfloat.a

CSRCS	= fcmp.c fnum.c atof.c vprintf.c
ASSRCS	= fwrap.s

# The core, and the formatted I/O the library overrides.  Their
# sources stay in libc and libunix; these rules only choose the object
# names, which are what ar packs.
OBJS	= fcmp.o fnum.o atof.o fwrap.o vprintf.o \
	  printf.o fprintf.o sprintf.o scanf.o fscanf.o sscanf.o \
	  doprnt.o doscan.o float.o

include $(DEPTH)/GNUmakefile.inc

printf.o: ../libunix/printf.c
	$(CCC) $(CCFLAGS) $(INC) -c $< -o $@

fprintf.o: ../libunix/fprintf.c
	$(CCC) $(CCFLAGS) $(INC) -c $< -o $@

sprintf.o: ../libc/sprintf.c
	$(CCC) $(CCFLAGS) $(INC) -c $< -o $@

scanf.o: ../libunix/scanf.c
	$(CCC) $(CCFLAGS) $(INC) -c $< -o $@

fscanf.o: ../libunix/fscanf.c
	$(CCC) $(CCFLAGS) $(INC) -c $< -o $@

sscanf.o: ../libc/sscanf.c
	$(CCC) $(CCFLAGS) $(INC) -c $< -o $@

doprnt.o: ../libc/doprnt.c
	$(CCC) $(CCFLAGS) $(INC) -c $< -o $@

doscan.o: ../libc/doscan.c
	$(CCC) $(CCFLAGS) $(INC) -c $< -o $@

float.o: ../libc/float.s
	$(CCC) $(CCFLAGS) -c $< -o $@
