#
# libcpm - the CP/M system call library, and crtcpm to start it
#
# lib/libcpm/GNUmakefile
#
# The compiler targets two systems.  Micronix is the one it runs on
# and libunix is that system's call layer; CP/M is the other, and this
# is that one - a program built with "ccc -m cpm" is linked against
# libcpm.a and started by crtcpm.o instead of libunix.a and crt0.o.
#
# The driver chooses between them, so nothing in a source has to: -m
# picks the runtime, the include path and the target flag, and the
# headers a program includes are the same headers either way.  That
# is what makes the C library's set unambiguous - the ambiguity that
# would otherwise live in the sources lives in one place, in ccc.c.
#
# THE POINT IS CROSS COMPILATION FROM MICRONIX.  The compiler runs on
# micronix and can produce a CP/M object there, which is why this has
# to be in this tree and built by this tree's compiler rather than
# borrowed from the host.
#
# crtcpm.o is not in the archive.  It is the startup object, named by
# the driver on the link line, and an archive member is only pulled
# in to satisfy a reference - which nothing makes to a start symbol.
#
# vim: tabstop=4 shiftwidth=4 noexpandtab:
#

#
# -m cpm, because this is the CP/M runtime.  The default is micronix,
# and building the CP/M library for micronix is a contradiction that
# links and then does the wrong system calls.
#
CCFLAGS	= -m cpm -O
# The CP/M stdio.h, not lib/include's Micronix one: the FILE layout
# and _IOBINARY are the CP/M layer's, and stdio.c is that layer.
INC	= -i$(DEPTH)/cpm/include

DEPTH	= ../..
DIR	= libcpm
CLASS	= lib
TARGET	= libcpm.a

#
# The compiler passes need a runtime, not a general CP/M C library.
# Only the calls a pass makes are here: regular-file open/create/read/
# write/seek/close, sbrk, exit and the signal/alarm stubs.  No stdio,
# no device names, no user areas.  The old general library's sources
# are still in this directory but are not built; the pass surface is
# p1cpm.c and p1cpm.s.
#
CSRCS	= p1cpm.c p1drv.c stdio.c
ASSRCS	= p1cpm_s.s
TARGETS	= crtcpm.o libcpmp.a

#
# The code generators (c0 and c1) open only the driver's CCCn files on
# the current drive.  They do not need the drive/user idiom, and on a
# 62K TPA the few hundred bytes it costs are the difference between
# c1 building fold.c and not.  libcpmp.a is the same file layer with
# that part compiled out; libcpm.a stays the full runtime for the
# driver, the tools and pass0, which do handle include drives.
#
libcpmp.a: p1cpmp.o p1cpm_s.o
	rm -f $@
	$(LIB) cr $@ p1cpmp.o p1cpm_s.o

p1cpmp.o: p1cpm.c
	$(CCC) $(CCFLAGS) -DCPM_NOUSER $(INC) -c -o $@ $<

include $(DEPTH)/GNUmakefile.inc

#
# The CP/M runtime goes under /lib/cpm, not /lib beside libunix.a, so a
# target directory is self-contained.  Point LIBINSTDIR at that tree
# and the archive install below puts libcpm.a there; crtcpm.o and the
# CP/M copy of the (target-independent) libc.a are not the archive
# target, so installcpm ships them.
#
LIBINSTDIR = $(ROOT)/lib/cpm

install: installcpm

installcpm: crtcpm.o
	mkdir -p $(LIBINSTDIR)
	cp crtcpm.o $(LIBINSTDIR)/crtcpm.o
	cp ../libc/libc.a $(LIBINSTDIR)/libc.a
