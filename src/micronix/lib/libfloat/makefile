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

LOCAL	= fcmp.o fnum.o atof.o vprintf.o
FLOATIO	= printf.o fprintf.o sprintf.o scanf.o fscanf.o sscanf.o \
	  doprnt.o doscan.o
OBJS	= $(LOCAL) fwrap.o $(FLOATIO) float.o

all: $(TARGET)

$(TARGET): $(OBJS)
	rm -f $(TARGET)
	$(AR) cr $(TARGET) $(OBJS)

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

install: $(TARGET)
	mkdir -p $(LIBDIR)
	cp $(TARGET) $(LIBDIR)/$(TARGET)

clean:
	rm -f $(OBJS)

clobber: clean
	rm -f $(TARGET)
