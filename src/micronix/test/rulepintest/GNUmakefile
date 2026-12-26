#
# rulepintest - runtime harness for pass2 rules and spill lowering
#
# A guest harness, not a command: it is built where a run needs it and
# is never installed.  src/micronix/cmd does not recurse into here.
#
DEPTH	= ../..
DIR	= rulepintest
CLASS	= test

# The pointer-shaped rule pins are ccc-only.
CCFLAGS	= -m micronix -O -DCCC
CSRCS	= rulepintest.c

include $(DEPTH)/GNUmakefile.inc

test: install
	$(HOSTROOT)/src/usersim/sim -d $(ROOT) /bin/$(TARGET)
