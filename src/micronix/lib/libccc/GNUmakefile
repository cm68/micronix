#
# cross build for libccc
#
# lib/libccc/GNUmakefile
#
# The compiler's own runtime: fmtlong and libutil, which every pass
# calls and none of them contains.  cpp, c0 and c1 compiled here long
# before this directory existed and then failed to link on _fmtlong
# and _fmtstr, because there was nothing in the tree to link them
# against.
#
# The sources live here.
#
# Built twice, like the passes that link it: libccc.a is the Z80
# archive, built with ccc, and libccc-host.a is the same sources
# built by the machine's own cc for the host compiler.  See
# libexec/host.mk for why both exist.
#
# vim: tabstop=4 shiftwidth=4 noexpandtab:

DEPTH	= ../..
DIR	= libccc
CLASS	= lib
TARGET	= z80/libccc.a


HSRCS	= astops.h astuse.h format.h libutil.h

CSRCS	= libutil.c fmtlong.c

#
# Z280 variant: the same support code compiled with -2, linked by the
# Z280 passes (pass02/c02/c12/peep2).
#
Z2OBJS	= libutil.2.o fmtlong.2.o
Z2TARGET = z280/libccc.a
TARGETS	= $(Z2TARGET)
CLEANMORE = $(Z2OBJS)
INSTALLMORE = mkdir -p $(LIBINSTDIR)/z280; rm -f $(LIBINSTDIR)/z280/libccc.a; cp $(Z2TARGET) $(LIBINSTDIR)/z280/libccc.a

include $(DEPTH)/GNUmakefile.inc

%.2.o: %.c
	$(CCC) -2 $(CCFLAGS) $(INC) -c -o $@ $<

$(Z2OBJS): $(HSRCS)

$(Z2TARGET): $(Z2OBJS)
	mkdir -p $(dir $@)
	rm -f $@
	$(LIB) cr $@ $(Z2OBJS)

HOSTCC		?= gcc
HOSTCFLAGS	?= -m32 -ggdb3 -O0 -DDEBUG -Wall -std=gnu89 -I.
#
# permalloc comes with the host archive and not the Z80 one.  It has
# one source, in libc, and a Z80 link resolves it out of libc.a - but
# the host passes have no libc.a to reach into, and every one of them
# calls it.
#
HOSTOBJS	= $(CSRCS:.c=.ho) permalloc.ho

%.ho: %.c
	$(HOSTCC) $(HOSTCFLAGS) -c $< -o $@

permalloc.ho: $(DEPTH)/lib/libc/permaloc.c
	$(HOSTCC) $(HOSTCFLAGS) -c $< -o $@

libccc-host.a: $(HOSTOBJS)
	rm -f $@
	ar cr $@ $(HOSTOBJS)

.PHONY: host hostclean
host: libccc-host.a

hostclean:
	rm -f $(HOSTOBJS) libccc-host.a

# clobber takes the host archive too, so a clobbered tree is a clean
# checkout (see libexec/host.mk).
clobber: hostclean
