#
# makefile for libc
#
# micronix/lib/libc/makefile
#
# The native build: this runs inside micronix, under the make in
# cmd/make, against the compiler in /bin/ccc.  The GNUmakefile beside
# it cross builds the same library on the host, and the object lists
# here are that file's ASSRCS and CSRCS - the two compile the same
# files, so a difference between them is a real one.
#
# ccc drives the assembler as well as the compiler, so an .s and a .c
# are the same command, which is what the cross build does too.  The
# Whitesmith cc, its as and its lib are not used and neither is
# /lib/libS.a: that compiler returns in BC where this one returns in
# HL, so its library cannot be linked against this one's code.
#
# vim: tabstop=4 shiftwidth=4 noexpandtab:

CC	= ccc
#
# -O is the peephole pass.  The cross build passes it too - see
# GNUmakefile.inc, which explains why it is not optional on a machine
# where the heap is whatever is left of 64k after the image.
#
CFLAGS	= -O
AR	= ar
LIBDIR	= /lib
TARGET	= z80/libc.a
Z2TARGET = z280/libc.a

#
# The man3 pages, listed outright: cmd/make has no $(wildcard), so a
# page added here does not install until it is named in this list.
#
# Two batches.  The first ten are this tree's own, written for the
# port.  The rest came off the 1.3 distribution floppy and are the
# 1982 originals.
#
# Section 3 is the library calls, and it is the section that decides
# where a page goes, not the archive the code was packed into: the
# stdio family is built into libunix.a and documented here anyway,
# because fopen is a library call and the manual says so by putting
# it in section 3.  popen and ttyname are in the 1.3 manual and in
# nothing this port builds; they are here because the manual is the
# manual.  getpwent used to be named with them and is not any more -
# getpwent.c is in the archive now - so its page stays for the same
# reason as the others, and getgrent.3 was written to sit beside it.
# floor.3 sits beside a floor.c that is kept and not built, which is
# what NOTBUILT_C below is for.
#
MAN	= strcat.3 strchr.3 strcmp.3 strcpy.3 strdup.3 \
	strlen.3 strncat.3 strncmp.3 strncpy.3 strrchr.3 \
	alloc.3 ctime.3 crypt.3 fclose.3 ferror.3 floor.3 fopen.3 \
	fread.3 fseek.3 getgrent.3 getpass.3 getpwent.3 gets.3 \
	perror.3 popen.3 \
	printf.3 putc.3 puts.3 scanf.3 setbuf.3 stdio.3 \
	system.3 ttyname.3
MANDIR	= /usr/man/man3

# The archive is built in chunks: a single "ar cr libc.a $(OBJS)" line
# is too long for the system to exec (v6-era Micronix has no room for a
# 115-object command).  Each chunk stays under one argument block.
AOBJS1	= abs.o allsh.o alrsh.o asallsh.o asalrsh.o asar.o \
	strdup.o asdiv.o asladd.o asland.o asll.o \
	asllrsh.o aslmul.o aslor.o aslr.o aslsub.o aslxor.o \
	asmod.o asmul.o atoi.o bitfield.o blkclr.o bmove.o \
	csv.o brelop.o wrelop.o getsp.o idiv.o imul.o

AOBJS2	= index.o inout.o iregset.o isalpha.o isdigit.o islower.o \
	isspace.o isupper.o ladd.o land.o lcom.o ldiv.o \
	linc.o lldst.o llrsh.o lmul.o longjmp.o lor.o \
	lrelop.o lsub.o lushr.o lxor.o max.o swap.o \
	qadd.o qsub.o qand.o qor.o qxor.o qcom.o

AOBJS3	= qcmp.o qshl.o qsar.o qshr.o qinc.o qldst.o \
	qmul.o qdiv.o op16.o tramp.o rcsv.o rindex.o \
	shar.o shl16.o shll.o shlr.o strcat.o \
	strchr.o strcmp.o strcpy.o swdisp.o swdispw.o oarg.o \
	strlen.o strncat.o strncmp.o strncpy.o strrchr.o tolower.o \
	toupper.o xtoi.o memcpy.o

AOBJS	= $(AOBJS1) $(AOBJS2) $(AOBJS3)

