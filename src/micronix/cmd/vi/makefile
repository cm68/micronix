#
# makefile for vi
#
# micronix/cmd/vi/makefile
#
# The vi command set over MINCE's virtual buffer.  The buffer is
# paged; /tmp/vi.<pid>.swp holds the pages that are not in memory, so
# the file is not limited to the 64K address space.  vi.c is the
# command set and viex.c the ex layer; the split keeps each source
# inside what pass0 can hold on the 64K machine.
#
# vim: tabstop=4 shiftwidth=4 noexpandtab:

CC	= ccc
CFLAGS	= -O
BIN	= /bin
MAN	= vi.1
MANDIR	= /usr/man/man1
PROG	= vi

HDRS	= vi.h std.h flags.h trace.h proto.h mince.h vbuff.h

OBJS	= vi.o viex.o vbuff.o vbuff1.o vbuff2.o term.o sysdep.o support.o regex.o

all: $(PROG)

$(PROG): $(OBJS)
	$(CC) $(CFLAGS) -o $@ $(OBJS)

$(OBJS): $(HDRS)

install: $(PROG)
	mkdir -p $(BIN)
	cp $(PROG) $(BIN)/vi
	mkdir -p $(MANDIR)
	cp $(MAN) $(MANDIR)/$(MAN)

clean:
	rm -f $(OBJS) *.nam *.tok *.x

clobber: clean
	rm -f $(PROG)

verify: $(PROG)
	cmp $(PROG) $(BIN)/vi
	cmp $(MAN) $(MANDIR)/$(MAN)
