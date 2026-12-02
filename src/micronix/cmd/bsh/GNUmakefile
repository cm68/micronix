#
# cross build for bsh
#
# cmd/bsh/GNUmakefile
#
# The Bourne shell, the Seventh Edition sh: quoting, parameter and
# command substitution, redirection and here documents, the if, for,
# while, until, case and group compound commands, traps, and the
# builtins listed in msg.c.  There are no shell functions.  The times
# builtin asks times(2), which the simulator answers with cycle counts
# and the kernel still answers with zero.
#
# The compat directory the first port carried is gone: the tree's own
# <types.h>, <sys/dir.h> and <sys/stat.h> are what it compiles
# against, and the native makefile beside this one uses them too.
#
# vim: tabstop=4 shiftwidth=4 noexpandtab:

DEPTH	= ../..
DIR	= bsh
CLASS	= cmd

CSRCS	= argscan.c args.c blok.c builtin.c cmd.c ctype.c edit.c error.c expand.c \
	  fault.c globals.c history.c io.c macro.c main.c msg.c name.c \
	  print.c service.c setbrk.c shim.c stak.c string.c word.c xec.c

HSRCS	= brkincr.h ctype.h defs.h defsmac.h dup.h mac.h minmode.h \
	  mode.h name.h sig.h stak.h sym.h timeout.h

#
# sh is this same program under the system's name.  bsh is the
# directory and the name it is built under; install copies it to sh
# beside it.
#
ALIAS	= sh

MANSRCS	= bsh.1 sh.1

include $(DEPTH)/GNUmakefile.inc
