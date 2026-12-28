#
# top of the micronix cross build
#
# /GNUmakefile
#
# This drives the cross build only.  The "makefile" beside it is the
# native build that runs inside the simulator.
#
# hitech and whitesmith are deliberately not here.  Neither is part of
# the build any more: the compiler that builds this tree is ccc, built
# into $(BIN) by "make hostcc".  Their sources are still in the tree,
# with their own makefiles, and are built by hand if they are built at
# all.
#
# vim: tabstop=4 shiftwidth=4 noexpandtab:

#
# include is here now.  It was not, and nothing in the cross build
# looked at that directory at all: the headers in /usr/src/include
# were whatever had been copied there in 2023, and four of them had
# drifted from the tree.  It goes FIRST - what everything else
# compiles against is installed before anything compiles.
#
#
# etc is here for the same reason and after the same gap: it is a
# directory of plain files that the simulated filesystem's /etc is
# built from, nothing in the cross build looked at it, and a file added
# to it did not reach the machine.  See its GNUmakefile - it is a
# source directory of seeds and is installed by the cross build only.
#
DIRS = include etc lib libexec cmd sys stand cpm

#
# The top GNUmakefile is a leaf like the rest: DEPTH is the distance to
# GNUmakefile.inc, which sits here, so it is ".".  Everything shared
# comes from there - the compiler and librarian, the install/clean/
# update rules, and install-hwsim/install-usersim for the simulators.
# What stays below is only what is top-specific: the host tools built
# here rather than in a DIR, and the opt-in installs into a prefix.
#
DEPTH = .

#
# Put the system headers where the compiler looks for them.
#
# ccc resolves <sys/...> out of its system include directory - libdir
# up one and into include, see cmd/ccc/ccc.c - and that search runs
# before -I.  These are the headers that directory should be holding:
# sys/stat.h, sys/fs.h, sys/dir.h, types.h and the rest are the
# system's, and the system is this tree.  Until they are installed,
# every command that stats a file has to be told where to look.
#
# Nothing here escalates.  $(PREFIX) is usually not ours, so this is an
# install you ask for and run as a user who can write there, or stage
# with DESTDIR and copy the result into place outside make.
#
SYSINC	 = $(DESTDIR)$(PREFIX)/ccc/include

#
# NOT copied: the headers ccc installs under these names.  A command
# links the libc built in lib/libc, and that libc is compiled against
# ccc's stdio.h; this tree's stdio.h is the old Whitesmith one and its
# FILE is a different shape.  Since the system include directory is
# searched first, copying ours over ccc's would not fail to build - it
# would give every command a FILE that disagrees with the library
# implementing it, and corrupt buffers at run time.  They are the C
# library's interface, and the C library owns them.
#
# These stay in the tree because the native build inside the simulator
# uses them, out of /include, against the compiler that matches them.
#
CCCOWNED = cpm.h errno.h hitech.h setjmp.h stdio.h time.h
SYSHDRS	 = 8080.h alloc.h bios.h crypt.h dirent.h dtab.h dump.h fio.h \
	 fslib.h grp.h mtab.h obj.h pascal.h pwd.h std.h types.h utmp.h

# The top level's update ships src.tar as well, so it owns the target.
OWN_UPDATE = 1

include $(DEPTH)/GNUmakefile.inc

.PHONY: hostcc hostrt toolchain bootstrap sysinstall sysrt install-man-host install-host footprint footprint-z280 footprint280 cpmdist

