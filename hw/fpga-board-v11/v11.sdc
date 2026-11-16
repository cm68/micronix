# 50 MHz module oscillator; the PLL makes the 4 MHz CPU clock.
create_clock -name clk50 -period 20.000 [get_ports CLK_50]
derive_pll_clocks
derive_clock_uncertainty

# The SD engine, the SPI arbiter and the UART backend run on clk50; the
# CPU side runs on the PLL clock.  They meet only through the
# toggle-synchronised done pulses and the 8250/2651 status levels, so
# the two domains are asynchronous by design.
set_clock_groups -asynchronous \
    -group [get_clocks clk50] \
    -group [get_clocks {pll|altpll_component|auto_generated|pll1|clk[0]}]
