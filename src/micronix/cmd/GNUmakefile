#
# cross build for the commands
#
# cmd/GNUmakefile
#
# WHAT THIS DIRECTORY IS FOR: the source of everything that goes into
# /bin.  One directory per program, and if a program is on the system
# its source is here.
#
# What does not go into /bin is in ../attic - dead compilers, the
# assembler that came before asz, two makes that lost the name, and
# the shells that were read before this one.  Nothing there is built
# and nothing here refers to it.
#
# Still here and still not in DIRS, because they are programs that DO
# belong on the system and are not ready:
#
#   (nothing right now - far and mkfs were the last two and are in the
#   list above, far since it was rewritten and mkfs once its output had
#   been checked against what the kernel reads)
#
# yacc is here too and builds - cmd/yacc - but is not in DIRS yet: the
# two-pass table sizing is in, but nothing has compiled the parser it
# generates, so liby.a and the templates have only been smoke-tested.
#
# And the compiler, moving into this tree one directory per pass and
# per tool:
#
#	cpp c0 c1 peep		the passes
#	asz ld nm ar size ccc astpp	the tools
#
# Those sources are this tree's own.  Most are not in DIRS: they are
# host programs today, and building them here means building the
# compiler for the Z80, which is where this is going but is not there
# yet.  Add them when they have been made to compile with ccc.
#
# ld, nm and size are in DIRS now - they took their real names from
# wsld, wsnm and wssize, and they are ordinary commands rather than
# passes.
#
# init builds.  It is a reconstruction from the disassembly of the 1.6
# binary, and the helpers that binary carries are now written into it -
# six of them, not the five listed here before: putstr was undefined
# too and is at 0x3422.  They are library routines rather than init's
# own, sitting among malloc, atoi and strlen in the binary, so they are
# at the end of init.c under a heading that says so and gives their
# addresses.  When libc grows them they come out again.
#
# It has never been run.  Linking is not the same as working, and this
# is process 1: the thing to try it on is a boot, not a shell.
#
# man is a reconstruction too, from /bin/man, and is built here for the
# same reason.  It is also help - one binary under two names, which main()
# tells apart by looking for "help" inside argv[0] - so the native install
# links /bin/help to it rather than building a second program.  Its two
# man pages were already in the tree and agree with what the disassembly
# says; cmd/man/README has the details, including the two bugs in the
# original that man.c reproduces.
#
# vim: tabstop=4 shiftwidth=4 noexpandtab:

#
# The 2.11BSD ports - cat chgrp chmod cmp date dd diff du grep ln mv
# od pr sed tee - came in through a NEW list that nothing invoked,
# and moved up here once they had built, tested against their host
# counterparts, and shed their compiler workarounds.
#
# lex and yacc come last and out of order: lex links yacc's liby.a,
# so yacc has to be reached first.  The rest of the list is
# alphabetical; these two are not, on purpose.
#
# owner is the one v7 port here.  It is not in the 2.11BSD list above
# because 2.11BSD has no chown source at all, only the section 2 page
# for the system call, and v7's chown.c is what the command was built
# from.  It is also the one command whose micronix interface differs
# from the one it was ported from - see the head of cmd/owner/owner.c.
#
DIRS = ar arch asz awk booting bsh cal cat cc ccc change chg chgrp chmod chown clean clear cmp comm common compare compress concat copy cp cpp crypt cu date dc dcheck dd debug detab df diff djformat down du echo ed edit entab env expand expr false far fd2 fdj fgrep field file find form format fsck grep group halt hdformat icheck include init kill kstat kwic label last ld less ln login ls lz4 m4 macro mail make makekey md man mince mkdir mkfs mknod more mount mv mwformat ncheck netconf netstat newuser nm od overstrike owner packsrc passwd pr print ps pwd ratfor rcp reset rm rmdir rshd s scsiformat sed setdev sh size sort split stevie strace strings strip stty su sum sync tail tar td tr tee test time touch translit tree true tty umount unique unlz4 unrot update upm uudecode uuencode vi wall wc which who write xargs yacc lex

#
# "cd $$d &&", not "cd $$d ;".  With the semicolon, a directory named
# here that does not exist leaves the subshell in cmd/, where it runs
# the same rule over again - which is what DIRS saying "pp" when the
# directory is "pp.xx" did, forty levels deep until make gave up.
#
RECURSE = @for d in $(DIRS) ; do \
		( cd $$d && $(MAKE) $@ ) || exit 1 ; \
	done

#
# This directory has a native makefile of its own - the one that runs
# "make install" in each command in turn - and the recursion alone
# would leave /usr/src/cmd holding the subdirectories and nothing to
# drive them.  So update ships it, the same way a command's own
# GNUmakefile ships that command's, and --keep-newer-files for the
# same reason: a makefile edited inside micronix is not to be
# overwritten by one older than it.
#
# The tree's own filesystem - see GNUmakefile.inc.  Not a home
# directory: CURDIR here is src/micronix/cmd, so ../../.. is the top.
#
ROOT	?= $(abspath $(CURDIR)/../../../filesystem)
DEST	 = $(ROOT)/usr/src/cmd
NOWARN	 = --warning=no-ignore-newer

.PHONY: all update install install-man install-man-host clean clobber doc

all:
	$(RECURSE)

cmd.tar: makefile
	tar -f cmd.tar -c makefile

update: cmd.tar
	$(RECURSE)
	mkdir -p $(DEST)
	tar -f cmd.tar -C $(DEST) --keep-newer-files -x $(NOWARN)

install:
	$(RECURSE)

#
# Nothing of its own here; this exists so that the rule reaches the
# directories below, which do have pages.
#
install-man:
	$(RECURSE)

#
# EVERY directory, not just DIRS.  fp and msh are not built
# by the cross build, so they are not in DIRS and the recursion above
# never reaches them - but their pages are still pages, and they were
# installed before this rule was a recursion.  A man page has nothing
# to do with whether the program builds here.
#
install-man-host:
	@for d in */ ; do ( cd $$d && $(MAKE) $@ ) || exit 1 ; done

clean:
	$(RECURSE)

clobber:
	$(RECURSE)
	rm -f cmd.tar

doc:
	$(RECURSE)
