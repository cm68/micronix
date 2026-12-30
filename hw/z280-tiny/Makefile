IVERILOG = iverilog -g2005 -I rtl
BUILD = build
TESTS = tb_basic tb_isa tb_z280 tb_int tb_more tb_async tb_precise tb_alu16 tb_edext tb_irq2 tb_superext tb_superext2 tb_superext3 tb_ea tb_local tb_cache tb_uart

all: gen $(addprefix $(BUILD)/,$(TESTS))
	@for t in $(TESTS); do echo "== $$t =="; ./$(BUILD)/$$t || exit 1; done

gen:
	python3 gen/gen_core.py

$(BUILD)/%: sim/%.v rtl/z280_tiny.v rtl/z280_alu.v rtl/z280_uart.v rtl/z280_cache.v rtl/z280_ucode_lo.hex rtl/z280_ucode_hi.hex rtl/z280_decode.hex
	@mkdir -p $(BUILD)
	$(IVERILOG) -o $@ rtl/z280_alu.v rtl/z280_uart.v rtl/z280_cache.v rtl/z280_tiny.v sim/$*.v

clean:
	rm -rf $(BUILD)
