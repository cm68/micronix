#
# makefile for c0
#
# micronix/libexec/c0/makefile
#
# The native build: this runs inside micronix, under the make in
# cmd/make, against the compiler in /bin/ccc.  The GNUmakefile beside
# it cross builds the same program on the host.
#
# The first pass: the parser and the AST writer.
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
LIBEXEC	= /libexec
PROG	= c02
OBJS	= decl.o declparse.o declare.o error.o eutil.o expr.o fold.o init.o \
	istream.o lexread.o name.o outast.o outfn.o outh.o parse.o \
	pass1.o pblock.o pfx.o post.o pstmt2.o regalloc.o skip.o swcnt.o \
	tparse.o type.o util.o

all:
	@if /bin/sh -c /bin/z280 >/dev/null 2>&1; then make $(PROG); else /bin/true; fi

$(PROG): $(OBJS)
	$(CC) $(CFLAGS) -o $@ $(OBJS) $(LIBS)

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
	cp $(PROG) $(LIBEXEC)/c02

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
	cmp $(PROG) $(LIBEXEC)/c02
