#
# native build for debug
#
# cmd/debug/makefile
#
# This is the build that runs inside micronix; the GNUmakefile beside
# it is the cross build on the host.
#
# vim: tabstop=4 shiftwidth=4 noexpandtab:

CC	= ccc
CFLAGS	= -O
BIN	= /bin
MAN	= debug.1
MANDIR	= /usr/man/man1
PROG	= debug
OBJS	= debug.o z80lib.o mnixlib.o

all: $(PROG)

$(PROG): $(OBJS)
	$(CC) $(CFLAGS) -o $@ $(OBJS)

install: $(PROG)
	mkdir -p $(BIN)
	cp $(PROG) $(BIN)/$(PROG)
	mkdir -p $(MANDIR)
	cp $(MAN) $(MANDIR)/$(MAN)

clean:
	rm -f $(OBJS) z80dis.o *.nam *.tok *.x

clobber: clean
	rm -f $(PROG)

#
# verify - the inverse of install.  Run it after a clobber and a second
# build to prove the rebuild matches what the first generation installed.
#
verify: $(PROG)
	cmp $(PROG) $(BIN)/$(PROG)
	cmp $(MAN) $(MANDIR)/$(MAN)
