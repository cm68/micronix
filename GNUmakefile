#
# this is the top-level makefile: the simulators, the image tools, and
# the cross toolchain every GNUmakefile under src/micronix builds with
#
# GNUmakefile
# Changed: <2023-07-05 23:17:23 curt>
#
# to build this, we have some prerequsites:
# bison, lib32ncurses-dev

all: sim sim280 d1 hwsim filesystem toolchain man bootimgs roms bootstrap
	cd src ; make

#
# The simulators and the provisioning tool, installed as symlinks into
# bin/.  bin/ is also where the cross tools (mxccc, mxar, mxnm) land;
# these are their peers there.  The link is relative so that moving the
# whole tree keeps it pointing at its target, and -f replaces a plain
# file left behind by the copy-style rule this used to be.
#
sim: bin/sim

sim280: bin/sim280

d1: bin/d1

hwsim: bin/hwsim

#
# The cross toolchain: the compiler and its passes, the host tools in
# bin/, and the runtime archives built with that compiler and put where
# it looks for them (see "toolchain" in src/micronix/GNUmakefile).
# This is what every GNUmakefile under src/micronix needs before it can
# run, so it is part of all; building one directory by hand, "make -C
# src/micronix/cmd/make", then works without a bootstrap.
#
.PHONY: toolchain
toolchain:
	$(MAKE) -C src/micronix toolchain

#
# Stage the CP/M half of the compiler (passes, driver, libraries,
# headers) in the top-level cpm/ directory.  See src/micronix's
# GNUmakefile: the passes are built in throwaway copies, so the
# Micronix passes are not overwritten.
#
.PHONY: cpmdist
cpmdist:
	$(MAKE) -C src/micronix cpmdist

#
# Build the Z80 tree with that toolchain and install the result into
# filesystem/.  hwsim provisions from filesystem and needs the built
# kernel, so a plain make has to leave both ready; "make images" then
# only adds the volumes.
#
.PHONY: bootstrap
bootstrap: toolchain filesystem
	$(MAKE) -C src/micronix bootstrap

bin/sim: src/usersim/sim
	mkdir -p bin
	ln -sf ../src/usersim/sim bin/sim

bin/sim280: src/usersim/sim280
	mkdir -p bin
	ln -sf ../src/usersim/sim280 bin/sim280

bin/d1: src/hwsim/d1/d1
	mkdir -p bin
	ln -sf ../src/hwsim/d1/d1 bin/d1

bin/hwsim: src/tools/hwsim
	mkdir -p bin
	ln -sf ../src/tools/hwsim bin/hwsim

