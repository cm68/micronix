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
TARGET	= libfloat.a
Z2TARGET = libfloat2.a

LOCAL	= fcmp.o fnum.o atof.o vprintf.o
FLOATIO	= printf.o fprintf.o sprintf.o scanf.o fscanf.o sscanf.o \
	  doprnt.o doscan.o
OBJS	= $(LOCAL) fwrap.o $(FLOATIO) float.o flmul.o

Z2LOCAL	= fcmp.2.o fnum.2.o atof.2.o vprintf.2.o
Z2FLOATIO = printf.2.o fprintf.2.o sprintf.2.o scanf.2.o fscanf.2.o sscanf.2.o \
	  doprnt.2.o doscan.2.o
Z2OBJS	= $(Z2LOCAL) fwrap.2.o $(Z2FLOATIO) float.2.o flmul2.2.o

all: $(TARGET) $(Z2TARGET)

$(TARGET): $(OBJS)
	rm -f $(TARGET)
	$(AR) cr $(TARGET) $(OBJS)

$(Z2TARGET): $(Z2OBJS)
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

install: $(TARGET) $(Z2TARGET)
	mkdir -p $(LIBDIR)
	cp $(TARGET) $(LIBDIR)/$(TARGET)
	cp $(Z2TARGET) $(LIBDIR)/$(Z2TARGET)

clean:
	rm -f $(OBJS) $(Z2OBJS)

clobber: clean
	rm -f $(TARGET) $(Z2TARGET)