#
# The librarian, built for the HOST.
#
# The archives this tree makes are read by a linker that also runs on
# the host, so the program that writes them has to be a host binary -
# and cmd/ar builds the z80 one, which cannot.  Same source, two
# targets.
#
# It is called mxar and not ar because the system's ar would shadow
# the one that reads micronix archives for everything on this machine.
# The "mx" prefix is what this tree uses for a host program that speaks
# micronix - see mxccc and mxnm - and NOT the ".mx" suffix, which means
# a micronix executable, which this is not: it is an ELF binary that
# reads and writes micronix archives.
#
# It is built HERE and not in cmd/ar because DIRS is "include lib
# libexec cmd sys", and the libraries are archived before cmd is
# reached.  The symbol lister is the same shape: cmd/nm builds the z80
# one, and this builds mxnm beside mxar, in $(BIN).
#
ARMX	 = $(BIN)/mxar
ARSRC	 = cmd/ar/ar.c
NMX	 = $(BIN)/mxnm
NMSRC	 = cmd/nm/nm.c lib/libutil/wsobj.c
#
# size is the same shape, and the same kind of program: cmd/size builds
# the z80 command that reports an object's segment sizes, and this
# builds mxsize from that one source, because the object it reads is
# micronix's and the host's size cannot.  Like mxnm it needs nothing
# but itself and obj.h, so it is built here rather than fetched from
# the directory's own rule.
#
MXSIZE	 = $(BIN)/mxsize
MXSIZESRC = cmd/size/size.c
SETDEVX	 = $(BIN)/setdev
SETDEVSRC = cmd/setdev/setdev.c
#
# lz4, the same shape again: cmd/lz4 builds the z80 one for the guest,
# and this builds the host one.  Both are needed by the same thing - tar
# z compresses and decompresses through whichever of the pair is local
# - so the distribution packer, which runs here, wants mxlz4 and the
# guest wants lz4.  They speak one stream format, the LZ4 frame
# format with the history window narrowed to 16K, so a stream written
# by either is read by the other.
#
# mxunlz4 is the reverse and is built beside it: not because anything
# on the host decompresses in anger, but because it is the only way to
# check a stream the packer wrote without booting a machine to do it.
#
MXLZ4	 = $(BIN)/mxlz4
MXLZ4SRC = cmd/lz4/lz4.c
MXUNLZ4	 = $(BIN)/mxunlz4
MXUNLZ4SRC = cmd/unlz4/unlz4.c
#
# The distribution packer, the same shape a third time: cmd/packsrc
# builds the z80 one for the guest, and this builds the host one that
# create_dist runs.  It reads a directory tree and writes tar files
# right-sized to a volume, and it is in C rather than shell and awk so
# that it needs nothing the tree does not build itself - no sort, no
# find -printf, no gawk, and the same source runs on micronix.
#
MXPAKSRC = $(BIN)/packsrc
MXPAKSRCSRC = cmd/packsrc/packsrc.c
#
# And the tar the packer's archives have to be readable by, built for the
# host for the same reason: the distribution is put together here, and
# the thing that reads an archive on the other end is cmd/tar.  A host
# tar means an archive can be checked against the reader that will
# actually open it, instead of against the system's tar - which is a
# stricter checker and a different format, and so a good second opinion
# but not the one that decides.
#
# Both tars now speak the same bytes: packsrc's headers are spelled the
# way cmd/tar/tar.c spells them, so an archive from either compares equal
# to the other but for the owner.
#
MXTAR	 = $(BIN)/mxtar
MXTARSRC = cmd/tar/tar.c
HOSTCC	?= gcc
#
# -idirafter, not -I: include/ holds the old Whitesmith stdio.h and the
# v6 sys/*.h, and putting it on the -I path would shadow the host's own.
# obj.h is not a host header, so it falls through to include/.
#
HOSTCFLAGS ?= -w -std=gnu89 -Dlinux -idirafter $(DEPTH)/include

#
# The host tools are prerequisites of all, not part of the recursion,
# so the librarian exists before lib is archived.  This is a
# prerequisite line only - the recipe is GNUmakefile.inc's.
#
# They are listed once because toolchain wants the same set, and a
# second listing would drift.
#
HOSTTOOLS = $(ARMX) $(NMX) $(MXSIZE) $(SETDEVX) $(MXLZ4) $(MXUNLZ4) $(MXPAKSRC) $(MXTAR)

all: $(HOSTTOOLS)

#
# Everything a directory rule needs to RUN, and nothing that is built
# with it: the compiler and its passes (hostcc), the host tools in
# $(BIN), the runtime archives built with that compiler (lib), and
# those archives where the driver looks for them (hostrt).  After this,
# "make -C cmd/make" - and every other GNUmakefile in the tree - has
# what it needs.
#
# It is bootstrap up to the point it starts cross building, and it is
# a separate target for the reason hostcc is: the runtime cannot be a
# prerequisite of the compiler that makes it.  bootstrap depends on it
# so the order is written down once.
#
toolchain: hostcc $(HOSTTOOLS)
	$(MAKE) -C lib
	$(MAKE) hostrt

