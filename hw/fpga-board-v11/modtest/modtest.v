// Waveshare CoreEP4CE10 on its own: the four user LEDs on the module
// flash together at about 1.5 Hz.  Proves the bitstream downloads and
// the module's 50 MHz oscillator runs, without the V1.1a carrier.
//
// LED pin map from the Waveshare pin-configuration file:
//   LED[0] = D12, LED[1] = C11, LED[2] = B10, LED[3] = B7
// The LEDs are active low.

module modtest (
    input  wire       CLK_50,   // E16, the module's 50 MHz oscillator
    output wire [3:0] LED       // the four module LEDs, active low
);

    reg [24:0] div = 25'd0;

    always @(posedge CLK_50)
        div <= div + 25'd1;

    wire flash_on = div[24];            // ~0.67 s half period

    assign LED = flash_on ? 4'h0 : 4'hF;

endmodule
