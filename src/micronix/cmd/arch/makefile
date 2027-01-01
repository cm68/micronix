#
# makefile for the architecture predicates
#
# micronix/cmd/arch/makefile
#
# The native build: the Z80 predicate always builds; the Z280 one is
# built only on a processor that can run Z280 code, tested by running
# the already-installed /bin/z280 predicate itself.  On a Z80 the
# kernel refuses the Z280 executable and the test is false, so the
# Z280 predicate is left as installed by the bootstrap.
#
# vim: tabstop=4 shiftwidth=4 noexpandtab:

CC	= ccc
CFLAGS	= -O
BIN	= /bin
PROG	= z80
Z2PROG	= z280

all:
	@if /bin/sh -c /bin/z280 >/dev/null 2>&1; then make $(PROG) $(Z2PROG); else make $(PROG); fi

$(PROG): cpu.c
	$(CC) $(CFLAGS) -o $@ cpu.c

$(Z2PROG): cpu.c
	$(CC) -2 $(CFLAGS) -o $@ cpu.c

install:
	@if /bin/sh -c /bin/z280 >/dev/null 2>&1; then make $(PROG) $(Z2PROG); else make $(PROG); fi
	mkdir -p $(BIN)
	cp $(PROG) $(BIN)/$(PROG)
	@if /bin/sh -c /bin/z280 >/dev/null 2>&1; then cp $(Z2PROG) $(BIN)/$(Z2PROG); else /bin/true; fi

clean:
	rm -f cpu.o z280.o $(PROG) $(Z2PROG) *.nam *.tok *.x

clobber: clean

verify:
	@if /bin/sh -c /bin/z280 >/dev/null 2>&1; then make $(PROG) $(Z2PROG); else make $(PROG); fi
	cmp $(PROG) $(BIN)/$(PROG)
	@if /bin/sh -c /bin/z280 >/dev/null 2>&1; then cmp $(Z2PROG) $(BIN)/$(Z2PROG); else /bin/true; fi
