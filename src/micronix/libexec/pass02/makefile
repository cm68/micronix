#
# makefile for pass0
#
# micronix/libexec/pass0/makefile
#
# The native build: this runs inside micronix, under the make in
# cmd/make, against the compiler in /bin/ccc.  The GNUmakefile beside
# it cross builds the same program on the host.
#
# pass0 is ccc's first pass: the lexer and the normalizer.  What it
# emits is a .x stream - "compact token format" - and that is what c0
# reads.  It is not a preprocessor, and the name it was carrying, cpp,
# belonged to a different program; the driver has always run it as
# pass0, and the directory says so now too.
#
# ccc runs this; nobody types it, so it goes into /libexec and has no
# man page.  The object list is spelled out because this make has no
# wildcard.
#
# vim: tabstop=4 shiftwidth=4 noexpandtab:

CC	= ccc
#
# The compiler's own runtime, fmtlong and fmtstr.  ccc adds crt0.o,
# libc.a and libunix.a out of /lib/z80 or /lib/z280 by itself and knows
# nothing about this one, so it has to be named - the GNUmakefile beside
# this does the same.  Without it the link ends at _fmtlong and _fmtstr.
#
LIBS	= /lib/z280/libccc.a
#
# -O is the peephole pass.  The cross build passes it too - see
# GNUmakefile.inc, which explains why it is not optional on a machine
# where the heap is whatever is left of 64k after the image.
#
# kwlook is the hand-tuned Z80 routine in asmkw.s; kw.c keeps only the
# portable C, guarded to the host build, so asmkw.o is the one that
# provides _kwlook here.
#
CFLAGS	= -O -2
LIBEXEC	= /libexec
PROG	= pass02
COBJS	= arena.o cfold.o cpp.o emit.o filtutil.o flt.o io.o knr.o kw.o \
	kwtab.o lex.o lexdata.o macro.o norm.o normdecl.o normdecl2.o tdsrc.o util.o
AOBJS	= asmkw.o
OBJS	= $(COBJS) $(AOBJS)

all:
	@if /bin/sh -c /bin/z280 >/dev/null 2>&1; then make $(PROG); else /bin/true; fi

$(PROG): $(OBJS)
	$(CC) $(CFLAGS) -o $@ $(OBJS) $(LIBS)

#
# One entry for every object: $* is the target without its suffix, so
# this reads as "each of these comes from the .c of the same name".
# Assembly objects get their own list, so the .c rule does not reach
# them.
#
$(COBJS): $*.c
	$(CC) $(CFLAGS) -c $*.c

$(AOBJS): $*.s
	$(CC) $(CFLAGS) -c $*.s

install:
	@if /bin/sh -c /bin/z280 >/dev/null 2>&1; then make $(PROG)-install; else /bin/true; fi

$(PROG)-install: $(PROG)
	mkdir -p $(LIBEXEC)
	cp $(PROG) $(LIBEXEC)/$(PROG)

clean:
	rm -f $(OBJS) *.nam *.tok *.x

clobber: clean
	rm -f $(PROG)

#
# verify - the inverse of install: every installed artifact against
# the one this build just produced.  Run it after a clobber and a
# second build to prove the rebuild matches what the first
# generation installed.
#
verify:
	@if /bin/sh -c /bin/z280 >/dev/null 2>&1; then make $(PROG)-verify; else /bin/true; fi

$(PROG)-verify: $(PROG)
	cmp $(PROG) $(LIBEXEC)/$(PROG)
