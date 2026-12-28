#
# makefile for libccc
#
# micronix/lib/libccc/makefile
#
# The native build: this runs inside micronix, under the make in
# cmd/make, against the compiler in /bin/ccc.  The GNUmakefile beside
# it cross builds the same archive on the host.
#
# The compiler's own runtime - fmtlong and libutil - which the passes
# in /libexec are linked against.
#
# vim: tabstop=4 shiftwidth=4 noexpandtab:

CC	= ccc
#
# -O is the peephole pass.  The cross build passes it too - see
# GNUmakefile.inc, which explains why it is not optional on a machine
# where the heap is whatever is left of 64k after the image.
#
CFLAGS	= -O
AR	= ar
LIBDIR	= /lib
TARGET	= z80/libccc.a
Z2TARGET = z280/libccc.a
OBJS	= libutil.o fmtlong.o
Z2OBJS	= libutil.2.o fmtlong.2.o

all: $(TARGET) $(Z2TARGET)

$(TARGET): $(OBJS)
	mkdir -p z80
	rm -f $(TARGET)
	$(AR) cr $(TARGET) $(OBJS)

$(Z2TARGET): $(Z2OBJS)
	mkdir -p z280
	rm -f $(Z2TARGET)
	$(AR) cr $(Z2TARGET) $(Z2OBJS)

$(OBJS): $*.c
	$(CC) $(CFLAGS) -c $*.c

libutil.2.o: libutil.c
	$(CC) -2 $(CFLAGS) -c -o $@ libutil.c

fmtlong.2.o: fmtlong.c
	$(CC) -2 $(CFLAGS) -c -o $@ fmtlong.c

install: $(TARGET) $(Z2TARGET)
	mkdir -p $(LIBDIR)/z80 $(LIBDIR)/z280
	cp $(TARGET) $(LIBDIR)/z80/libccc.a
	cp $(Z2TARGET) $(LIBDIR)/z280/libccc.a
	rm -f $(LIBDIR)/libccc.a $(LIBDIR)/libccc2.a

clean:
	rm -f $(OBJS) $(Z2OBJS) *.nam *.tok *.x

clobber: clean
	rm -f $(TARGET) $(Z2TARGET)

#
# verify - the inverse of install: every installed artifact against
# the one this build just produced.  Run it after a clobber and a
# second build to prove the rebuild matches what the first
# generation installed.
#
verify: $(TARGET) $(Z2TARGET)
	cmp $(TARGET) $(LIBDIR)/z80/libccc.a
	cmp $(Z2TARGET) $(LIBDIR)/z280/libccc.a
