`timescale 1ns/1ps
module tb;
    reg clk = 0;
    reg reset_n = 0;
    reg wait_n = 1;
    reg [7:0] di;
    wire [7:0] do_;
    wire [23:0] pa;
    wire [15:0] a;
    wire m1_n, mreq_n, iorq_n, rd_n, wr_n, rfsh_n, halt_n, busak_n;

    reg [7:0] mem [0:32767];
    integer i, at, fail, cycles;

    z280_tiny dut (
        .reset_n(reset_n), .clk_bus(clk), .clk_core(clk), .wait_n(wait_n),
        .int_n(1'b1), .nmi_n(1'b1), .busrq_n(1'b1), .rdy_n(4'b1111),
        .m1_n(m1_n), .mreq_n(mreq_n), .iorq_n(iorq_n),
        .rd_n(rd_n), .wr_n(wr_n), .rfsh_n(rfsh_n),
        .halt_n(halt_n), .busak_n(busak_n),
        .a(a), .pa(pa), .di(di), .do_o(do_),
        .local_addr(), .local_sel(1'b0),
        .local_req(), .local_we(), .local_wdata(),
        .local_rdata(8'h00), .local_ready(1'b0)
);

    always #5 clk = ~clk;
    always @* begin
        di = 8'hff;
        if (!mreq_n && !rd_n && pa[23:15] == 9'd0)
            di = mem[pa[14:0]];
    end
    always @(posedge clk) begin
        if (!mreq_n && !wr_n && pa[23:15] == 9'd0)
            mem[pa[14:0]] <= do_;
    end

    task check(input [639:0] what, input ok);
        begin
            if (!ok) begin
                $display("FAIL %0s", what);
                fail = fail + 1;
            end else
                $display("ok   %0s", what);
        end
    endtask

    task clear_mem;
        integer k;
        begin
            for (k = 0; k < 32768; k = k + 1) mem[k] = 8'h00;
            mem[0] = 8'hc3; mem[1] = 8'h00; mem[2] = 8'h01;
        end
    endtask

    task do_reset;
        begin
            reset_n = 0;
            repeat (4) @(posedge clk);
            reset_n = 1;
        end
    endtask

    task run_halt;
        begin
            cycles = 0;
            while (halt_n && cycles < 4000) begin
                @(posedge clk);
                cycles = cycles + 1;
            end
            if (halt_n) $display("TIMEOUT pc=%04x", dut.u_front.pc);
        end
    endtask

    task p8(input [7:0] v);
        begin mem[at] = v; at = at + 1; end
    endtask
    task p16(input [15:0] v);
        begin mem[at] = v[7:0]; mem[at + 1] = v[15:8]; at = at + 2; end
    endtask
    task ld_hl(input [15:0] v);
        begin p8(8'h21); p16(v); end
    endtask
    task ld_de(input [15:0] v);
        begin p8(8'h11); p16(v); end
    endtask
    task ld_bc(input [15:0] v);
        begin p8(8'h01); p16(v); end
    endtask

    initial begin
        fail = 0;

        // ------------------------------------------------------
        // 16-bit pair ops: loads, flags, alternate registers
        // ------------------------------------------------------
        clear_mem();
        at = 16'h0100;
        p8(8'h31); p16(16'h7000);
        // LD (nn),HL / LD HL,(nn) round trip
        ld_hl(16'h1234);
        p8(8'h22); p16(16'h2000);
        ld_hl(16'h0000);
        p8(8'h2a); p16(16'h2000);
        p8(8'h22); p16(16'h2002);
        // ADD HL,DE sets H/C and preserves S/Z/PV
        p8(8'haf);                         // XOR A -> Z=1,PV=1 (F=44)
        ld_hl(16'hffff); ld_de(16'h0001);
        p8(8'h19);                         // ADD HL,DE -> 0000, H=1 C=1
        p8(8'h22); p16(16'h2004);
        p8(8'hf5); p8(8'hc1); p8(8'h79); p8(8'h32); p16(16'h2006);
        // INC BC preserves flags
        p8(8'haf);                         // F=44
        ld_bc(16'hffff);
        p8(8'h03);                         // INC BC -> 0000
        p8(8'hc5); p8(8'he1);              // PUSH BC ; POP HL
        p8(8'h22); p16(16'h2008);
        p8(8'hf5); p8(8'hc1); p8(8'h79); p8(8'h32); p16(16'h200a);
        // POP AF restores A and flags
        p8(8'haf); p8(8'h37);              // XOR A; SCF -> F=45
        p8(8'h3e); p8(8'ha5);              // LD A,A5 (F unchanged)
        p8(8'hf5);                         // PUSH AF
        p8(8'haf);                         // clobber A/F
        p8(8'hf1);                         // POP AF
        p8(8'h32); p16(16'h200c);          // A=A5
        p8(8'hf5); p8(8'hc1); p8(8'h79); p8(8'h32); p16(16'h200d); // F=45
        // EX AF,AF' swaps A/F
        p8(8'h3e); p8(8'h11);              // A=11
        p8(8'h08);                         // EX AF,AF'
        p8(8'h3e); p8(8'h33);              // A=33
        p8(8'h08);                         // EX AF,AF'
        p8(8'h32); p16(16'h200e);          // A=11
        p8(8'h08); p8(8'h32); p16(16'h200f); // A=33
        // EXX swaps BC/DE/HL
        ld_bc(16'h1111); ld_de(16'h2222); ld_hl(16'h3333);
        p8(8'hd9);                         // EXX
        ld_bc(16'haaaa); ld_de(16'hbbbb); ld_hl(16'hcccc);
        p8(8'hd9);                         // EXX
        p8(8'h22); p16(16'h2010);          // HL=3333
        p8(8'heb); p8(8'h22); p16(16'h2012); // DE=2222
        p8(8'h76);                         // HALT
        do_reset();
        run_halt();
        check("LD (nn),HL / LD HL,(nn) roundtrip",
              {mem[16'h2003], mem[16'h2002]} == 16'h1234);
        check("ADD HL,DE result", {mem[16'h2005], mem[16'h2004]} == 16'h0000);
        check("ADD HL,DE flags H/C preserved Z/PV", mem[16'h2006] == 8'h55);
        check("INC BC wrap", {mem[16'h2009], mem[16'h2008]} == 16'h0000);
        check("INC BC preserves flags", mem[16'h200a] == 8'h44);
        check("POP AF restores A", mem[16'h200c] == 8'ha5);
        check("POP AF restores flags", mem[16'h200d] == 8'h45);
        check("EX AF,AF' swaps", mem[16'h200e] == 8'h11 &&
              mem[16'h200f] == 8'h33);
        check("EXX swaps HL", {mem[16'h2011], mem[16'h2010]} == 16'h3333);
        check("EXX swaps DE", {mem[16'h2013], mem[16'h2012]} == 16'h2222);
        check("EXX swaps BC", {dut.u_exec.rf[1], dut.u_exec.rf[0]} == 16'h1111);

        $display("fail=%0d cycles=%0d", fail, cycles);
        $finish;
    end
endmodule
