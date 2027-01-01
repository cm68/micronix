#
# cross build for the architecture predicates
#
# cmd/arch/GNUmakefile
#
# Same program compiled once per instruction set, under the name of
# that architecture.  The format's arch byte is the test: /bin/z80
# runs on a Z80 and on a Z280; /bin/z280 runs only where Z280 code can
# run and fails to exec elsewhere.  Only the architectures this
# compiler targets have a binary; add another to TARGETS when one does.
#
# vim: tabstop=4 shiftwidth=4 noexpandtab:

DEPTH	= ../..
DIR	= arch
CLASS	= cmd

TARGET	= z80
TARGETS	= z280
OBJS	= cpu.o
CSRCS	= cpu.c
CLEANMORE = z280.o

OWN_INSTALL = 1

include $(DEPTH)/GNUmakefile.inc

Z2TREELIBS = $(DEPTH)/lib/libc/z280/libc.a $(DEPTH)/lib/libunix/z280/libunix.a

z280.o: cpu.c
	$(CCC) -2 $(CCFLAGS) $(INC) -c -o z280.o cpu.c

z280: z280.o
	$(CCC) -2 $(CCFLAGS) -o z280 z280.o $(LIBS) $(Z2TREELIBS)

install: $(TARGET) $(TARGETS)
	$(RECURSE)
	mkdir -p $(INSTDIR)
	rm -f $(INSTDIR)/z80 $(INSTDIR)/z280
	cp z80 $(INSTDIR)/z80
	cp z280 $(INSTDIR)/z280
	$(INSTALLMAN)
