QUARTUS ?= $(HOME)/intelFPGA_lite/22.1std/quartus/bin
CABLE ?=

SOF = output_files/modtest.sof
JIC = output_files/modtest.jic

all: $(SOF)

$(SOF):
	$(QUARTUS)/quartus_sh --flow compile modtest

# cable.sh picks the attached programmer (FT245R original or
# USB-Blaster II); CABLE= overrides it.  See ../FLASH.md.
program: $(SOF)
	@cable='$(CABLE)'; \
	if [ -z "$$cable" ]; then cable=$$(QUARTUS='$(QUARTUS)' ../cable.sh) || exit 1; fi; \
	$(QUARTUS)/quartus_pgm -c "$$cable" -m jtag -o "p;$(SOF)"

$(JIC): $(SOF)
	$(QUARTUS)/quartus_cpf -c -d EPCS16 -s EP4CE10 $(SOF) $(JIC)

flash: $(JIC)
	../flash.sh $(JIC)

verify: $(JIC)
	../flash.sh --verify $(JIC)

clean:
	rm -rf db incremental_db output_files greybox_tmp

.PHONY: all program flash verify clean
