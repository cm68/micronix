#
# makefile for mince
#
# micronix/cmd/mince/makefile
#
# The native build: this runs inside micronix, under the make in
# cmd/make, against the compiler in /bin/ccc.  The GNUmakefile beside
# it cross builds the same program on the host.
#
# MINCE is the Mark of the Unicorn screen editor.  This is the SMALL
# shape: nine buffers, short names, five pages of virtual buffer in
# memory and the rest in /tmp/mince.swp.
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
MAN	= mince.1
MANDIR	= /usr/man/man1
PROG	= mince

HDRS	= std.h flags.h trace.h proto.h mince.h vbuff.h

OBJS	= bind.o comm1.o comm2.o comm3.o mince.o supp.o term.o \
	  vbuff.o vbuff1.o vbuff2.o support.o sysdep.o

all: $(PROG)

$(PROG): $(OBJS)
	$(CC) $(CFLAGS) -o $@ $(OBJS)

$(OBJS): $(HDRS)

install: $(PROG)
	mkdir -p $(BIN)
	cp $(PROG) $(BIN)/mince
	mkdir -p $(MANDIR)
	cp $(MAN) $(MANDIR)/$(MAN)

clean:
	rm -f $(OBJS) *.nam *.tok *.x

clobber: clean
	rm -f $(PROG)

#
# verify - the inverse of install: the binary this build produced
# against the one the first generation installed.
#
verify: $(PROG)
	cmp $(PROG) $(BIN)/mince
	cmp $(MAN) $(MANDIR)/$(MAN)