#
# clobber removes the host tools and src.tar as well as what the
# recursion removes.  GNUmakefile.inc's clobber reads GENERATED.
#
GENERATED = src.tar srctar.tar $(HOSTTOOLS)

$(ARMX): $(ARSRC)
	mkdir -p $(BIN)
	$(HOSTCC) $(HOSTCFLAGS) -o $@ $(ARSRC)

#
# The host symbol lister.  nm on micronix, mx-prefixed here like mxar
# and mxccc: it reads micronix objects, which the system nm cannot.
# Built from the same sources as cmd/nm, with the machine's own cc.
#
$(NMX): $(NMSRC)
	mkdir -p $(BIN)
	$(HOSTCC) $(HOSTCFLAGS) -o $@ $(NMSRC)

#
# The object sizer, built beside the lister and for the same reason:
# cmd/size's program is the one that knows the micronix header, and
# obj.h comes from include/ through the -idirafter in HOSTCFLAGS.
#
$(MXSIZE): $(MXSIZESRC)
	mkdir -p $(BIN)
	$(HOSTCC) $(HOSTCFLAGS) -o $@ $(MXSIZESRC)

$(SETDEVX): $(SETDEVSRC)
	mkdir -p $(BIN)
	$(HOSTCC) $(HOSTCFLAGS) -o $@ $(SETDEVSRC)

#
# The compressor and its reverse, for the host.  One source each, and
# neither reads a micronix object, so they want no library - the plain
# HOSTCFLAGS rule the three above use, and not host.mk, which exists to
# link the compiler's passes against libccc.
#
$(MXLZ4): $(MXLZ4SRC)
	mkdir -p $(BIN)
	$(HOSTCC) $(HOSTCFLAGS) -o $@ $(MXLZ4SRC)

$(MXUNLZ4): $(MXUNLZ4SRC)
	mkdir -p $(BIN)
	$(HOSTCC) $(HOSTCFLAGS) -o $@ $(MXUNLZ4SRC)

$(MXPAKSRC): $(MXPAKSRCSRC)
	mkdir -p $(BIN)
	$(HOSTCC) $(HOSTCFLAGS) -o $@ $(MXPAKSRCSRC)

$(MXTAR): $(MXTARSRC)
	mkdir -p $(BIN)
	$(HOSTCC) $(HOSTCFLAGS) -o $@ $(MXTARSRC)

#
# The cross compiler, built here from these sources: the seven passes
# and the driver, with the machine's own cc, into $(BIN) and
# $(HOSTROOT)/libexec.
#
# Then the runtime beside it, because the driver adds crt0.o and
# libc.a from its own lib directory whatever else is on the link line,
# and works that directory out from argv[0] - $(BIN)/mxccc reads
# $(HOSTROOT)/ccc/lib/z80 or /z280 and $(HOSTROOT)/ccc/include.  The
# archives have to exist before anything links, which is why this is a
# target you ask for and not part of all: the libraries are built by
# the compiler it installs.
#
#	make hostcc		build the compiler
#	make			build the tree with it, once lib is made
#	make hostrt		put the runtime where it can find it
#
HOSTCCDIRS = libexec/pass0 libexec/c0 libexec/c1 libexec/peep \
	     libexec/pass02 libexec/c02 libexec/c12 libexec/peep2 \
	     cmd/asz cmd/ld libexec/astpp cmd/ccc

hostcc: $(ARMX)
	@for d in $(HOSTCCDIRS); do $(MAKE) -C $$d host || exit 1; done
	@echo "host compiler in $(BIN)/mxccc"

