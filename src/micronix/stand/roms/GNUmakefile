#
# assemble the monitor roms and generate list and symbols for simulator
#
# micronix/stand/roms/GNUmakefile
#
# Changed: <2023-07-10 14:47:33 curt>
#
# vim: tabstop=4 shiftwidth=4 noexpandtab:

OBJ = mon375.bin mon447.bin mon500.bin l1boot.bin \
      mon280.bin l1boot280.bin
SYM = mon375.sym mon447.sym mon500.sym l1boot.sym \
      mon280.sym l1boot280.sym
SRC = mon375.s mon447.s mon500.s l1boot.s \
      mon280.s mon280boot.s l1boot280.s z280.inc

all: $(OBJ) $(SYM)

install: $(OBJ) $(SYM)
	cp $(OBJ) $(SYM) ..

%.bin: %.cim
	dd if=$< of=$@ bs=1024 skip=2 count=2
	#dd if=$< of=$@ bs=1024 skip=2 count=2 seek=2

# the level 1 boot is a flat 4k image at 0xf000 - no on-board data below it,
# so the cim is already the code and just needs padding to the full 4k
l1boot.bin: l1boot.cim
	cp l1boot.cim $@
	truncate -s 4096 $@

# Z280 monitor: a 12 KB flash image.  Offset 0 is the boot stub,
# offset 1000h the 4K monitor image (mon500.s with Z280 defined),
# offset 2000h the 4K level 1 selector.  Each part is padded to a
# full 4K page; none may exceed one.
mon280.bin: mon280boot.cim mon280.cim l1boot280.cim
	@set -e; for f in mon280boot.cim mon280.cim l1boot280.cim; do \
		sz=`wc -c < $$f`; \
		if [ $$sz -gt 4096 ]; then \
			echo "$$f is $$sz bytes, larger than one 4K page"; exit 1; \
		fi; \
	done
	dd if=mon280boot.cim of=$@ bs=4096 count=1 conv=sync 2>/dev/null
	dd if=mon280.cim of=$@ bs=4096 seek=1 count=1 conv=sync 2>/dev/null
	dd if=l1boot280.cim of=$@ bs=4096 seek=2 count=1 conv=sync 2>/dev/null
	truncate -s 12288 $@

l1boot280.bin: l1boot280.cim
	@sz=`wc -c < $<`; if [ $$sz -gt 4096 ]; then \
		echo "$< is $$sz bytes, larger than one 4K page"; exit 1; \
	fi
	cp $< $@
	truncate -s 4096 $@

mon280.cim mon280.lst: z280.inc mon500.s
mon280boot.cim mon280boot.lst: z280.inc
l1boot280.cim l1boot280.lst: l1boot.s

%.lst %.cim: %.s
	../../../tools/zmac --oo lst,cim --od . -n $<

%.sym: %.lst
	cat $< | awk ' \
		/^Symbol Table/ { k=1 ; next } \
		/=/ { next } \
		(k == 1) { k++; next } \
		(k == 2) { printf "0x%04x %s\n", strtonum("0x" $$2), $$1; next } \
		' > $@

clean:
	rm -f *.cim *.lst *.bin *.sym

clobber: clean