COBJS	= rand.o srand1.o mkstemp.o mktemp.o permaloc.o \
	timezone.o ctime.o assert.o calloc.o malloc.o memcmp.o \
	memset.o blkcpy.o ctype_.o getenv.o pnum.o \
	qsort.o remove.o sprintf.o doprnt.o atol.o sscanf.o \
	doscan.o fnum.o atof.o opendir.o system.o \
	getpwent.o getgrent.o crypt.o getpass.o gtty.o stty.o

OBJS	= $(AOBJS) $(COBJS)

# The Z280 variant has the same objects compiled with -2, except that
# csv2.s replaces csv.s and imul2.s/idiv2.s/qmul2.s/qdiv2.s replace
# the multiply/divide helpers with Z280 MULTW/DIVW forms.
Z2AOBJS1 = abs.2.o allsh.2.o alrsh.2.o asallsh.2.o asalrsh.2.o asar.2.o \
	strdup.2.o asdiv.2.o asladd.2.o asland.2.o asll.2.o \
	asllrsh.2.o aslmul.2.o aslor.2.o aslr.2.o aslsub.2.o aslxor.2.o \
	asmod.2.o asmul.2.o atoi.2.o bitfield.2.o blkclr.2.o bmove.2.o \
	csv2.2.o brelop.2.o wrelop.2.o getsp.2.o idiv2.2.o imul2.2.o

Z2AOBJS2 = index.2.o inout.2.o iregset.2.o isalpha.2.o isdigit.2.o islower.2.o \
	isspace.2.o isupper.2.o ladd.2.o land.2.o lcom.2.o ldiv.2.o \
	linc.2.o lldst.2.o llrsh.2.o lmul.2.o longjmp.2.o lor.2.o \
	lrelop.2.o lsub.2.o lushr.2.o lxor.2.o max.2.o swap.2.o \
	qadd.2.o qsub.2.o qand.2.o qor.2.o qxor.2.o qcom.2.o

Z2AOBJS3 = qcmp.2.o qshl.2.o qsar.2.o qshr.2.o qinc.2.o qldst.2.o \
	qmul2.2.o qdiv2.2.o op16.2.o tramp.2.o rcsv.2.o rindex.2.o \
	shar.2.o shl16.2.o shll.2.o shlr.2.o strcat.2.o \
	strchr.2.o strcmp.2.o strcpy.2.o swdisp.2.o swdispw.2.o oarg.2.o \
	strlen.2.o strncat.2.o strncmp.2.o strncpy.2.o strrchr.2.o tolower.2.o \
	toupper.2.o xtoi.2.o memcpy.2.o

Z2COBJS = rand.2.o srand1.2.o mkstemp.2.o mktemp.2.o permaloc.2.o \
	timezone.2.o ctime.2.o assert.2.o calloc.2.o malloc.2.o memcmp.2.o \
	memset.2.o blkcpy.2.o ctype_.2.o getenv.2.o pnum.2.o \
	qsort.2.o remove.2.o sprintf.2.o doprnt.2.o atol.2.o sscanf.2.o \
	doscan.2.o fnum.2.o atof.2.o opendir.2.o system.2.o \
	getpwent.2.o getgrent.2.o crypt.2.o getpass.2.o gtty.2.o stty.2.o

Z2OBJS	= $(Z2AOBJS1) $(Z2AOBJS2) $(Z2AOBJS3) $(Z2COBJS)

all: $(TARGET) $(Z2TARGET)

$(TARGET): $(OBJS)
	mkdir -p z80
	rm -f $(TARGET)
	$(AR) cr $(TARGET) $(AOBJS1)
	$(AR) r $(TARGET) $(AOBJS2)
	$(AR) r $(TARGET) $(AOBJS3)
	$(AR) r $(TARGET) $(COBJS)

$(Z2TARGET): $(Z2OBJS)
	mkdir -p z280
	rm -f $(Z2TARGET)
	$(AR) cr $(Z2TARGET) $(Z2AOBJS1)
	$(AR) r $(Z2TARGET) $(Z2AOBJS2)
	$(AR) r $(Z2TARGET) $(Z2AOBJS3)
	$(AR) r $(Z2TARGET) $(Z2COBJS)

#
# One entry for each group: $* is the target without its suffix,
# so this reads as "each of these comes from the file of the same
# name".
#
$(AOBJS): $*.s
	$(CC) $(CFLAGS) -c $*.s

