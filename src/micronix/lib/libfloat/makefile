#
# makefile for libfloat
#
# micronix/lib/libfloat/makefile
#
# The native build: this runs inside micronix, under the make in
# cmd/make, against the compiler in /bin/ccc.  The cross build is the
# GNUmakefile beside this one; the object lists are the same.
#
# vim: tabstop=4 shiftwidth=4 noexpandtab:

CC	= ccc
CFLAGS	= -O
AR	= ar
LIBDIR	= /lib
TARGET	= z80/libfloat.a
Z2TARGET = z280/libfloat.a

LOCAL	= fcmp.o fnum.o atof.o vprintf.o
FLOATIO	= printf.o fprintf.o sprintf.o scanf.o fscanf.o sscanf.o \
	  doprnt.o doscan.o
OBJS	= $(LOCAL) fwrap.o $(FLOATIO) float.o flmul.o

Z2LOCAL	= fcmp.2.o fnum.2.o atof.2.o vprintf.2.o
Z2FLOATIO = printf.2.o fprintf.2.o sprintf.2.o scanf.2.o fscanf.2.o sscanf.2.o \
	  doprnt.2.o doscan.2.o
Z2OBJS	= $(Z2LOCAL) fwrap.2.o $(Z2FLOATIO) float.2.o flmul2.2.o

all: $(TARGET)
	@if /bin/sh -c /bin/z280 >/dev/null 2>&1; then make $(Z2TARGET); else /bin/true; fi

z280: $(Z2TARGET)

$(TARGET): $(OBJS)
	mkdir -p z80
	rm -f $(TARGET)
	$(AR) cr $(TARGET) $(OBJS)

$(Z2TARGET): $(Z2OBJS)
	mkdir -p z280
	rm -f $(Z2TARGET)
	$(AR) cr $(Z2TARGET) $(Z2OBJS)

#
# Z280 objects: same sources, compiled with -2.
#
.SUFFIXES :
.SUFFIXES : .s .c .2.o

.s.2.o :
	$(CC) -2 $(CFLAGS) -c -o $@ $<

.c.2.o :
	$(CC) -2 $(CFLAGS) -c -o $@ $<

$(LOCAL): $*.c
	$(CC) $(CFLAGS) -c $*.c

fwrap.o: fwrap.s
	$(CC) $(CFLAGS) -c fwrap.s

printf.o: ../libunix/printf.c
	$(CC) $(CFLAGS) -c ../libunix/printf.c

fprintf.o: ../libunix/fprintf.c
	$(CC) $(CFLAGS) -c ../libunix/fprintf.c

sprintf.o: ../libc/sprintf.c
	$(CC) $(CFLAGS) -c ../libc/sprintf.c

scanf.o: ../libunix/scanf.c
	$(CC) $(CFLAGS) -c ../libunix/scanf.c

fscanf.o: ../libunix/fscanf.c
	$(CC) $(CFLAGS) -c ../libunix/fscanf.c

sscanf.o: ../libc/sscanf.c
	$(CC) $(CFLAGS) -c ../libc/sscanf.c

doprnt.o: ../libc/doprnt.c
	$(CC) $(CFLAGS) -c ../libc/doprnt.c

doscan.o: ../libc/doscan.c
	$(CC) $(CFLAGS) -c ../libc/doscan.c

float.o: ../libc/float.s
	$(CC) $(CFLAGS) -c ../libc/float.s

flmul.o: ../libc/flmul.s
	$(CC) $(CFLAGS) -c ../libc/flmul.s

flmul2.2.o: ../libc/flmul2.s
	$(CC) -2 $(CFLAGS) -c -o $@ ../libc/flmul2.s

printf.2.o: ../libunix/printf.c
	$(CC) -2 $(CFLAGS) -c -o $@ ../libunix/printf.c

fprintf.2.o: ../libunix/fprintf.c
	$(CC) -2 $(CFLAGS) -c -o $@ ../libunix/fprintf.c

sprintf.2.o: ../libc/sprintf.c
	$(CC) -2 $(CFLAGS) -c -o $@ ../libc/sprintf.c

scanf.2.o: ../libunix/scanf.c
	$(CC) -2 $(CFLAGS) -c -o $@ ../libunix/scanf.c

fscanf.2.o: ../libunix/fscanf.c
	$(CC) -2 $(CFLAGS) -c -o $@ ../libunix/fscanf.c

sscanf.2.o: ../libc/sscanf.c
	$(CC) -2 $(CFLAGS) -c -o $@ ../libc/sscanf.c

doprnt.2.o: ../libc/doprnt.c
	$(CC) -2 $(CFLAGS) -c -o $@ ../libc/doprnt.c

doscan.2.o: ../libc/doscan.c
	$(CC) -2 $(CFLAGS) -c -o $@ ../libc/doscan.c

float.2.o: ../libc/float.s
	$(CC) -2 $(CFLAGS) -c -o $@ ../libc/float.s

install: $(TARGET)
	mkdir -p $(LIBDIR)/z80
	cp $(TARGET) $(LIBDIR)/z80/libfloat.a
	rm -f $(LIBDIR)/libfloat.a $(LIBDIR)/libfloat2.a
	@if /bin/sh -c /bin/z280 >/dev/null 2>&1; then make z280-install; else /bin/true; fi

z280-install: $(Z2TARGET)
	mkdir -p $(LIBDIR)/z280
	cp $(Z2TARGET) $(LIBDIR)/z280/libfloat.a

clean:
	rm -f $(OBJS) $(Z2OBJS)

clobber: clean
	rm -f $(TARGET) $(Z2TARGET)

#
# verify - the inverse of install: every installed artifact against
# the one this build just produced.
#
verify: $(TARGET)
	cmp $(TARGET) $(LIBDIR)/z80/libfloat.a
	@if /bin/sh -c /bin/z280 >/dev/null 2>&1; then make z280-verify; else /bin/true; fi

z280-verify: $(Z2TARGET)
	cmp $(Z2TARGET) $(LIBDIR)/z280/libfloat.a
