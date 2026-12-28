#
# floattest - the float runtime and formatted I/O harness
#
# A guest harness, not a command: it is built where a run needs it and
# is never installed.  src/micronix/cmd does not recurse into here.
#
# libfloat.a is named directly rather than through -lfloat so a test
# always runs against the library this tree just built, not a stale
# copy the driver might find first.
#
DEPTH	= ../..
DIR	= floattest
CLASS	= test

CSRCS	= floattest.c
EXTRA	= badmix.c
LIBS	= $(DEPTH)/lib/libfloat/z80/libfloat.a

include $(DEPTH)/GNUmakefile.inc

test: install bad
	$(HOSTROOT)/src/usersim/sim -d $(ROOT) /bin/$(TARGET)

#
# The negative test has to fail for the right reason, not because a
# header or the compiler is missing.
#
bad:
	@if $(CCC) $(CCFLAGS) $(INC) -c badmix.c > badmix.out 2> badmix.err; then \
		echo "BADMIX: compiled, expected mixed float and non-float"; \
		rm -f badmix.o badmix.s badmix.out badmix.err; \
		exit 1; \
	fi
	@grep -q "mixed float and non-float" badmix.err || \
		(echo "BADMIX: wrong diagnostic"; cat badmix.err; \
		 rm -f badmix.o badmix.s badmix.out badmix.err; exit 1)
	@rm -f badmix.o badmix.s badmix.out badmix.err
	@echo "BADMIX OK"
