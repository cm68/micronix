#
# makefile for libexec
#
# micronix/libexec/makefile
#
# The native build: this runs inside micronix, under the make in
# cmd/make, and drives the makefile in each pass's directory.  make
# install is what puts them in /libexec.
#
# This make has no wildcard and no macros to speak of, so each
# directory is named twice per rule, as lib/makefile does.
#
# pass0, c0 and c1 are named here.  They want _fmtlong and _fmtstr out
# of lib/libccc, which each of their makefiles names in LIBS, and which
# installs as /lib/libccc.a.
#
# vim: tabstop=4 shiftwidth=4 noexpandtab:

all:
	cd pass0 ; make all
	cd c0 ; make all
	cd c1 ; make all
	cd peep ; make all
	cd astpp ; make all
	cd pass02 ; make all
	cd c02 ; make all
	cd c12 ; make all
	cd peep2 ; make all

install:
	cd pass0 ; make install
	cd c0 ; make install
	cd c1 ; make install
	cd peep ; make install
	cd astpp ; make install
	cd pass02 ; make install
	cd c02 ; make install
	cd c12 ; make install
	cd peep2 ; make install

clean:
	cd pass0 ; make clean
	cd c0 ; make clean
	cd c1 ; make clean
	cd peep ; make clean
	cd astpp ; make clean
	cd pass02 ; make clean
	cd c02 ; make clean
	cd c12 ; make clean
	cd peep2 ; make clean

clobber:
	cd pass0 ; make clobber
	cd c0 ; make clobber
	cd c1 ; make clobber
	cd peep ; make clobber
	cd astpp ; make clobber
	cd pass02 ; make clobber
	cd c02 ; make clobber
	cd c12 ; make clobber
	cd peep2 ; make clobber

#
# verify - the inverse of install, one level down: every
# directory compares its just-built artifact with the one the
# first generation installed.
#
verify:
	cd pass0 ; make verify
	cd c0 ; make verify
	cd c1 ; make verify
	cd peep ; make verify
	cd astpp ; make verify
	cd pass02 ; make verify
	cd c02 ; make verify
	cd c12 ; make verify
	cd peep2 ; make verify
