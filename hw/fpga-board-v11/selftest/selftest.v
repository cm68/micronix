// V1.1a board self-test: the smallest design that proves the bitstream
// downloads, the 50 MHz oscillator runs, and the 5 V / 3.3 V rails are up.
//
// It touches nothing but the board's own D1-D8 bar, its buzzer, and the
// module oscillator.  No S-100 cycle is generated, no proto part is
// exercised, and no CPU core is instantiated.
//
//   D1-D8   all eight flash together at about 1.5 Hz
//   SP1     buzzes at about 2 kHz while the LEDs are lit
//
// If the LEDs are dark and the buzzer is silent, the bitstream did not
// configure (or a rail is missing).  If the LEDs flash but the buzzer is
// silent, look at JP15, Q1 and SP1.

module selftest (
    input  wire       CLK_50,   // E16, the module's 50 MHz oscillator
    output wire [7:0] F_BAR,    // D1-D8, active low
    output wire       BUZZER,   // P5-2 / JP15, active low into Q1
    input  wire [3:0] SW,       // SW2, the FPGA-only diagnostic selector
    output wire [3:0] MOD_LED   // the CoreEP4CE10's own four LEDs
);

    // ---------------------------------------------------------------
    // flash: 50 MHz / 2^25 gives a half period of 0.67 s
    // ---------------------------------------------------------------
    reg [24:0] div = 25'd0;

    always @(posedge CLK_50)
        div <= div + 25'd1;

    wire flash_on = div[24];

    assign F_BAR = flash_on ? 8'h00 : 8'hFF;

    // ---------------------------------------------------------------
    // tone: 2 kHz square wave, gated with the flash so the buzz and the
    // light are one event
    // ---------------------------------------------------------------
    reg [13:0] tone_div = 14'd0;
    reg        tone     = 1'b0;

    always @(posedge CLK_50) begin
        if (tone_div == 14'd12_499) begin
            tone_div <= 14'd0;
            tone     <= ~tone;
        end else
            tone_div <= tone_div + 14'd1;
    end

    assign BUZZER = ~(flash_on & tone);

    // The module's four LEDs mirror SW2 continuously, so a switch moved
    // while the design runs shows up on the module immediately.  Both
    // the contacts and the LEDs are active low; SW2 all on lights all
    // four.
    assign MOD_LED = SW[3:0];

endmodule
