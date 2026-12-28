#
# libunix - the micronix system call library
#
# lib/libunix/GNUmakefile
#
# THE CROSS BUILD.  The compiler, its flags and its include path all
# come from GNUmakefile.inc at the top of the tree - this file says
# only what is particular to libunix.  The makefile beside this one does
# the same thing natively inside the simulator, and the two are
# compared: the simulator is never truth, it is the check that the
# compiler generates equivalent code wherever it runs.
#
# vim: tabstop=4 shiftwidth=4 noexpandtab:
#

DEPTH	= ../..
DIR	= libunix
CLASS	= lib
TARGET	= z80/libunix.a

#
# Section 2: the system calls.  A man page ships beside the source it
# documents (see GNUmakefile.inc), and these are the .2 pages.  That
# file defaults MANSEC to 1 and MANSRCS to *.1, so both are said here
# to make install-man find and place these.
#
# They came off the 1.3 distribution floppy, which is why they read as
# the 1982 originals rather than as the port: the pages in cmd/ were
# written for this port, these were not.  Intro.2 is the section
# introduction and belongs with them.
#
MANSEC	 = 2
MANSRCS	= Intro.2 access.2 break.2 chdir.2 chmod.2 chown.2 close.2 \
	 creat.2 dup.2 dup2.2 exec.2 execve.2 exit.2 fork.2 fstat.2 ftruncate.2 getpid.2 \
	 getuid.2 gtty.2 indir.2 ioctl.2 jobctl.2 kill.2 link.2 mkdir.2 mknod.2 mount.2 nice.2 open.2 \
	 pipe.2 read.2 rmdir.2 seek.2 select.2 setuid.2 signal.2 sleep.2 stat.2 stime.2 stty.2 \
	 sync.2 time.2 times.2 umount.2 unlink.2 wait.2 write.2


#
# rename.c is here rather than in libc because the API is what is
# being held still, not what is under it.  Micronix is a v6 and has
# no rename call - it arrived in 4.2BSD - so today this is a link and
# an unlink written in C.  The day the kernel grows the call, this
# becomes an .s stub shaped like link.s and nothing above it changes.
# It is a system call as far as anything calling it is concerned, so
# it lives with the system calls.
#

#
# crt0 rides beside the archive and not inside it: it is the startup
# the linker puts in front of a program, named by the driver, so it
# must not be one of the members ar packs into libunix.a.  That is why
# it is not in ASSRCS - OBJS is built from that list and OBJS is what
# is archived - and it is named here instead, so that SRCS ships it
# and a rule of its own builds and installs it.
#
# It had neither before.  crt0.s was in no source list, so update
# never copied it into the simulator's tree; crt0.o was in no object
# list, so nothing built it and nothing installed it.  The copy in
# /lib was put there by hand when the system was bootstrapped and
# then owned by no makefile at all, which is how it was still calling
# main with argc and argv both on the stack long after the first
# argument had moved into HL.  Every native build linked against it
# and produced programs that read their own arguments as garbage.
#
CRT0	= z80/crt0.o
SRCS	= $(CSRCS) $(HSRCS) $(ASSRCS) $(MANSRCS) crt0.s

CSRCS	= signal.c lseek.c seek.c rename.c execvpe.c buf.c cleanup.c fclose.c \
	 fflush.c filbuf.c flsbuf.c fopen.c fread.c freopen.c fwrite.c fseek.c \
	 ftell.c rewind.c setbuf.c ungetc.c gets.c puts.c putchar.c printf.c \
	 fprintf.c scanf.c fscanf.c isatty.c open.c
ASSRCS	= access.s alarm.s _break.s chdir.s chmod.s chown.s close.s select.s \
	 creat.s dup.s dup2.s errno.s exec.s execve.s execv.s exit.s _exit.s fork.s fstat.s \
	 getpid.s getuid.s jobctl.s kill.s link.s mkdir.s mknod.s mount.s nice.s sysopen.s \
	 pause.s perror.s pipe.s read.s reboot.s rmdir.s seekraw.s setuid.s _signal.s \
	 sleep.s stat.s stime.s sbrk.s sync.s time.s times.s umount.s \
	 unlink.s wait.s write.s ioctl.s fputc.s fgetc.s ftruncate.s
OBJS	= $(ASSRCS:.s=.o) $(CSRCS:.c=.o)

#
# Z280 variant of the system-call layer and startup object.
#
Z2OBJS	= $(ASSRCS:.s=.2.o) $(CSRCS:.c=.2.o)
Z2TARGET = z280/libunix.a
Z2CRT0	= z280/crt0.o
TARGETS	= $(Z2TARGET) $(Z2CRT0)
CLEANMORE = $(Z2OBJS)
INSTALLMORE = mkdir -p $(LIBINSTDIR)/z280; rm -f $(LIBINSTDIR)/z280/libunix.a $(LIBINSTDIR)/z280/crt0.o; cp $(Z2TARGET) $(Z2CRT0) $(LIBINSTDIR)/z280

include $(DEPTH)/GNUmakefile.inc

install: $(TARGETS)

$(Z2OBJS): $(HSRCS) $(SYSHDRS)

%.2.o: %.c
	$(CCC) -2 $(CCFLAGS) $(INC) -c -o $@ $<

%.2.o: %.s
	$(CCC) -2 $(CCFLAGS) -c -o $@ $<

$(Z2TARGET): $(Z2OBJS)
	mkdir -p $(dir $@)
	rm -f $@
	$(LIB) cr $@ $(Z2OBJS)

$(Z2CRT0): crt0.s
	mkdir -p $(dir $@)
	$(CCC) -2 $(CCFLAGS) -c -o $@ $<

all: $(CRT0)

$(CRT0): crt0.s
	mkdir -p $(dir $@)
	$(CCC) $(CCFLAGS) -c -o $@ $<

install: installcrt0

installcrt0: $(CRT0)
	mkdir -p $(dir $(LIBINSTDIR)/$(CRT0))
	rm -f $(LIBINSTDIR)/$(CRT0)
	cp $(CRT0) $(LIBINSTDIR)/$(CRT0)

clean: cleancrt0

cleancrt0:
	rm -f $(CRT0)

# What the shell needed and could not have: prove the symbols that
# signal() is built from are actually exported.  _signal.s had no
# .global declarations at all, so it assembled to an object that
# defined nothing and signal() would not link.
check: $(TARGET)
	@$(NM) $(TARGET) | \
		grep -E 'def +(__signal|_jtab|_stab|_signal)$$' \
		|| (echo "signal is still not exported" ; exit 1)
