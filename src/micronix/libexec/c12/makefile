#
# makefile for c1
#
# micronix/libexec/c1/makefile
#
# The native build: this runs inside micronix, under the make in
# cmd/make, against the compiler in /bin/ccc.  The GNUmakefile beside
# it cross builds the same program on the host.
#
# The second pass: the code generator.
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
CFLAGS	= -O -2
GENCFLAGS = -O
LIBEXEC	= /libexec
PROG	= c12
OBJS	= astio.o expr.o label.o lower.o match.o parseast.o pass2.o rewrite.o rules.o ruleidx.o

all:
	@if /bin/sh -c /bin/z280 >/dev/null 2>&1; then make $(PROG); else /bin/true; fi

$(PROG): $(OBJS)
	$(CC) $(CFLAGS) -o $@ $(OBJS) $(LIBS)

#
# mkruleidx writes the rule index from the rule table - see mkruleidx.c.
# It links rules.o so it walks the very table it indexes, and refuses to
# write anything if any opcode's rules are not one unbroken run, so a
# misfiled rule stops the build instead of never being tried.  Built
# natively, with ccc, because on this machine ccc's target is this
# machine.
#
#
# The generator sees two fields the pass does not - the root op and the
# replacement op - so it cannot link the pass's rules.o: that object is
# built without RULEGEN and lays struct rule out one shape smaller.  A
# generator linked against it walks the table at the wrong stride and
# writes an index with almost no runs in it, and the pass built from
# that index then has no rule to match.  Build a second rules object
# with RULEGEN for the generator alone.
#
rulesgen.o: rules.c rules.h pass2.h opcodes.h lexops.h
	$(CC) $(GENCFLAGS) -DRULEGEN -c rules.c -o rulesgen.o

mkruleidx: mkruleidx.c rulesgen.o
	$(CC) $(GENCFLAGS) -DRULEGEN -o $@ mkruleidx.c rulesgen.o

#
# Write beside the target and move it over only when the generator
# returned zero.  A redirect straight at ruleidx.c truncates the good
# file first and leaves a partial or empty one behind when the disk
# fills, which a later make then treats as up to date.
#
ruleidx.c: mkruleidx rules.c
	./mkruleidx > ruleidx.c.tmp
	mv ruleidx.c.tmp ruleidx.c

#
# One entry for every object: $* is the target without its suffix, so
# this reads as "each of these comes from the .c of the same name".
#
$(OBJS): $*.c
	$(CC) $(CFLAGS) -c $*.c

install:
	@if /bin/sh -c /bin/z280 >/dev/null 2>&1; then make $(PROG)-install; else /bin/true; fi

$(PROG)-install: $(PROG)
	mkdir -p $(LIBEXEC)
	cp $(PROG) $(LIBEXEC)/c12

clean:
	rm -f $(OBJS) rulesgen.o mkruleidx.o mkruleidx ruleidx.c ruleidx.c.tmp \
		*.nam *.tok *.x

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
	cmp $(PROG) $(LIBEXEC)/c12
