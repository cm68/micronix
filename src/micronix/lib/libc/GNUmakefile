#
# libc - the one C library
#
# lib/libc/GNUmakefile
#
# THE CROSS BUILD.  The compiler, its flags and its include path come
# from GNUmakefile.inc at the top of the tree; this file says only
# what is particular to libc.
#
# A .c and a .s of the same name are NOT a mistake.  The .c is the
# reference implementation, the .s is a hand written one defining the
# same symbol, and the .s wins.  The .c stays in the tree so that it
# reads as deliberate rather than forgotten.
#
# It wins because of the filter below, and not on its own: listing the
# .c in CSRCS as well used to mean the .c was the one built.  make
# resolves memcpy.o by the first implicit rule that matches, that is
# the C one, and the hand written assembly was never assembled at all.
# atoi, index, rindex, strdup, strncmp and memcpy were all in that
# state - six files of assembly in the archive's source list and none
# of it in the archive.
#
# The lists are explicit rather than globbed.  Globbing loses the
# reasons: the float files that use deff cannot be assembled at all,
# and the math sources want a double type the compiler does not have.
# float.s itself is assembled by lib/libfloat, which puts the long-ABI
# wrappers and the float-aware formatted I/O around it.
#
# vim: tabstop=4 shiftwidth=4 noexpandtab:
#

DEPTH	= ../..
DIR	= libc
CLASS	= lib
TARGET	= z80/libc.a

# Section 3: the library subroutines.  A man page ships beside the
# source it documents (see GNUmakefile.inc), and these are the .3
# pages.  That file defaults MANSEC to 1 and MANSRCS to *.1, so both
# are said here to make install-man find and place these.
MANSEC	 = 3
MANSRCS	= alloc.3 crypt.3 ctime.3 fclose.3 ferror.3 floor.3 fopen.3 \
	 fread.3 fseek.3 getgrent.3 getpass.3 getpwent.3 gets.3 perror.3 \
	 popen.3 printf.3 putc.3 puts.3 scanf.3 setbuf.3 stdio.3 strcat.3 \
	 strchr.3 strcmp.3 strcpy.3 strdup.3 strlen.3 strncat.3 strncmp.3 \
	 strncpy.3 strrchr.3 gtty.3 stty.3 system.3 ttyname.3

# What ASSRCS defines, CSRCS does not get to define as well.
ASOVERRIDE = $(patsubst %.s,%.c,$(ASSRCS))



# superseded by the .s beside them: kept, not built
#
# atoi, index, rindex, strdup, strncmp and memcpy used to be here too.
# Their C is now a comment at the head of the .s that replaced it,
# which is where a reference implementation can do no harm: a .c of
# the same name is a source the makefile can pick up by accident, and
# for as long as both existed, did.
NOTBUILT_C = \
	acos.c asin.c atan.c atan2.c ceil.c \
	cos.c cosh.c evalpoly.c exp.c fabs.c floor.c \
	log.c sin.c sinh.c sqrt.c tan.c tanh.c

# cannot be assembled - deff no longer exists
NOTBUILT_S = \
	asfloat.s bios.s doprnt_ws.s fbcd.s finc.s \
	frelop.s frexp.s frndint.s ftol.s imul816.s ltof.s \
	srand.s start1.s start2.s

# float.s is not an object here, but libfloat assembles it.  It has to
# travel with the sources even though this archive does not contain it.
EXTRA = float.s flmul.s flmul2.s csv2.s imul2.s idiv2.s qmul2.s qdiv2.s

# Decided: ccc's longjmp.s owns _setjmp and _longjmp both, and the
# setjmp.s that also defined them is gone.  It was never built, so
# nothing linked changes.
HELD =

# The hand-written .s wins over the .c it replaces.  The generic rule
# is .c-first (a stray generated .s must never shadow a .c), so these
# objects - the only same-name pairs in the tree - are named on an
# explicit rule of their own, which is more specific than the generic.
$(ASSRCS:.s=.o): %.o: %.s
	$(CCC) $(CCFLAGS) -c $<

CSRCS	= rand.c srand1.c mkstemp.c mktemp.c permaloc.c timezone.c ctime.c \
	 assert.c calloc.c malloc.c memcmp.c memset.c blkcpy.c ctype_.c \
	 getenv.c pnum.c qsort.c remove.c sprintf.c doprnt.c atol.c sscanf.c \
	 doscan.c fnum.c atof.c opendir.c system.c getpwent.c \
	 getgrent.c crypt.c getpass.c gtty.c stty.c
ASSRCS	= abs.s allsh.s alrsh.s asallsh.s asalrsh.s asar.s strdup.s \
	 asdiv.s asladd.s asland.s asll.s asllrsh.s aslmul.s aslor.s aslr.s \
	 aslsub.s aslxor.s asmod.s asmul.s atoi.s bitfield.s blkclr.s bmove.s \
	 csv.s brelop.s wrelop.s getsp.s idiv.s imul.s index.s inout.s \
	 iregset.s isalpha.s isdigit.s islower.s isspace.s isupper.s ladd.s \
	 land.s lcom.s ldiv.s linc.s lldst.s llrsh.s lmul.s longjmp.s lor.s \
	 lrelop.s lsub.s lushr.s lxor.s max.s swap.s qadd.s qsub.s qand.s qor.s \
	 qxor.s qcom.s qcmp.s qshl.s qsar.s qshr.s qinc.s qldst.s qmul.s qdiv.s \
	 op16.s tramp.s rcsv.s rindex.s shar.s shl16.s shll.s shlr.s strcat.s \
	 strchr.s strcmp.s strcpy.s swdisp.s swdispw.s oarg.s strlen.s \
	 strncat.s strncmp.s strncpy.s strrchr.s tolower.s toupper.s xtoi.s \
	 memcpy.s
OBJS	= $(ASSRCS:.s=.o) $(CSRCS:.c=.o)

#
# Z280 variant: the same sources compiled and assembled with -2,
# csv2.s in place of the Z80 frame helpers, and the Z280 multiply and
# divide helpers in place of the Z80 shift-and-add / shift-and-subtract
# arithmetic.
#
Z2ASSRCS = $(patsubst csv.s,csv2.s,\
	   $(patsubst imul.s,imul2.s,\
	   $(patsubst idiv.s,idiv2.s,\
	   $(patsubst qmul.s,qmul2.s,\
	   $(patsubst qdiv.s,qdiv2.s,$(ASSRCS))))))
Z2OBJS	= $(Z2ASSRCS:.s=.2.o) $(CSRCS:.c=.2.o)
Z2TARGET = z280/libc.a
TARGETS	= $(Z2TARGET)
CLEANMORE = $(Z2OBJS)
INSTALLMORE = mkdir -p $(LIBINSTDIR)/z280; rm -f $(LIBINSTDIR)/z280/libc.a; cp $(Z2TARGET) $(LIBINSTDIR)/z280/libc.a

include $(DEPTH)/GNUmakefile.inc

$(Z2OBJS): $(HSRCS) $(SYSHDRS)

%.2.o: %.c
	$(CCC) -2 $(CCFLAGS) $(INC) -c -o $@ $<

%.2.o: %.s
	$(CCC) -2 $(CCFLAGS) -c -o $@ $<

install: $(TARGETS)

$(Z2TARGET): $(Z2OBJS)
	mkdir -p $(dir $@)
	rm -f $@
	$(LIB) cr $@ $(Z2OBJS)
