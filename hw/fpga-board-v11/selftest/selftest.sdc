# The module's 50 MHz oscillator; nothing crosses a clock domain here.
create_clock -name clk50 -period 20.000 [get_ports CLK_50]
derive_clock_uncertainty
