#
# makefile for lex
#
# micronix/cmd/lex/makefile
#
# The native build: this runs inside micronix, under the make in
# cmd/make, against the compiler in /bin/ccc.  The GNUmakefile beside
# it cross builds the same programs on the host.
#
# Two products: lex, and liblc.a which is linked into the scanner lex
# generates.  ncform is copied into that scanner too, so it is
# installed beside the library.  lex links liby.a for yyerror; its
# yyparse and main members are not pulled because lex already defines
# both symbols.  /lib/liby.a is named outright because ccc searches
# the per-architecture /lib/z80 directory for -l.
#
# vim: tabstop=4 shiftwidth=4 noexpandtab:

CC	= ccc
CFLAGS	= -O -Dunix
BIN	= /bin
LIBDIR	= /lib
AUXDIR	= /usr/lib/lex
MAN	= lex.1
MANDIR	= /usr/man/man1
PROG	= lex
OBJS	= main.o header.o sub1.o sub2.o y.tab.o
LIBOBJS	= libmai.o allprint.o yyless.o yywrap.o ereject.o
HDRS	= ldefs.c once.c

all: $(PROG) liblc.a

$(PROG): $(OBJS)
	$(CC) $(CFLAGS) -o $@ $(OBJS) /lib/liby.a

liblc.a: $(LIBOBJS)
	rm -f $@
	ar r $@ $(LIBOBJS)

$(OBJS) $(LIBOBJS): $(HDRS)

install: $(PROG) liblc.a
	mkdir -p $(BIN)
	cp $(PROG) $(BIN)/$(PROG)
	mkdir -p $(LIBDIR)
	cp liblc.a $(LIBDIR)/liblc.a
	mkdir -p $(AUXDIR)
	cp ncform $(AUXDIR)/ncform
	mkdir -p $(MANDIR)
	cp $(MAN) $(MANDIR)/$(MAN)

clean:
	rm -f $(OBJS) $(LIBOBJS) *.nam *.tok *.x

clobber: clean
	rm -f $(PROG) liblc.a

#
# verify - the inverse of install: every installed artifact against
# the one this build just produced.  Run it after a clobber and a
# second build to prove the rebuild matches what the first
# generation installed.
#
verify: $(PROG) liblc.a
	cmp $(PROG) $(BIN)/$(PROG)
	cmp liblc.a $(LIBDIR)/liblc.a
	cmp ncform $(AUXDIR)/ncform
	cmp $(MAN) $(MANDIR)/$(MAN)
