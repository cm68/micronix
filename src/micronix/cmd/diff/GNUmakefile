#
# cross build for diff and diffh
#
# cmd/diff/GNUmakefile
#
# diffh is the halfhearted diff that diff's -h execs.  It is a second
# program built in this directory and is not part of diff, so OBJS is
# spelled out - the wildcard would link diffh.o into diff - and diffh
# gets its own rules.  The framework's all and clobber already know
# TARGETS; install and clean are redefined below to carry diffh too.
#
# vim: tabstop=4 shiftwidth=4 noexpandtab:

DEPTH	= ../..
DIR	= diff
CLASS	= cmd

OBJS	= diff.o diffdir.o diffreg.o diffreg2.o diffreg3.o diffreg4.o
TARGETS	= diffh


HSRCS	= diff.h diffreg.h
MANSRCS	= diff.1

CSRCS	= diff.c diffdir.c diffreg.c diffreg2.c diffreg3.c diffreg4.c diffh.c

# install and clean carry diffh as well, so this directory owns them.
OWN_INSTALL = 1
OWN_CLEAN   = 1

include $(DEPTH)/GNUmakefile.inc

diffh: diffh.o
	$(CCC) $(CCFLAGS) -o $@ diffh.o $(LIBS) $(TREELIBS)

install: $(TARGET) $(TARGETS)
	$(RECURSE)
	mkdir -p $(INSTDIR)
	rm -f $(INSTDIR)/$(INSTNAME)
	cp $(TARGET) $(INSTDIR)/$(INSTNAME)
	rm -f $(INSTDIR)/diffh
	cp diffh $(INSTDIR)/diffh
	$(INSTALLMAN)

clean:
	$(RECURSE)
	rm -f $(OBJS) diffh.o $(DOCFILES)
