QUARTUS ?= $(HOME)/intelFPGA_lite/22.1std/quartus/bin
CABLE ?=

SOF = output_files/v11.sof
JIC = output_files/v11.jic

all: $(SOF)

$(SOF):
	$(QUARTUS)/quartus_sh --flow compile v11

# SRAM configuration: volatile, gone at power-off.  cable.sh picks the
# attached programmer (FT245R original or USB-Blaster II); CABLE=
# overrides it.
program: $(SOF)
	@cable='$(CABLE)'; \
	if [ -z "$$cable" ]; then cable=$$(QUARTUS='$(QUARTUS)' ./cable.sh) || exit 1; fi; \
	$(QUARTUS)/quartus_pgm -c "$$cable" -m jtag -o "p;$(SOF)"

# Write the image to the module's EPCS16 so the board configures itself
# at power-up.  -d is the configuration device, -s the FPGA.
$(JIC): $(SOF)
	$(QUARTUS)/quartus_cpf -c -d EPCS16 -s EP4CE10 $(SOF) $(JIC)

# The command-line .jic flow does not reliably bring up the flash
# loader by itself, and the chain glitches briefly after each
# operation; flash.sh loads the SFL, settles the chain, programs and
# verifies, retrying each step.
flash: $(JIC)
	./flash.sh $(JIC)

verify: $(JIC)
	./flash.sh --verify $(JIC)

clean:
	rm -rf db incremental_db output_files greybox_tmp

.PHONY: all program flash verify clean