hostrt:
	@mkdir -p $(HOSTROOT)/ccc/lib/z80 $(HOSTROOT)/ccc/lib/z280 \
	          $(HOSTROOT)/ccc/include/sys $(HOSTROOT)/ccc/include/cpm
	cp lib/libc/z80/libc.a lib/libunix/z80/libunix.a \
	   lib/libunix/z80/crt0.o lib/libccc/z80/libccc.a \
	   lib/libfloat/z80/libfloat.a $(HOSTROOT)/ccc/lib/z80
	cp lib/libc/z280/libc.a lib/libunix/z280/libunix.a \
	   lib/libunix/z280/crt0.o lib/libccc/z280/libccc.a \
	   lib/libfloat/z280/libfloat.a $(HOSTROOT)/ccc/lib/z280
	rm -f $(HOSTROOT)/ccc/lib/libc.a $(HOSTROOT)/ccc/lib/libc2.a \
	      $(HOSTROOT)/ccc/lib/libunix.a $(HOSTROOT)/ccc/lib/libunix2.a \
	      $(HOSTROOT)/ccc/lib/crt0.o $(HOSTROOT)/ccc/lib/crt02.o \
	      $(HOSTROOT)/ccc/lib/libccc.a $(HOSTROOT)/ccc/lib/libccc2.a \
	      $(HOSTROOT)/ccc/lib/libfloat.a $(HOSTROOT)/ccc/lib/libfloat2.a
	#
	# The CP/M runtime is the pass-only one: a target directory keeps
	# its own libc.a and its own crtcpm.o, and -m cpm reads them from
	# here.  hostrt used to leave cpm empty because nothing built -m
	# cpm in the tree except formatmw, with its own -i.
	#
	@mkdir -p $(HOSTROOT)/ccc/lib/cpm
	cp lib/libc/z80/libc.a lib/libcpm/libcpm.a lib/libcpm/libcpmp.a \
	   lib/libcpm/crtcpm.o $(HOSTROOT)/ccc/lib/cpm
	#
	# No micronix headers go here any more, and that is the change.
	# The compiler resolves <sys/...> out of this directory when a
	# build does not say otherwise, so filling it meant a second
	# copy of the tree's headers, refreshed whenever somebody
	# remembered to run this.  It cost a day: mkfs wrote s_time at
	# one offset and the kernel read it at another, out of two
	# vintages of sys/fs.h.  GNUmakefile.inc sets -i to the tree's
	# lib/include now, so no build reads a copy and there is nothing
	# here to keep in step.  Taken out rather than left, so a build
	# that does depend on the default directory stops at the include
	# and says so, instead of compiling against something stale.
	#
	rm -f $(HOSTROOT)/ccc/include/*.h
	rm -f $(HOSTROOT)/ccc/include/sys/*.h
	#
	# CP/M keeps a header tree here, and the reason is FILE.  Its
	# stdio.h sits over fcb's and has different flag bits, so it
	# cannot share the micronix one.  Nothing in the tree builds
	# -m cpm with an -i of its own - stand/formatmw is the one that
	# does - which is why this stays.
	#
	# The C library's headers, with the CP/M ones over them.  cp
	# onto a link would write through it, into the tree, so -f
	# unlinks first.
	#
	@for f in lib/include/*.h lib/include/sys/*.h cpm/include/*.h; do \
		ln -sf ../../../src/micronix/$$f \
			$(HOSTROOT)/ccc/include/cpm/$${f##*/}; \
	done
	@echo "runtime in $(HOSTROOT)/ccc/lib"

# ---------------------------------------------------------------------
# cpmdist - the CP/M distribution in one top-level directory.
#
# The compiler is built twice, and the CP/M half has its own shape:
# .COM files, 8.3 library names, flat headers.  This gathers them in
# $(HOSTROOT)/cpm, beside the ccc/ runtime tree, so a CP/M disk can be
# populated from one place.
#
# The passes are built in throwaway copies under cpm/.build: building
# with -m cpm in the source directories would overwrite the Micronix
# passes the rest of the tree links and the footprint gate measures.
# The copies are cleaned first, or make would keep the Micronix binary
# it finds already newer than its sources.
#
# asz and ld use fopen/printf/fgetc, which the pass-only libcpm does
# not have.  They are attempted and left out with a message when the
# link fails; the compiler passes themselves need no stdio.
# ---------------------------------------------------------------------
CPMDIST	= $(HOSTROOT)/cpm
CPMBUILD = $(CPMDIST)/.build
CPMPASSES = pass0 c0 c1

