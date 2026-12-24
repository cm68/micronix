#
# cross build for ccc - the driver: runs cpp, c0, c1, asz, peep and ld
#
# cmd/ccc/GNUmakefile
#
# The compiler is moving into this tree and this is the shape it has:
# one directory per pass and per tool.  The source lives here.
#
# IT IS IN cmd/GNUmakefile's DIRS NOW, and it builds both ways: with
# gcc -m32 for the host, and with ccc for the Z80.
#
# -DCCC IS WHAT MAKES IT THE NATIVE DRIVER, and it is the whole
# difference between the two builds of this file.  ccc.c reads
#
#	#ifdef CCC
#	    sprintf(ld_path, "%s/ld", libexecdir);
#	#else
#	    sprintf(ld_path, "%s/mxld", libexecdir);
#	#endif
#
# because on the host "ld" is the host's linker and this is not it,
# and on micronix it is the system's own.  Without the flag this
# builds a micronix binary that goes looking for a linker called mxld
# - a name that only means anything on the machine it is not running
# on.  The flag was set by hand until now, and a hand-built binary
# left in this directory was the only reason it had ever been right.
#
# vim: tabstop=4 shiftwidth=4 noexpandtab:

DEPTH	= ../..
DIR	= ccc
CLASS	= cmd

CCFLAGS	= -m micronix -DCCC

CSRCS	= ccc.c

MANSRCS	= ccc.1

include $(DEPTH)/GNUmakefile.inc

#
# The CP/M driver.  Same source with CPM defined: no fork/exec, a
# CCC.SUB writer with SUBMIT's ':' prefixes, and the pass names
# without paths.  Built with the tree's ccc for the CP/M target;
# ccc.com is a raw image because the driver links with ld -R.
#
cpm: ccc.c
	$(CCC) -m cpm -O -DCCC -o ccc.com ccc.c

#
# and the host driver: the same source without -DCCC, so it looks for
# mxld rather than ld - on this machine "ld" is the host's linker and
# emphatically not ours.  It goes in bin and not libexec, being the
# one part of the compiler a person types.
#
# DEFBIN, DEFLIB and DEFLIBEXEC are the driver's fallback when argv[0]
# carries no slash and says nothing about where it was found - the
# ordinary case for a compiler on the path.  ccc.c defaults them to
# /bin /lib /libexec, which is Micronix's layout; a host driver has to
# look in the install prefix instead, or "mxccc foo.c" hunts for the
# assembler in /bin.  The runtime is namespaced under ccc/ (LIBSUF in
# ccc.c), so DEFLIB points into $(PREFIX)/ccc.  The cross build below
# does not set them - there the defaults are right.
#
PREFIX		?= /usr/local
HOSTPROG	= mxccc
HOSTBIN		= bin
HOSTDEFS	=
HOSTWARNS	= -Wall
HOSTCFLAGS	= -m32 $(HOSTDEBUG) $(HOSTWARNS) -I. -I$(DEPTH)/lib/libccc \
		  -DDEFBIN='"$(PREFIX)/bin"' \
		  -DDEFLIB='"$(PREFIX)/ccc/lib"' \
		  -DDEFLIBEXEC='"$(PREFIX)/libexec"'

include $(DEPTH)/libexec/host.mk