#
# The simulator and image tools have to be told what they are built
# from, or a rule with no prerequisites is "up to date" forever: the
# binaries sat unchanged while the NIC's card model was rewritten under
# them, and the simulator went on speaking the old protocol.  Naming the
# sources is what makes an edit here reach the binary the tests run.
#
SIMSRCS = $(wildcard src/hwsim/*.c src/hwsim/*.h src/hwsim/d1/*.c \
	src/hwsim/d1/*.h src/hwsim/lib/*.c src/hwsim/lib/*.h src/lib/*.c \
	src/lib/*.h)
USERSIMSRCS = $(wildcard src/usersim/*.c src/usersim/*.h src/lib/*.c \
	src/lib/*.h)
TOOLSRCS = $(wildcard src/tools/*.c src/tools/*.h)

src/usersim/sim: $(USERSIMSRCS)
	cd src ; make

src/usersim/sim280: $(USERSIMSRCS)
	cd src ; make

src/tools/readall: $(TOOLSRCS)
	cd src ; make

src/tools/hwsim: $(TOOLSRCS)
	cd src ; make

src/hwsim/d1/d1: $(SIMSRCS)
	cd src ; make
	cd src/hwsim/d1 ; make
	# d1p links the NODEBUG library, which "cd src ; make" does not
	# build - lib simulates one suffix per make, and that is the other.
	cd src/lib ; make NODEBUG=1
	cd src/hwsim/d1 ; make NODEBUG=1

#
# The host manual tree, man/.  Every page in the tree is mirrored there
# by install-man-host, and the two mx tools that read it - mxman and
# mxform - are built into bin/ beside the other mx binaries.  This is
# the host side of what "make install" does for the system below: the
# same MANSRCS, put where mxman can read them without booting anything.
#
# MXROOT is the checkout by default, so this needs no privilege.  A
# copy under /usr/local is a separate, deliberate run of the same
# target with MXROOT set; see GNUmakefile.inc.
#
.PHONY: man
man:
	$(MAKE) -C src/micronix/cmd/man host
	$(MAKE) -C src/micronix/cmd/form host
	$(MAKE) -C src/micronix install-man-host

test: filesystem  src/usersim/sim
	src/usersim/sim

#
# The float runtime and formatted I/O harness.  It links the tree's
# own libfloat.a and runs under usersim; the negative half checks that
# a mixed float and int operand is still rejected.
#
.PHONY: floattest
floattest: toolchain src/usersim/sim
	$(MAKE) -C src/micronix/test/floattest test

#
# The bitfield runtime harness.  Builds with the tree's compiler and
# runs the bitfield extraction/insertion and layout checks under
# usersim.
#
.PHONY: bitfieldtest
bitfieldtest: toolchain src/usersim/sim
	$(MAKE) -C src/micronix/test/bitfieldtest test

#
# The pass2 rule-pin and spill-lowering harness.  Builds with the tree's
# compiler and runs the pinned rule shapes and byte stores under usersim.
#
.PHONY: rulepintest
rulepintest: toolchain src/usersim/sim
	$(MAKE) -C src/micronix/test/rulepintest test

#
# The native self-compile, timed.  /usr/src inside the simulator's
# filesystem is rebuilt by the guest's own make and ccc: build and
# install, clobber, build a second generation, then verify it against
# what the first installed.  It is the build stage of the controller
# regression matrix (disks/hdinstall/matrix_test) without a disk or a
# boot - usersim hosts the same commands against filesystem/.
#
# The recipe prepares what the guest tree needs first (the cross
# bootstrap that supplies the seed compiler, and the source staging the
# host filesystem target does not do), so this runs from a clean tree.
#
SELFCOMPILE = cd /usr/src ; make ; make install ; make clobber ; make ; make verify

.PHONY: selfcompile
selfcompile: filesystem src/usersim/sim280
	$(MAKE) -C src/micronix bootstrap
	$(MAKE) -C src/micronix update ROOT=$(abspath filesystem)
	@start=$$(date +%s); \
	src/usersim/sim280 -d filesystem -r /bin/sh -c '$(SELFCOMPILE)'; \
	rc=$$?; \
	echo "=== selfcompile: $$(( $$(date +%s) - start ))s, exit $$rc"; \
	exit $$rc

#
# The level 2 boot images every hwsim volume needs.  They are small and
# part of the ordinary build, so a clean tree can be provisioned without
# going through "make images".
#
.PHONY: bootimgs
bootimgs: toolchain
	$(MAKE) -C src/micronix/stand/boot bootimgs hdcabootimgs \
	    idebootimgs ncrbootimgs

#
# The monitor and level 1 ROM images hwsim hands to d1 as -b and -M.
# They are also reached from the d1 build, but name them here so a
# clean make does not depend on that accident.
#
.PHONY: roms
roms: src/tools/readall
	$(MAKE) -C src/micronix/stand/roms

#
# The hard disk images sim.json names, so "hwsim boot <sim>" has
# something to boot.  A root image is a full install-built system (the
# userland, the kernel, /usr/src), so this is deliberately not part of
# all: it runs a bootstrap and writes a few hundred megabytes.  FORCE=1
# rebuilds images that already exist.
#
.PHONY: images
images: bin/hwsim
	$(MAKE) filesystem
	$(MAKE) -C src/micronix bootstrap
	$(MAKE) -C src/micronix/stand/boot bootimgs hdcabootimgs \
	    idebootimgs ncrbootimgs
	$(MAKE) roms
	sh disks/hdinstall/create_sim_images $(if $(FORCE),-f)

DISKS = $(shell cat disks/dist/MICRONIX | grep -v ^# | cut -f 1)
DISKS1 = $(shell cat disks/dist/NEWER | grep -v ^# | cut -f 1)
filesystem: filesystem-skel src/tools/readall
	for i in $(DISKS) ; do \
		src/tools/readall -d filesystem disks/dist/$$i ; \
	done
	mkdir -p filesystem/newer
	for i in $(DISKS1) ; do \
		src/tools/readall -d filesystem/newer disks/dist/$$i ; \
	done
	mkdir -p filesystem/usr/src/sys filesystem/usr/src/cmd
	cp src/micronix/*akefile filesystem/usr/src
	for i in cmd include sys lib ; do \
		cp -r src/micronix/$$i filesystem/usr/src ; \
	done
	mkdir -p filesystem/old
	# The distribution's /dev predates src/micronix/dev/devlist, so it
	# has no /dev/proc and misses later nodes.  Add any devlist node it
	# does not already carry, leaving the distribution's own links - the
	# console and tty names, /dev/root - as they are.
	grep -v '^#' src/micronix/dev/devlist | while read t m n name; do \
		[ -z "$$name" ] && continue; \
		[ -e filesystem/dev/$$name ] || [ -L filesystem/dev/$$name ] || \
			ln -sf "$${t}dev($$m,$$n)" filesystem/dev/$$name ; \
	done

#
# The filesystem skeleton, from source alone: the directory tree, /dev
# (from src/micronix/dev/devlist, the same list create_vol mknod's onto a
# volume), and the shell's startup files.  This is the part of `filesystem`
# that does not need the distribution disks - see docs/DISTRIBUTION-FREE.md.
# It is a separate target because `filesystem` still reads the distribution
# binaries; when the porting gap in that doc is closed, this folds in and
# the readall loops go away.
#
DEVROOT = filesystem/dev
.PHONY: filesystem-skel
filesystem-skel:
	mkdir -p filesystem/bin filesystem/dev filesystem/etc filesystem/lib \
		filesystem/libexec filesystem/include filesystem/tmp filesystem/old \
		filesystem/usr/bin filesystem/usr/lib filesystem/usr/man \
		filesystem/usr/include filesystem/usr/src filesystem/usr/adm \
		filesystem/usr/spool
	rm -rf $(DEVROOT) && mkdir $(DEVROOT)
	grep -v '^#' src/micronix/dev/devlist | while read t m n name; do \
		[ -z "$$name" ] && continue; \
		ln -sf "$${t}dev($$m,$$n)" $(DEVROOT)/$$name; \
	done
	: > filesystem/.login

clean:
	for dir in src src/hwsim src/micronix ; do \
		(cd $$dir ; make clean) \
	done

#
# A clobbered tree is a checkout: nothing is left that a make just
# made.
#
# The recursion is the whole of it for the directories a GNUmakefile
# builds in order.  What it cannot reach is here: the NODEBUG
# simulator (d1p and its library have names of their own), the guest's
# select(2) harness, and the outputs of the top-level targets, which
# land in the root, kernels/, dist/ and disks/ where no recursion goes.
# And then the last line of defence, because the per-directory lists
# have holes and always will: what the tree ignores and does not track
# is what a build makes, so after everything above has had its turn,
# that set is deleted too.  A file worth keeping is tracked - that is
# what the .gitignore says of every recovered artifact under extra/ and
# lib/objects - so nothing tracked is ever named, and the exceptions
# below are the ignore entries that are not build output: imported and
# recovered trees, this machine's secrets, and what a run leaves
# behind (a delta is the disk, a log a recording, a lock a claim on an
# image).
#
clobber:
	for dir in src src/hwsim src/micronix ; do \
		(cd $$dir ; make clobber) \
	done
	for dir in src/lib src/hwsim/d1 ; do \
		(cd $$dir ; make clobber NODEBUG=1) \
	done
	(cd src/micronix/test/seltest ; make clobber)
	rm -rf filesystem bin libexec ccc lib usr sim sim280 man
	#
	# Also here for a tree that is not a git checkout - a source tar
	# has no .git and the sweep below is skipped.  *.o catches the
	# stray host objects in the root, micronix.k the kernel a REGEN
	# step copies out of sys/, kernels/ its dated mates.
	#
	rm -f *.o micronix.k
	rm -f kernels/micronix.ccc kernels/micronix.ccc.sym kernels/unix.*
	rm -f dist/*.IMD dist/*.img disks/bootdisks/*.img
	rm -rf disks/new
	rm -rf disks/q540-dual disks/wunderbus disks/wunderbus-mio \
		disks/mio-cascade disks/ss1 disks/wren.img
	find disks -name '*.vol' -delete
	rm -f disks/hdinstall/hddma-0
	rm -rf src/micronix/stand/nic/.pio
	#
	# The sweep.  --directory collapses wholly ignored trees
	# (src/tools/destdir, sys/cccobj, the PlatformIO build); the
	# second pass takes the ignored files in directories that also
	# hold sources.  Both use the same keep list.
	#
	if [ -z "$$(git rev-parse --show-cdup 2>/dev/null)" ] && \
		git rev-parse --git-dir >/dev/null 2>&1 ; then \
		keep='(^|/)(attic|extra|old|resources|\.claude)(/|$$)'; \
		keep="$$keep|(^|/)secrets\.h$$"; \
		keep="$$keep|(^|/)(typescript|logfile|benchmem)(\..*)?$$"; \
		keep="$$keep|(^|/)[^/]*(\.lock|-delta|\.trace|\.swp)$$"; \
		keep="$$keep|(^|/)\.(gdbargs|last)$$"; \
		keep="$$keep|^disks/hdinstall/sys$$"; \
		git ls-files -o -i --exclude-standard --directory | \
			grep -vE "$$keep" | \
			while IFS= read -r f ; do rm -rf "$$f" ; done ; \
		git ls-files -o -i --exclude-standard | \
			grep -vE "$$keep" | \
			while IFS= read -r f ; do rm -rf "$$f" ; done ; \
	fi

rebuildfs:
	rm -rf filesystem
	$(MAKE) filesystem

#
# The bootable install diskettes: one per medium stand/boot builds a
# boot image for, made by the script in disks/bootdisks.  Three things
# have to exist first and each is a different part of the tree - the
# boot images (stand, cross built), the installer (src/tools) and the
# userland they carry (make filesystem).  The medium is named once, to
# the script; the geometry, the filesystem size and the diskette's own
# root minor all come out of the tree from there.
#
# They land in disks/bootdisks as <medium>.img and are gitignored build
# output, like a .vol - generated, never committed.
#
BOOTDISKS = d8ss d8ds d5ds

bootdisks: filesystem src/tools/mnix src/tools/setdev toolchain
	$(MAKE) -C src/micronix/stand/boot djbootimgs bootimgs
	for i in $(BOOTDISKS) ; do \
		disks/bootdisks/create_bootdisk $$i || exit 1 ; \
	done
