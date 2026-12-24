#
# bitfieldtest - runtime harness for struct bitfields
#
# A guest harness, not a command: it is built where a run needs it and
# is never installed.  src/micronix/cmd does not recurse into here.
#
DEPTH	= ../..
DIR	= bitfieldtest
CLASS	= test

CSRCS	= bitfieldtest.c

include $(DEPTH)/GNUmakefile.inc

test: install
	$(HOSTROOT)/src/usersim/sim -d $(ROOT) /bin/$(TARGET)
