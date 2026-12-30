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

    task p8(input [7:0] v);
        begin mem[at] = v; at = at + 1; end
    endtask
    task p16(input [15:0] v);
        begin mem[at] = v[7:0]; mem[at + 1] = v[15:8]; at = at + 2; end
    endtask

    initial begin
        fail = 0;
        for (i = 0; i < 32768; i = i + 1) mem[i] = 8'h00;
        mem[0] = 8'hc3; mem[1] = 8'h00; mem[2] = 8'h01; // JP 0100
        at = 16'h0100;

        // LD SP,7000
        p8(8'h31); p16(16'h7000);

        // LD IX,2000 ; LD IY,3000
        p8(8'hdd); p8(8'h21); p16(16'h2000);
        p8(8'hfd); p8(8'h21); p16(16'h3000);

        // LD A,5a ; LD (IX+5),A ; LD A,00 ; LD A,(IX+5) ; LD B,IXH
        p8(8'h3e); p8(8'h5a);
        p8(8'hdd); p8(8'h77); p8(8'h05);
        p8(8'h3e); p8(8'h00);
        p8(8'hdd); p8(8'h7e); p8(8'h05);
        p8(8'hdd); p8(8'h44);
        // LD (IY-1),A ; LD A,(IY-1) ; LD D,A
        p8(8'hfd); p8(8'h77); p8(8'hff);
        p8(8'h3e); p8(8'h00);
        p8(8'hfd); p8(8'h7e); p8(8'hff);
        p8(8'h57);
        // LD IXH,12 -> IX=1200
        p8(8'hdd); p8(8'h26); p8(8'h12);

        // LD HL,2005 ; SET 2,(HL) (CB D6) ; RES 6,(HL) (CB B6)
        p8(8'h21); p16(16'h2005);
        p8(8'hcb); p8(8'hd6);
        p8(8'hcb); p8(8'hb6);

        // LD A,81 ; RLC A (CB 07) -> A=03 ; store A at 2007
        p8(8'h3e); p8(8'h81);
        p8(8'hcb); p8(8'h07);
        p8(8'h32); p16(16'h2007);

        // loop: LD B,3 ; XOR A ; loop: INC A ; DJNZ loop
        p8(8'h06); p8(8'h03);
        p8(8'haf);
        p8(8'h3c);
        p8(8'h10); p8(8'hfd);

        // LD (2006),A
        p8(8'h32); p16(16'h2006);

        // conditional call: Z is clear, CALL NZ 0300
        p8(8'hc4); p16(16'h0300);
        // BIT 7,(HL) last flag-changing instruction: Z=1
        p8(8'hcb); p8(8'h7e);
        // HALT
        p8(8'h76);

        // subroutine 0300: LD A,0xaa ; RET
        mem[16'h0300] = 8'h3e; mem[16'h0301] = 8'haa;
        mem[16'h0302] = 8'hc9;

        reset_n = 0;
        repeat (4) @(posedge clk);
        reset_n = 1;
        cycles = 0;
        while (halt_n && cycles < 6000) begin
            @(posedge clk);
            cycles = cycles + 1;
        end
        if (halt_n) $display("TIMEOUT pc=%04x", dut.u_front.pc);

        check("halted", !halt_n);
        check("IX+5 store/load to IY-1, D=5a",
              mem[16'h2fff] == 8'h5a && dut.u_exec.rf[3] == 8'h5a);
        check("IXH write", {dut.u_exec.rf[17], dut.u_exec.rf[16]} == 16'h1200);
        check("CB set/res/bit", mem[16'h2005] == 8'h1e && dut.u_exec.rf[6][6] == 1'b1);
        check("CB RLC A", mem[16'h2007] == 8'h03);
        check("DJNZ loop", mem[16'h2006] == 8'h03);
        check("CALL NZ reached subroutine", dut.u_exec.rf[7] == 8'haa);
        check("SP restored after CALL/RET", {dut.u_exec.rf[21], dut.u_exec.rf[20]} == 16'h7000);

        $display("fail=%0d cycles=%0d", fail, cycles);
        $finish;
    end
endmodule
