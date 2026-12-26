#
# cross build for the passes
#
# libexec/GNUmakefile
#
# WHAT THIS DIRECTORY IS FOR: programs that other programs run.
#
# cmd holds what a person types and libexec holds what ccc execs on
# their behalf - the passes, and the tools the driver reaches for
# without being asked.  They install into /libexec, and the driver
# finds them from its own path as bin/../libexec, so the two move
# together and neither belongs on a search path.
#
# /lib keeps none of them.  That is for things to link against -
# libc.a, crt0.o, the headers - and a person reading it should see
# those and nothing else.
#
# pass0, c0, c1, peep and astpp are the passes ccc runs.  The assembler
# and the linker - asz and ld - are user commands, so they live in
# cmd; the driver finds them beside itself in bin.
#
# All four build.  The three passes used to link against nothing and
# fail on _fmtlong and _fmtstr; those are in lib/libccc now, which
# each of them names in LIBS.
#
# vim: tabstop=4 shiftwidth=4 noexpandtab:

DIRS = pass0 c0 c1 peep astpp pass02 c02 c12 peep2

RECURSE = @for d in $(DIRS) ; do \
		( cd $$d && $(MAKE) $@ ) || exit 1 ; \
	done

# The tree's own filesystem - see GNUmakefile.inc.  Not a home
# directory: CURDIR here is src/micronix/libexec, so ../../.. is the top.
#
ROOT	?= $(abspath $(CURDIR)/../../../filesystem)
DEST	 = $(ROOT)/usr/src/libexec
NOWARN	 = --warning=no-ignore-newer

.PHONY: all update install install-man install-man-host clean clobber doc \
	footprint footprint-z280 footprint280 hostpasses hostpasses280

all:
	$(RECURSE)

#
# update was named in .PHONY and given no rule, so "make update"
# walked in here, matched a phony target with no recipe, did nothing
# and said nothing - and /usr/src had no libexec in it at all.  A
# target named in .PHONY and nowhere else fails exactly this quietly.
#
# It ships this directory's native makefile the way cmd and lib ship
# theirs: the recursion alone would leave /usr/src/libexec holding
# four subdirectories and nothing to drive them.
#
libexec.tar: makefile
	tar -f libexec.tar -c makefile

update: libexec.tar
	$(RECURSE)
	mkdir -p $(DEST)
	tar -f libexec.tar -C $(DEST) --keep-newer-files -x $(NOWARN)

install:
	$(RECURSE)

install-man:
	$(RECURSE)

install-man-host:
	$(RECURSE)

clean:
	$(RECURSE)

clobber:
	$(RECURSE)
	rm -f libexec.tar

doc:
	$(RECURSE)

#
# The tipping-point guard: can the compiler compile itself on the
# user-mode simulator?  footprint.sh cross-builds the four passes for
# the chosen architecture, runs them over every one of their own
# sources under the simulator, and reads each run's brk/gap, failing
# on out-of-memory, a gap below FLOOR (default 256), or divergence
# from the host.  The host passes are the reference the simulated ones
# are checked against, so they are built first.
#
# footprint measures the Z80 passes; footprint-z280 (also spelled
# footprint280) measures pass02/c02/c12/peep2 under sim280.
#
footprint: hostpasses
	sh footprint.sh z80

footprint-z280 footprint280: hostpasses
	sh footprint.sh z280

hostpasses:
	@for d in pass0 c0 c1 peep; do $(MAKE) -C $$d host || exit 1; done

hostpasses280:
	@for d in pass02 c02 c12 peep2; do $(MAKE) -C $$d host || exit 1; done
