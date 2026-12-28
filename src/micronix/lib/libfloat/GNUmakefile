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
# flmul.s is the Z80 multiply, flmul2.s the Z280 MULTUW version; they
# are split out so the Z280 build replaces only the multiply core.
#
# vim: tabstop=4 shiftwidth=4 noexpandtab:
#

DEPTH	= ../..
DIR	= libfloat
CLASS	= lib
TARGET	= z80/libfloat.a

CSRCS	= fcmp.c fnum.c atof.c vprintf.c
ASSRCS	= fwrap.s

# The core, and the formatted I/O the library overrides.  Their
# sources stay in libc and libunix; these rules only choose the object
# names, which are what ar packs.
OBJS	= fcmp.o fnum.o atof.o fwrap.o vprintf.o \
	  printf.o fprintf.o sprintf.o scanf.o fscanf.o sscanf.o \
	  doprnt.o doscan.o float.o flmul.o

#
# Z280 variant: compiled and assembled with -2 into z280/, beside the
# Z80 archive in z80/, so the library path chooses the machine.
#
Z2TARGET = z280/libfloat.a
Z2OBJS	= fcmp.2.o fnum.2.o atof.2.o fwrap.2.o vprintf.2.o \
	  printf.2.o fprintf.2.o sprintf.2.o scanf.2.o fscanf.2.o sscanf.2.o \
	  doprnt.2.o doscan.2.o float.2.o flmul2.2.o
TARGETS	= $(Z2TARGET)
CLEANMORE = $(Z2OBJS)
INSTALLMORE = mkdir -p $(LIBINSTDIR)/z280; rm -f $(LIBINSTDIR)/z280/libfloat.a; cp $(Z2TARGET) $(LIBINSTDIR)/z280/libfloat.a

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

flmul.o: ../libc/flmul.s
	$(CCC) $(CCFLAGS) -c $< -o $@


%.2.o: %.c
	$(CCC) -2 $(CCFLAGS) $(INC) -c -o $@ $<

%.2.o: %.s
	$(CCC) -2 $(CCFLAGS) -c -o $@ $<

printf.2.o: ../libunix/printf.c
	$(CCC) -2 $(CCFLAGS) $(INC) -c $< -o $@

fprintf.2.o: ../libunix/fprintf.c
	$(CCC) -2 $(CCFLAGS) $(INC) -c $< -o $@

sprintf.2.o: ../libc/sprintf.c
	$(CCC) -2 $(CCFLAGS) $(INC) -c $< -o $@

scanf.2.o: ../libunix/scanf.c
	$(CCC) -2 $(CCFLAGS) $(INC) -c $< -o $@

fscanf.2.o: ../libunix/fscanf.c
	$(CCC) -2 $(CCFLAGS) $(INC) -c $< -o $@

sscanf.2.o: ../libc/sscanf.c
	$(CCC) -2 $(CCFLAGS) $(INC) -c $< -o $@

doprnt.2.o: ../libc/doprnt.c
	$(CCC) -2 $(CCFLAGS) $(INC) -c $< -o $@

doscan.2.o: ../libc/doscan.c
	$(CCC) -2 $(CCFLAGS) $(INC) -c $< -o $@

float.2.o: ../libc/float.s
	$(CCC) -2 $(CCFLAGS) -c $< -o $@

flmul2.2.o: ../libc/flmul2.s
	$(CCC) -2 $(CCFLAGS) -c $< -o $@

$(Z2TARGET): $(Z2OBJS)
	mkdir -p $(dir $@)
	rm -f $@
	$(LIB) cr $@ $(Z2OBJS)