$(COBJS): $*.c
	$(CC) $(CFLAGS) -c $*.c

#
# The Z280 variant compiles the same sources with -2.
#
# Clear the built-in suffix list first.  A target foo.2.o ends in .o as
# well as .2.o, and with both suffixes make scans the directory twice
# for every object; on the libc source directory that exhausts its
# heap.  The normal objects have explicit rules below and need no
# suffix list at all.
#
.SUFFIXES :
.SUFFIXES : .s .c .2.o

.s.2.o :
	$(CC) -2 $(CFLAGS) -c -o $@ $<

.c.2.o :
	$(CC) -2 $(CFLAGS) -c -o $@ $<

install: $(TARGET) $(Z2TARGET)
	mkdir -p $(LIBDIR)/z80 $(LIBDIR)/z280
	cp $(TARGET) $(LIBDIR)/z80/libc.a
	cp $(Z2TARGET) $(LIBDIR)/z280/libc.a
	rm -f $(LIBDIR)/libc.a $(LIBDIR)/libc2.a
	mkdir -p $(MANDIR)
	cp $(MAN) $(MANDIR)

# clean removes every .o and every ccc intermediate, via find | xargs so
# the argument list never trips the shell's "too many arguments".
#
# The patterns are double-quoted on purpose.  This shell (cmd/sh) has
# no single quotes at all - "find -name '*.o'" leaves the quotes in the
# word and globs nothing, so it says "No match." and rm never runs -
# and a backslash does not protect a pattern character either.  Double
# quotes are the one thing that stops the shell expanding the *.
clean:
	find . -name "*.o" -print -o -name "*.nam" -print -o -name "*.tok" -print -o -name "*.x" -print | xargs rm -f

clobber: clean
	rm -f $(TARGET) $(Z2TARGET)

#
# verify - the inverse of install: every installed artifact against
# the one this build just produced.  Run it after a clobber and a
# second build to prove the rebuild matches what the first
# generation installed.
#
verify: $(TARGET) $(Z2TARGET)
	cmp $(TARGET) $(LIBDIR)/z80/libc.a
	cmp $(Z2TARGET) $(LIBDIR)/z280/libc.a
	cmp strcat.3 $(MANDIR)/strcat.3
	cmp strchr.3 $(MANDIR)/strchr.3
	cmp strcmp.3 $(MANDIR)/strcmp.3
	cmp strcpy.3 $(MANDIR)/strcpy.3
	cmp strdup.3 $(MANDIR)/strdup.3
	cmp strlen.3 $(MANDIR)/strlen.3
	cmp strncat.3 $(MANDIR)/strncat.3
	cmp strncmp.3 $(MANDIR)/strncmp.3
	cmp strncpy.3 $(MANDIR)/strncpy.3
	cmp strrchr.3 $(MANDIR)/strrchr.3
	cmp alloc.3 $(MANDIR)/alloc.3
	cmp ctime.3 $(MANDIR)/ctime.3
	cmp crypt.3 $(MANDIR)/crypt.3
	cmp fclose.3 $(MANDIR)/fclose.3
	cmp ferror.3 $(MANDIR)/ferror.3
	cmp floor.3 $(MANDIR)/floor.3
	cmp fopen.3 $(MANDIR)/fopen.3
	cmp fread.3 $(MANDIR)/fread.3
	cmp fseek.3 $(MANDIR)/fseek.3
	cmp getgrent.3 $(MANDIR)/getgrent.3
	cmp getpass.3 $(MANDIR)/getpass.3
	cmp getpwent.3 $(MANDIR)/getpwent.3
	cmp gets.3 $(MANDIR)/gets.3
	cmp perror.3 $(MANDIR)/perror.3
	cmp popen.3 $(MANDIR)/popen.3
	cmp printf.3 $(MANDIR)/printf.3
	cmp putc.3 $(MANDIR)/putc.3
	cmp puts.3 $(MANDIR)/puts.3
	cmp scanf.3 $(MANDIR)/scanf.3
	cmp setbuf.3 $(MANDIR)/setbuf.3
	cmp stdio.3 $(MANDIR)/stdio.3
	cmp system.3 $(MANDIR)/system.3
	cmp ttyname.3 $(MANDIR)/ttyname.3
