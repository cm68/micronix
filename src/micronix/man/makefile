#
# makefile for the manual source tree
#
# micronix/man/makefile
#
# The pages here are the installed manual - the command pages gathered
# from the source tree and the archive pages that no command owns.  The
# command makefiles install their own pages as they build; this one
# installs the whole set from this tree, which is what a person wants
# after editing a page here.
#
# The cross build has a GNUmakefile beside this for the host mirror;
# this is the native makefile, and it is the one that runs on the
# machine.
#
# vim: tabstop=4 shiftwidth=4 noexpandtab:

MANDIR	= /usr/man

all:

install:
	mkdir -p $(MANDIR)/man1
	cp man1/* $(MANDIR)/man1
	mkdir -p $(MANDIR)/man2
	cp man2/* $(MANDIR)/man2
	mkdir -p $(MANDIR)/man3
	cp man3/* $(MANDIR)/man3
	mkdir -p $(MANDIR)/man4
	cp man4/* $(MANDIR)/man4
	mkdir -p $(MANDIR)/man5
	cp man5/* $(MANDIR)/man5
	mkdir -p $(MANDIR)/man8
	cp man8/* $(MANDIR)/man8

clean:

clobber: clean
