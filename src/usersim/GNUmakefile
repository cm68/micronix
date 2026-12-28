#
# GNUmakefile for user mode simulator
#
# usersim/GNUmakefile
#
# Changed: <2023-06-20 12:05:59 curt>
#
# vim: tabstop=4 shiftwidth=4 noexpandtab:

LDFLAGS = -L../lib -lsim -lcurses # -lmem

OBJECTS = usersim.o nic.o
Z280OBJECTS = usersim280.o z280.o nic280.o monitor280.o gui280.o
TARGETS = sim sim280

include ../GNUmakefile.inc

# these sources are K&R-era C.  A gcc new enough to make an implicit
# declaration an error rather than a warning will not build them at
# all, which is why the binary here had outlived its source.
CFLAGS += -std=gnu89

sim: $(OBJECTS) ../lib/libsim.a
	$(CC) $(CFLAGS) -o $@ $(OBJECTS) $(LDFLAGS)

sim280: $(Z280OBJECTS) ../lib/libsim.a
	$(CC) $(CFLAGS) -o $@ $(Z280OBJECTS) $(LDFLAGS)

usersim.o: usersim.c

nic.o: ../hwsim/d1/nic.c ../hwsim/d1/nic.h
	$(CC) $(CFLAGS) -I../hwsim/d1 -c -o $@ ../hwsim/d1/nic.c

# The Z280 build is a separate object set and binary: usersim280.o is
# usersim.c built against z280glue.h, z280.o is the Z280 interpreter,
# and the monitor/gui copies are compiled with the same -DZ280 so they
# speak the Z280 register layout instead of the chips Z80 one.
usersim280.o: usersim.c ../include/z280glue.h ../include/z80glue.h
	$(CC) $(CFLAGS) -DZ280 -c -o $@ usersim.c

z280.o: z280.c ../include/z280glue.h
	$(CC) $(CFLAGS) -c -o $@ z280.c

nic280.o: ../hwsim/d1/nic.c ../hwsim/d1/nic.h
	$(CC) $(CFLAGS) -DZ280 -I../hwsim/d1 -c -o $@ ../hwsim/d1/nic.c

monitor280.o: ../lib/monitor.c ../include/z280glue.h ../include/z80glue.h
	$(CC) $(CFLAGS) -DZ280 -I../include -c -o $@ ../lib/monitor.c

gui280.o: ../lib/gui.c ../include/z280glue.h ../include/z80glue.h
	$(CC) $(CFLAGS) -DZ280 -I../include -c -o $@ ../lib/gui.c

test: sim
	./sim -d ../../filesystem ../../filesystem/bin/ls

test280: sim280
	./sim280 -d ../../filesystem ../../filesystem/bin/ls

# Core tests: control registers, MMU, traps, SC and interrupts, with a
# flat 4MB physical memory and none of usersim's system-call layer.
z280_test: z280_test.c z280.c ../include/z280glue.h ../include/sim.h
	$(CC) $(CFLAGS) -o $@ z280_test.c z280.c

test280cpu: z280_test
	./z280_test

# Monitor ROM boot test: run the combined Z280 flash image under the
# existing Z280 core and a small model of the S-100 card.
z280_mon_test: z280_mon_test.c z280.c ../include/z280glue.h ../include/sim.h
	$(CC) $(CFLAGS) -o $@ z280_mon_test.c z280.c

test280rom: z280_mon_test
	$(MAKE) -C ../micronix/stand/roms mon280.bin l1boot280.sym
	./z280_mon_test