cpmdist: toolchain
	rm -rf $(CPMDIST)
	mkdir -p $(CPMDIST) $(CPMBUILD)
	cp lib/libc/z80/libc.a $(CPMDIST)/libc.a
	cp lib/libcpm/libcpm.a $(CPMDIST)/libcpm.a
	cp lib/libcpm/libcpmp.a $(CPMDIST)/libcpmp.a
	cp lib/libcpm/crtcpm.o $(CPMDIST)/crtcpm.o
	cp lib/libccc/z80/libccc.a $(CPMDIST)/libccc.a
	cp lib/libfloat/z80/libfloat.a $(CPMDIST)/libfloat.a
	cp lib/libutil/libutil.a $(CPMDIST)/libutil.a
	for f in lib/include/*.h cpm/include/*.h; do \
		b=$$(basename $$f); \
		cp $$f $(CPMDIST)/$$b; \
	done
	for d in $(CPMPASSES); do \
		cp -a libexec/$$d $(CPMBUILD)/$$d; \
		$(MAKE) -C $(CPMBUILD)/$$d DEPTH=$(CURDIR) clean >/dev/null 2>&1 || true; \
		libs='$(CURDIR)/lib/libccc/z80/libccc.a'; \
		case $$d in c0|c1) libs="$$libs $(CURDIR)/lib/libcpm/libcpmp.a";; esac; \
		$(MAKE) -C $(CPMBUILD)/$$d DEPTH=$(CURDIR) \
			CCFLAGS='-m cpm -O' TREELIBS= LIBS="$$libs" \
			INC='-I$(CURDIR)/include' all || exit 1; \
		cp $(CPMBUILD)/$$d/$$d $(CPMDIST)/$$d.com; \
	done
	$(MAKE) -C cmd/ccc cpm
	cp cmd/ccc/ccc.com $(CPMDIST)/ccc.com
	for d in peep astpp; do \
		cp -a libexec/$$d $(CPMBUILD)/$$d; \
		$(MAKE) -C $(CPMBUILD)/$$d DEPTH=$(CURDIR) clean >/dev/null 2>&1 || true; \
		if $(MAKE) -C $(CPMBUILD)/$$d DEPTH=$(CURDIR) \
			CCFLAGS='-m cpm -O' TREELIBS= INC='-I$(CURDIR)/include' all \
			>$(CPMBUILD)/$$d.log 2>&1; then \
			cp $(CPMBUILD)/$$d/$$d $(CPMDIST)/$$d.com; \
		else \
			echo "cpmdist: $$d needs a stdio runtime; not included"; \
		fi; \
	done
	for d in asz ld; do \
		cp -a cmd/$$d $(CPMBUILD)/$$d; \
		$(MAKE) -C $(CPMBUILD)/$$d DEPTH=$(CURDIR) clean >/dev/null 2>&1 || true; \
		if $(MAKE) -C $(CPMBUILD)/$$d DEPTH=$(CURDIR) \
			CCFLAGS='-m cpm -O' TREELIBS= INC='-I$(CURDIR)/include' all \
			>$(CPMBUILD)/$$d.log 2>&1; then \
			cp $(CPMBUILD)/$$d/$$d $(CPMDIST)/$$d.com; \
		else \
			echo "cpmdist: $$d needs a stdio runtime; not included"; \
		fi; \
	done
	rm -rf $(CPMBUILD)
	chmod 644 $(CPMDIST)/*
	@echo "CP/M distribution in $(CPMDIST)"

#
# The same runtime, for an installed host compiler: under $(PREFIX)/ccc
# rather than the tree.  The layout is hostrt's, only the root differs;
# the driver reads it out of /usr/local/ccc when run from /usr/local/bin
# (LIBSUF in ccc.c), which keeps this tree's runtime out of the
# /usr/local/lib and /usr/local/usr/include an installed cc looks in.
#
# Opt-in, and unprivileged.  DESTDIR stages the whole tree under a root
# the builder owns; to install into /usr/local, run it as a user who
# can write there.
#
sysrt:
	mkdir -p $(DESTDIR)$(PREFIX)/ccc/lib/z80 $(DESTDIR)$(PREFIX)/ccc/lib/z280 \
		  $(DESTDIR)$(PREFIX)/ccc/include/sys \
		  $(DESTDIR)$(PREFIX)/ccc/include/cpm
	cp lib/libc/z80/libc.a lib/libunix/z80/libunix.a \
	   lib/libunix/z80/crt0.o lib/libccc/z80/libccc.a \
	   lib/libfloat/z80/libfloat.a $(DESTDIR)$(PREFIX)/ccc/lib/z80
	cp lib/libc/z280/libc.a lib/libunix/z280/libunix.a \
	   lib/libunix/z280/crt0.o lib/libccc/z280/libccc.a \
	   lib/libfloat/z280/libfloat.a $(DESTDIR)$(PREFIX)/ccc/lib/z280
	rm -f $(DESTDIR)$(PREFIX)/ccc/lib/libc.a $(DESTDIR)$(PREFIX)/ccc/lib/libc2.a \
	      $(DESTDIR)$(PREFIX)/ccc/lib/libunix.a $(DESTDIR)$(PREFIX)/ccc/lib/libunix2.a \
	      $(DESTDIR)$(PREFIX)/ccc/lib/crt0.o $(DESTDIR)$(PREFIX)/ccc/lib/crt02.o \
	      $(DESTDIR)$(PREFIX)/ccc/lib/libccc.a $(DESTDIR)$(PREFIX)/ccc/lib/libccc2.a \
	      $(DESTDIR)$(PREFIX)/ccc/lib/libfloat.a $(DESTDIR)$(PREFIX)/ccc/lib/libfloat2.a
	cp include/*.h $(DESTDIR)$(PREFIX)/ccc/include
	cp include/sys/*.h $(DESTDIR)$(PREFIX)/ccc/include/sys
	cp lib/include/*.h $(DESTDIR)$(PREFIX)/ccc/include
	cp lib/include/sys/*.h $(DESTDIR)$(PREFIX)/ccc/include/sys
	cp lib/include/*.h $(DESTDIR)$(PREFIX)/ccc/include/cpm
	cp lib/include/sys/*.h $(DESTDIR)$(PREFIX)/ccc/include/cpm
	cp cpm/include/*.h $(DESTDIR)$(PREFIX)/ccc/include/cpm
	@echo "runtime in $(DESTDIR)$(PREFIX)/ccc/lib"

# The bootstrap: build the cross compiler, the host tools and the boot
# images the build runs (setdev stamps the kernel, mxnm lists symbols,
# mxlz4/mxunlz4 and mxtar pack the distribution, bootimg is what the rom
# reads), build the runtime it links against, then cross-build every Z80
# binary and install it into the filesystem the simulator boots.  That
# filesystem is the seed the native build - "cd /usr/src ; make install"
# - rebuilds from.
#
# The host tools go into $(BIN), the tree's own bin/ - not /usr/local -
# so a bootstrap needs nothing installed outside the tree.
#
# The order is the whole of it, the INSTALLATION.md recipe as one target:
#
#	toolchain	hostcc, the host tools, lib and hostrt
#	all		every Z80 binary (the host tools are already there)
#	install		every Z80 binary, into the filesystem
#
bootstrap: toolchain
	$(MAKE) all
	$(MAKE) install

sysinstall:
	mkdir -p $(SYSINC)/sys
	install -m 644 include/sys/*.h $(SYSINC)/sys
	(cd include && install -m 644 $(SYSHDRS) $(SYSINC))
	@echo "installed: $(SYSINC)/sys, and $(words $(SYSHDRS)) headers beside it"
	@echo "not installed, the C library owns them: $(CCCOWNED)"

#
# Every man page in the tree, mirrored under $(MXMAN) so mxman can read
# it without booting anything.  MXROOT is this checkout by default, and
# the mx tools are built into bin/ beside it; set MXROOT to a prefix to
# mirror a system copy instead, as a user who can write there.
#
# These are NOT the pages the system installs.  What installs is one
# page per command beside its source, plus libunix's section 2 and libc's
# section 3, and that is what lands in the simulator's /usr/man.  This
# is a superset: it also carries the recovered 1.61 pages and the 1.3
# ones off the floppy, including the pages for commands this tree has
# not built yet, which are the reason for having it - they are readable
# nowhere else.
#
# Every directory installs its own MANSRCS - see INSTALLMANHOST in
# GNUmakefile.inc - so there is no list here to fall out of date.  The
# recursion covers cmd/, lib/ and the rest; man/ is entered after it
# because its pages are the archive above and no command owns them.
# Collisions between an archive page and a page beside a source were
# settled in the tree, the originals under old- names.
#
install-man-host:
	$(RECURSE)
	$(MAKE) -C man install-man-host

#
# The cross man and formatter, built for the host and installed into
# $(PREFIX)/bin, where the other mx tools go.  mxman reads $(MXMAN) and
# execs mxform by name, so the formatter has to be on the path.
#
# Opt-in and unprivileged, like sysinstall and sysrt: DESTDIR stages
# it, and /usr/local is for a user who can write there.
#
install-host:
	$(MAKE) -C cmd/man host
	$(MAKE) -C cmd/form host
	mkdir -p $(DESTDIR)$(PREFIX)/bin
	install -m 755 $(BIN)/mxman $(BIN)/mxform $(DESTDIR)$(PREFIX)/bin/

#
# There is deliberately no host-page install on "make install" any
# more.  It used to be a prerequisite here, which meant every cross
# install - and every bootstrap - mirrored the pages under a prefix
# that was not the builder's and reached for sudo to do it.  The tree's
# own build refreshes man/ ("make man" at the top), and a prefix copy
# is asked for by naming MXROOT and running install-man-host.
#

#
# The top of the source tree the simulator sees.  The recursion fills
# in /usr/src/lib, /usr/src/cmd and the rest; this ships the makefile
# that drives them, which nothing did - /usr/src/makefile was a 2023
# copy that still had "cd sys" commented out and had never heard of
# libexec.  Beside it were a Makefile and a GNUmakefile from the same
# era, neither of which anything reads on that machine.
#
# --keep-newer-files, as everywhere else: a makefile edited inside
# micronix is not to be overwritten by an older one from here.
#
# This update is top-specific: it ships src.tar (the makefile above),
# which GNUmakefile.inc's update does not know about, so it overrides
# that rule.  ROOT comes from GNUmakefile.inc, included above.
#
DEST	 = $(ROOT)/usr/src
NOWARN	 = --warning=no-ignore-newer
src.tar: makefile
	tar -f src.tar -c makefile

update: src.tar
	$(RECURSE)
	mkdir -p $(DEST)
	tar -f src.tar -C $(DEST) --keep-newer-files -x $(NOWARN)

#
# One tar of the whole source tree - sources only, no .o or built
# binaries - for create_vol to ship onto a volume.  It reuses update,
# which stages exactly the sources (SRCS) per directory, but points it
# at a scratch tree so the tar is not polluted by whatever an earlier
# update left in the filesystem's /usr/src.  create_vol puts it on the
# volume with "mnix tar x -C /usr/src".
#
SRCTREE = srctree
SRCTAR = srctar.tar

#
# The files, listed, and not the directory they live in.  "tar -c ."
# archives every entry it finds, which is not the same set as the one
# update just staged: it is whatever is in the directory, and it puts a
# member in the archive for each directory as well.  Naming the files
# makes the archive the staged set and nothing else.
#
# The list is built after the staging, from the staged tree, rather
# than from SRCS - the recursion is what knows which files, per
# directory, and asking it twice would be a second answer to the same
# question.  Names go in without the leading "./" that find writes, so
# the archive reads as "cmd/ar/ar.c" and matches what the
# per-directory tars carry.
#
# mnix tar x makes the path to each file it writes, so an archive of
# files alone extracts whole.  See tarx in src/tools/mnix.c.
#
.PHONY: tarfile
tarfile:
	rm -rf $(SRCTREE)
	$(MAKE) update ROOT=$(abspath $(SRCTREE))
	cd $(abspath $(SRCTREE))/usr/src && \
		find . -type f -print | sed 's|^\./||' > $(abspath $(SRCTAR)).list && \
		tar -f $(abspath $(SRCTAR)) -c -T $(abspath $(SRCTAR)).list
	rm -f $(abspath $(SRCTAR)).list
	rm -rf $(SRCTREE)

#
# The tipping-point guard (see libexec/GNUmakefile): can the compiler
# compile itself on the user-mode simulator?  Fails on out-of-memory,
# a gap below FLOOR (default 256), or divergence from the host.
#
footprint:
	$(MAKE) -C libexec footprint

footprint-z280 footprint280:
	$(MAKE) -C libexec footprint-z280

#
# The controller regression matrix: a floppy install, a hard disk boot,
# and a native build - install, clobber, build again, verify - for each
# of the disk controllers.  The script clobbers the tree and rebuilds
# everything from source before it starts, so what is tested is this
# tree and not whatever was left built.  It finds the tree from its own
# path, so it is invoked here by path; -d names the working directory
# and -c restricts the controllers (see the script's usage).
#
REGRESSION	= ../../disks/hdinstall/matrix_test
REGRESSIONDIR	?= /tmp/matrix
REGRESSIONFLAGS	?=

.PHONY: regression-test
regression-test:
	$(REGRESSION) -d $(REGRESSIONDIR) $(REGRESSIONFLAGS)
