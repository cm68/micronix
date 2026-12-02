#
# makefile for stevie
#
# micronix/cmd/stevie/makefile
#
# The native build: this runs inside micronix, under the make in
# cmd/make, against the compiler in /bin/ccc.  The GNUmakefile beside
# it cross builds the same program on the host.
#
# STevie is Tim Thompson's screen editor.  It went into this tree as
# vi; the directory, binary and page now carry its own name, and vi
# remains an installed alias for the commands that still name it.
#
# vim: tabstop=4 shiftwidth=4 noexpandtab:

CC	= ccc
#
# -O is the peephole pass.  The cross build passes it too - see
# GNUmakefile.inc, which explains why it is not optional on a machine
# where the heap is whatever is left of 64k after the image.
#
CFLAGS	= -O
BIN	= /bin
MAN1	= stevie.1
MAN2	= vi.1
MANDIR	= /usr/man/man1
PROG	= stevie
HDRS	= stevie.h
LIBS	= -lutil
OBJS	= cmdline.o edit.o linefunc.o main.o misccmds.o normal.o \
	window.o

all: $(PROG)

$(PROG): $(OBJS)
	$(CC) $(CFLAGS) -o $@ $(OBJS) $(LIBS)

$(OBJS): $(HDRS)

install: $(PROG)
	mkdir -p $(BIN)
	cp $(PROG) $(BIN)/stevie
	rm -f $(BIN)/vi
	ln $(BIN)/stevie $(BIN)/vi
	mkdir -p $(MANDIR)
	cp $(MAN1) $(MANDIR)/$(MAN1)
	cp $(MAN2) $(MANDIR)/$(MAN2)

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
verify: $(PROG)
	cmp $(PROG) $(BIN)/stevie
	cmp $(PROG) $(BIN)/vi
	cmp $(MAN1) $(MANDIR)/$(MAN1)
	cmp $(MAN2) $(MANDIR)/$(MAN2)
