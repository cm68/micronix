#
# build host tools
#
# these are things like native assemblers, disassemblers, file system checkers,
# extractors, inspectors, etc
#
# tools/GNUmakefile
#
# Changed: <2023-06-19 06:09:52 curt>
#
# vim: tabstop=4 shiftwidth=4 noexpandtab:

SIMTARGETS = \
	ar nm size imd disas dump \
	mnix dcheck icheck ncheck fsck readall imdd dumpsec setdev
	#mar  hitech

LDFLAGS = -lcurses
GENERATED = doc.inl zmac.c doc
TARGETS = $(SIMTARGETS) zmac strip hwsim

include ../GNUmakefile.inc

# The objects the filesystem tools link against ../lib.  They are named
# as prerequisites - not merely linked - so that make recurses into
# ../lib to rebuild them when their sources change; ../lib/GNUmakefile
# knows the .c -> .o dependencies this GNUmakefile cannot see.  The rule
# below is the whole of that recursion: an empty prerequisite list makes
# each object always out of date, and the inner make decides (cheaply)
# whether anything actually has to be rebuilt.
FSLIBS = ../lib/fslib.o ../lib/fslibfunc.o ../lib/imdlib.o ../lib/kv.o ../lib/util.o ../lib/lockfile.o

$(FSLIBS): FORCE
	$(MAKE) -C ../lib $(notdir $@)

FORCE:

.PHONY: FORCE

$(SIMTARGETS): ../lib/libsim.a

nm:	nm.o
	$(CC) $(CFLAGS) -o nm nm.o ../lib/disz80.o ../lib/util.o ../lib/whitesmith.o ../lib/mnix_sys.c $(LDFLAGS)

imd:	imd.o
	$(CC) $(CFLAGS) -o imd imd.o ../lib/imdlib.o ../lib/kv.o ../lib/util.o ../lib/lockfile.o $(LDFLAGS)

dumpsec: dumpsec.o
	$(CC) $(CFLAGS) -o dumpsec dumpsec.o ../lib/imdlib.o ../lib/kv.o ../lib/util.o ../lib/lockfile.o $(LDFLAGS)

disas:	disas.o
	$(CC) $(CFLAGS) -o disas disas.o ../lib/mnix_sys.o $(LDFLAGS)

mnix:	mnix.o mkfsfunc.o $(FSLIBS)
	$(CC) $(CFLAGS) -o mnix mnix.o mkfsfunc.o $(FSLIBS) $(LDFLAGS)

# The include path here is the tree's own system headers, and the cross
# build reads the same files: ccc resolves <sys/...> out of its system
# include directory, which GNUmakefile.inc points at the tree's
# lib/include rather than at a copy under $(HOSTROOT)/ccc.  That is what
# makes a host tool and a command agree about a struct both of them put
# on disk - they did not, once, and mkfs wrote s_time where the kernel
# was not reading it.  If a layout ever disagrees between the two sides
# again, this path and INC in GNUmakefile.inc are the two halves of the
# question.
#
# the mkfs worker, shared with cmd/mkfs and compiled here for the host.
mkfsfunc.o: ../micronix/cmd/mkfs/mkfsfunc.c
	$(CC) $(CFLAGS) -I../micronix/include -c ../micronix/cmd/mkfs/mkfsfunc.c -o $@

# the checkers and setdev moved into cmd/; compile them from there.  The
# checkers include <fslib.h> (host) and <types.h>/<sys/...> (micronix),
# so they need both include directories, in that order.
dcheck.o: ../micronix/cmd/dcheck/dcheck.c
	$(CC) $(CFLAGS) -I../include -I../micronix/include -c ../micronix/cmd/dcheck/dcheck.c -o $@

icheck.o: ../micronix/cmd/icheck/icheck.c
	$(CC) $(CFLAGS) -I../include -I../micronix/include -c ../micronix/cmd/icheck/icheck.c -o $@

ncheck.o: ../micronix/cmd/ncheck/ncheck.c
	$(CC) $(CFLAGS) -I../include -I../micronix/include -c ../micronix/cmd/ncheck/ncheck.c -o $@

#
# fsck's -a reads /etc/fstab with sscanf, perror, fclose and wait.  The
# micronix <stdio.h> in that include list is the Whitesmith one and
# declares none of them, and gcc 13 made an implicit declaration an
# error.  ccc, which builds the same source for the guest, has always
# taken one, so the host build says so too rather than teaching the
# shared source a second way to print and parse.
#
fsck.o: ../micronix/cmd/fsck/fsck.c
	$(CC) $(CFLAGS) -Wno-implicit-function-declaration \
		-I../include -I../micronix/include -c ../micronix/cmd/fsck/fsck.c -o $@

setdev.o: ../micronix/cmd/setdev/setdev.c
	$(CC) $(CFLAGS) -c ../micronix/cmd/setdev/setdev.c -o $@

dcheck:	dcheck.o $(FSLIBS)
	$(CC) $(CFLAGS) -o dcheck dcheck.o $(FSLIBS) $(LDFLAGS)

icheck:	icheck.o $(FSLIBS)
	$(CC) $(CFLAGS) -o icheck icheck.o $(FSLIBS) $(LDFLAGS)

ncheck:	ncheck.o $(FSLIBS)
	$(CC) $(CFLAGS) -o ncheck ncheck.o $(FSLIBS) $(LDFLAGS)

fsck:	fsck.o $(FSLIBS)
	$(CC) $(CFLAGS) -o fsck fsck.o $(FSLIBS) $(LDFLAGS)

readall:	readall.o $(FSLIBS)
	$(CC) $(CFLAGS) -o readall readall.o $(FSLIBS) $(LDFLAGS)

zmac: zmac.o mio.o doc.o
	$(CC) $(CFLAGS) -o zmac zmac.o mio.o doc.o

doc.o: doc.inl

doc.inl: doc.c doc.txt
	$(CC) -Wall -DMK_DOC -o doc doc.c
	./doc >/dev/null
	rm -f ./doc

zmac.c: zmac.y
	bison --output=zmac.c zmac.y

imdd: imdd.c
	cc -o imdd imdd.c

strip: strip.c
	$(CC) $(CFLAGS) -o strip strip.c

hwsim:	hwsim.c ../lib/json.o ../lib/lockfile.o
	$(CC) $(CFLAGS) -I../include -o hwsim hwsim.c ../lib/json.o ../lib/lockfile.o

setdev:	setdev.o
	$(CC) $(CFLAGS) -o setdev setdev.o $(LDFLAGS)

test: disas
	./disas tests/mw.o

test1: disas
	./disas -c 0xa72a 0xa72e 0xa732 0xa736 0xa73a 0xa73e 0xa742 0xa746 \
		0xa48e 0xa4d3 0xa799 0xa79a 0xa4eb 0xa2de \
		./tests/m167 >tests/m167.out

test2: disas
	./disas ../../lib/libm/idiv.o

testd:	dcheck
	for i in ../../disks/dist/*.IMD ; do \
		echo $$i ; \
		./dcheck $$i ; \
	done;

testi:	icheck
	for i in ../../disks/dist/*.IMD ; do \
		echo $$i ; \
		./icheck $$i ; \
	done;

testn:	ncheck
	for i in ../../disks/dist/*.IMD ; do \
		echo $$i ; \
		./ncheck $$i ; \
	done;

testf:	fsck
	for i in ../../disks/dist/*.IMD ; do \
		echo $$i ; \
		./fsck -n $$i ; \
	done;

install: disas
	cp disas ~/bin


