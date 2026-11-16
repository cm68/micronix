QUARTUS ?= $(HOME)/intelFPGA_lite/22.1std/quartus/bin

all: v11.sof

v11.sof:
	$(QUARTUS)/quartus_sh --flow compile v11

program: v11.sof
	$(QUARTUS)/quartus_pgm -c USB-Blaster -m jtag -o "p;output_files/v11.sof"

clean:
	rm -rf db incremental_db output_files greybox_tmp

.PHONY: all program clean
