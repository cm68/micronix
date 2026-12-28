#
# cross build for pass0
#
# libexec/pass0/GNUmakefile
#
# ccc's first pass: the lexer and the normalizer, which emits the .x
# lexeme stream that c0 reads.  Not a preprocessor, whatever name it
# used to carry.  The sources inside are still cpp.c and cpp.h,
# because that is what they have always been called.
#
# vim: tabstop=4 shiftwidth=4 noexpandtab:

DEPTH	= ../..
DIR	= pass02
CLASS	= libexec

#
# Not /bin.  ccc runs this; nobody types it.
#
BINDIR	= /libexec

#
# The driver runs it by the name pass0, and every other pass is called
# after itself - ccc.c builds this path as libexecdir + "/pass0".  The
# cross build used to leave a /libexec/cpp that nothing ever executed.
#
INSTNAME = pass02

#
# The compiler's own runtime: fmtlong and libutil.  Every pass calls
# them and none of them contains them, which is what left this
# undefined at _fmtlong and _fmtstr before lib/libccc existed.
#
#
# Z280 pass: generated code and runtime ABI are Z280, so compile with
# -2 and link the Z280 support archive.
#
CCFLAGS = -m micronix -O -2
TREELIBS = $(DEPTH)/lib/libc/z280/libc.a $(DEPTH)/lib/libunix/z280/libunix.a
LIBS	= $(DEPTH)/lib/libccc/z280/libccc.a

#
# Spelled out, because the wildcard is wrong here in three ways: it
# would sweep in dbgtags.c, which cpp.c includes rather than compiles;
# and mkkw.c and xdump.c, which are programs of their own with their
# own main - the Z80 link said so, twice over, as duplicate _main.
#


HSRCS	= astops.h cpp.h debug.h format.h flt.h lexeme.h lexops.h libutil.h \
	 normdef.h sys.h

CSRCS	= arena.c cfold.c cpp.c emit.c filtutil.c flt.c io.c knr.c kw.c kwtab.c \
	 lex.c lexdata.c macro.c norm.c normdecl.c normdecl2.c tdsrc.c util.c
ASSRCS	= asmkw.s

include $(DEPTH)/GNUmakefile.inc

#
# and the same sources built for this machine: the cross compiler
# everything else in the tree is compiled by.  See libexec/host.mk.
#
#
# c89 and not gnu89, and the builtin-mismatch warning off:
# cpp declares strdup itself, as it must - it has to compile with a
# compiler whose library does not.
#
HOSTWARNS = -Wall -Wno-builtin-declaration-mismatch -Werror=declaration-after-statement
HOSTCFLAGS = -m32 -std=c89 $(HOSTDEBUG) $(HOSTDEFS) $(HOSTWARNS) -I. -I$(DEPTH)/lib/libccc
HOSTSRCS = $(CSRCS)
HOSTPROG = mxpass02

include $(DEPTH)/libexec/host.mk
