#
# makefile for reset
#
# micronix/cmd/reset/makefile
#
# The native build: this runs inside micronix, under the make in
# cmd/make.  The command is a shell script, so there is nothing to
# compile; all copies the source under its installed name, and clobber
# removes only that copy.
#
# vim: tabstop=4 shiftwidth=4 noexpandtab:

BIN	= /bin
MAN	= reset.1
MANDIR	= /usr/man/man1
PROG	= reset
SCRIPT	= reset.sh

all: $(PROG)

$(PROG): $(SCRIPT)
	cp $(SCRIPT) $(PROG)
	chmod 755 $(PROG)

install: $(PROG)
	mkdir -p $(BIN)
	rm -f $(BIN)/$(PROG)
	cp $(PROG) $(BIN)/$(PROG)
	chmod 755 $(BIN)/$(PROG)
	mkdir -p $(MANDIR)
	cp $(MAN) $(MANDIR)/$(MAN)

clean:
	rm -f $(PROG) *.nam *.tok *.x

clobber: clean

#
# verify - the inverse of install: every installed artifact against
# the one this build just produced.
#
verify: $(PROG)
	cmp $(PROG) $(BIN)/$(PROG)
	cmp $(MAN) $(MANDIR)/$(MAN)
