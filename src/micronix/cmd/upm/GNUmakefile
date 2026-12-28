#
# cross build for upm
#
# cmd/upm/GNUmakefile
#
# upm's code must sit above the CP/M TPA - a .com is loaded at 0100 and
# runs there, so upm's own text and data have to be higher.  Three things
# follow from that, and all three are why this makefile does not just use
# the generic rules:
#
#   - the crt is upmhead.s (start, entry, bios, tint), not lib/libunix's
#     crt0, and it has to be the FIRST object so start lands at the text
#     base;
#   - the link drives ld directly with -Ttext=0xd500.  ccc would add
#     crt0.o (whose start would clash with upmhead's) and -Ttext=0x100
#     (which would load upm on top of the TPA);
#   - the source is two translation units.  The original divides upm at
#     the TPA boundary - the CCP is data at 0100, where a loaded .com
#     clobbers it and a warm boot puts it back; the BDOS resident is
#     text at the top.  ccc emits one object per .c with every function
#     in .text, so the halves have to be separate sources, and each is
#     folded to a single segment with -r -Stext / -r -Sdata before the
#     link.  upm.h says which half owns what.
#
# 0xd500 is not the original's d645: the reconstruction's resident
# text is larger than the Whitesmith original's, and the CP/M 3 exact
# file-size support adds to it.  It ends near fe40, which leaves about
# 440 bytes below ffff for the host stack; the BDOS handlers themselves
# run on the 512-byte _stack inside the image.  Lower the base if that
# margin ever gets too thin, at the cost of the same number of TPA bytes.
#
# upm.ctl and upm.dis are data, not sources, and are not shipped by the
# update rule - the same as init's.
#
# vim: tabstop=4 shiftwidth=4 noexpandtab:

DEPTH	= ../..
DIR	= upm
CLASS	= cmd

# the crt first, so start is at the text base; the syscall stubs before
# the upm halves so they win over libunix's RST-based ones
OBJS	= upmhead.o upmsys.o upm_res.o upm_res2.o upm_ccp.o


HSRCS	= upm.h
MANSRCS	= upm.1

CSRCS	= upm_res.c upm_res2.c upm_ccp.c
ASSRCS	= upmhead.s upmsys.s
OBJS	= $(ASSRCS:.s=.o) $(CSRCS:.c=.o)

# upm links with ld directly at a fixed text base, not with the generic
# ccc link rule.
OWN_TARGET = 1

include $(DEPTH)/GNUmakefile.inc

LIBC	= $(DEPTH)/lib/libc/z80/libc.a
LIBU	= $(DEPTH)/lib/libunix/z80/libunix.a

# The two halves, the resident one in two units.  -r -Stext folds a
# resident object's every section into its text segment and -r -Sdata
# does the same for the CCP's data segment, which is what lets the -T
# options below put them at 0xd500 and 0100 with the linker alone.
# Rebuild every unit when upm.h changes, since it is what tells them
# which symbols the others define.
upm_res.o: upm_res.c upm.h
	$(CCC) $(CCFLAGS) $(INC) -c upm_res.c -o upm_res.rel
	$(BIN)/mxld -r -Stext -o upm_res.o upm_res.rel

# The rest of the resident half.  The resident source is one c0 run per
# translation unit, and the whole of it overflows c0's 64K on the machine
# that rebuilds upm; upm_res.c stops at the split and resumes here.  It is
# folded into text the same way and linked right after upm_res.o, which
# keeps every function in the order the disassembly gave it.
upm_res2.o: upm_res2.c upm.h
	$(CCC) $(CCFLAGS) $(INC) -c upm_res2.c -o upm_res2.rel
	$(BIN)/mxld -r -Stext -o upm_res2.o upm_res2.rel

upm_ccp.o: upm_ccp.c upm.h
	$(CCC) $(CCFLAGS) $(INC) -c upm_ccp.c -o upm_ccp.rel
	$(BIN)/mxld -r -Sdata -o upm_ccp.o upm_ccp.rel

# the generic rule links with ccc; upm links with ld, directly.  text
# ends at fc00-ish so the stack below ffff has the room the original
# gave it; data at 0100 (the CP/M TPA base).  The reconstruction's text
# is larger than the Whitesmith original's, so its base is lower than
# d645 - the TPA it leaves is still ~53k, which is the point.
#
# upm_res.o contributes no data and upm_ccp.o no text, so the CCP's data
# segment is the first one in the link and lands at 0100 exactly.
$(TARGET): $(OBJS) $(TREELIBS)
	$(BIN)/mxld -o $(TARGET) -Ttext=0xd500 -Tdata=0x0100 \
		$(OBJS) $(LIBC) $(LIBU) $(LIBC)
