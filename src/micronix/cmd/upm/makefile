#
# makefile for upm
#
# micronix/cmd/upm/makefile
#
# The native build: this runs inside micronix, under the make in
# cmd/make, against the compiler in /bin/ccc.  The GNUmakefile beside
# it cross builds the same program on the host.
#
# THIS IS NOT THE USUAL STUB, for the reason the GNUmakefile beside it
# is not either: upm's code has to sit above the CP/M TPA.  A .com is
# loaded at 0100 and runs there, so upm's own text and data have to be
# higher.  Three things follow, in both builds:
#
#   - the crt is upmhead.s (start, entry, bios, tint), not lib/libunix's
#     crt0, and it has to be the FIRST object so start lands at the
#     text base;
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
# This file was written so that the guest can rebuild upm: it was in
# the cross DIRS and not in cmd/makefile's list, so /bin/upm was a
# ccc-built copy the machine itself had no rule to make.
#
# vim: tabstop=4 shiftwidth=4 noexpandtab:

CC	= ccc
#
# -O is the peephole pass.  The cross build passes it too - see
# GNUmakefile.inc, which explains why it is not optional on a machine
# where the heap is whatever is left of 64k after the image.
#
CFLAGS	= -O
LD	= ld
BIN	= /bin
MAN	= upm.1
MANDIR	= /usr/man/man1
PROG	= upm

#
# the crt first, so start is at the text base; the syscall stubs before
# the upm halves so they win over libunix's RST-based ones
#
OBJS	= upmhead.o upmsys.o upm_res.o upm_res2.o upm_ccp.o
LIBC	= /lib/z80/libc.a
LIBU	= /lib/z80/libunix.a

all: $(PROG)

upmhead.o: upmhead.s
	$(CC) $(CFLAGS) -c upmhead.s

upmsys.o: upmsys.s
	$(CC) $(CFLAGS) -c upmsys.s

#
# The two halves, the resident one in two units.  -r -Stext folds a
# resident object's every section into its text segment and -r -Sdata
# does the same for the CCP's data segment, which is what lets the -T
# options below put them at 0xd500 and 0100 with the linker alone.
# Rebuild every unit when upm.h changes, since it is what tells them
# which symbols the others define.
#
upm_res.o: upm_res.c upm.h
	$(CC) $(CFLAGS) -c upm_res.c -o upm_res.rel
	$(LD) -r -Stext -o upm_res.o upm_res.rel

#
# upm_res2.o is the rest of the resident half.  The resident source is
# one c0 run per translation unit, and the whole of it overflows c0's
# 64K on this machine, so the file stops at the boundary the split
# carries and resumes in upm_res2.c.  It is folded into text the same
# way and linked right after upm_res.o, which keeps every function in
# the order the disassembly gave it.
#
upm_res2.o: upm_res2.c upm.h
	$(CC) $(CFLAGS) -c upm_res2.c -o upm_res2.rel
	$(LD) -r -Stext -o upm_res2.o upm_res2.rel

upm_ccp.o: upm_ccp.c upm.h
	$(CC) $(CFLAGS) -c upm_ccp.c -o upm_ccp.rel
	$(LD) -r -Sdata -o upm_ccp.o upm_ccp.rel

#
# The generic rule links with ccc; upm links with ld, directly.  Text
# ends at fc00-ish so the stack below ffff has the room the original
# gave it; data at 0100 (the CP/M TPA base).
#
# upm_res.o contributes no data and upm_ccp.o no text, so the CCP's
# data segment is the first one in the link and lands at 0100 exactly.
#
# libc is named twice, as the GNUmakefile does it: the resident half
# pulls things the CCP half also needs, and one pass is not enough.
#
$(PROG): $(OBJS)
	$(LD) -o $@ -Ttext=0xd500 -Tdata=0x0100 \
		$(OBJS) $(LIBC) $(LIBU) $(LIBC)

install: $(PROG)
	mkdir -p $(BIN)
	cp $(PROG) $(BIN)/$(PROG)
	mkdir -p $(MANDIR)
	cp $(MAN) $(MANDIR)/$(MAN)

clean:
	rm -f $(OBJS) *.rel *.nam *.tok *.x

clobber: clean
	rm -f $(PROG)

#
# verify - the inverse of install: every installed artifact against
# the one this build just produced.  Run it after a clobber and a
# second build to prove the rebuild matches what the first
# generation installed.
#
verify: $(PROG)
	cmp $(PROG) $(BIN)/$(PROG)
	cmp $(MAN) $(MANDIR)/$(MAN)
