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
    reg [7:0] io_rd [0:255];
    integer i, at, fail, cycles;
    integer pc_target;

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
    wire [7:0] io_port = pa[7:0];
    always @* begin
        di = 8'hff;
        if (!mreq_n && !rd_n && pa[23:15] == 9'd0)
            di = mem[pa[14:0]];
        if (!iorq_n && !rd_n)
            di = io_rd[io_port];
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
            while (halt_n && cycles < 12000) begin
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
        begin mem[at] = v[7:0]; mem[at+1] = v[15:8]; at = at + 2; end
    endtask
    task ld_hl(input [15:0] v); begin p8(8'h21); p16(v); end endtask
    task ld_ix(input [15:0] v); begin p8(8'hdd); p8(8'h21); p16(v); end endtask
    task ld_iy(input [15:0] v); begin p8(8'hfd); p8(8'h21); p16(v); end endtask
    task ld_a(input [7:0] v); begin p8(8'h3e); p8(v); end endtask
    task st_a(input [15:0] ad); begin p8(8'h32); p16(ad); end endtask
    function [15:0] peek16(input integer ad);
        peek16 = {mem[ad+1], mem[ad]};
    endfunction

    initial begin
        fail = 0;
        for (i = 0; i < 256; i = i + 1) io_rd[i] = 8'hff;

        // ------------------------------------------------------
        // 1. DD-prefixed super-extended base operand fields
        // ------------------------------------------------------
        clear_mem();
        at = 16'h0100;
        p8(8'h31); p16(16'h7000);          // LD SP,7000
        ld_ix(16'h2000); ld_iy(16'h2100); ld_hl(16'h0010);
        ld_a(8'h10); st_a(16'h7004);
        ld_a(8'h20); st_a(16'h2010);
        ld_a(8'h30); st_a(16'h2110);
        ld_a(8'h40); st_a(16'h4100);
        ld_a(8'h50); st_a(16'h2200);
        ld_a(8'h60); st_a(16'h2018);
        // DD INC fields 0,1,2,3,6,7
        p8(8'hdd); p8(8'h04); p16(16'h0004); // INC (SP+4)
        p8(8'hdd); p8(8'h0c);                 // INC (HL+IX)
        p8(8'hdd); p8(8'h14);                 // INC (HL+IY)
        p8(8'hdd); p8(8'h1c);                 // INC (IX+IY)
        p8(8'hdd); p8(8'h34); p8(8'h18);      // INC (IX+18)
        p8(8'hdd); p8(8'h3c); p16(16'h2200);  // INC (2200)
        // DD LD dst,n fields 0,1,2,3,7; IXH/IXL
        p8(8'hdd); p8(8'h06); p16(16'h0004); p8(8'haa);
        p8(8'hdd); p8(8'h0e); p8(8'h77);
        p8(8'hdd); p8(8'h16); p8(8'h88);
        p8(8'hdd); p8(8'h1e); p8(8'h99);
        p8(8'hdd); p8(8'h26); p8(8'h12);      // LD IXH,12
        p8(8'hdd); p8(8'h2e); p8(8'h34);      // LD IXL,34
        p8(8'hdd); p8(8'h22); p16(16'h2310);  // LD (2310),IX
        p8(8'hdd); p8(8'h3e); p16(16'h2300); p8(8'h66);
        // restore IX and test DD LD A,src fields
        ld_ix(16'h2000);
        ld_a(8'h55); st_a(16'h2018);
        p8(8'hdd); p8(8'h78); p16(16'h0004); st_a(16'h2301); // (SP+4)
        p8(8'hdd); p8(8'h79); st_a(16'h2302);                // HL+IX
        p8(8'hdd); p8(8'h7a); st_a(16'h2303);                // HL+IY
        p8(8'hdd); p8(8'h7b); st_a(16'h2304);                // IX+IY
        p8(8'hdd); p8(8'h7c); st_a(16'h2305);                // IXH
        p8(8'hdd); p8(8'h7d); st_a(16'h2306);                // IXL
        p8(8'hdd); p8(8'h7e); p8(8'h18); st_a(16'h2307);     // IX+18
        p8(8'hdd); p8(8'h7f); p16(16'h2200); st_a(16'h2308);// abs
        // DD ALU extended operands
        ld_a(8'h01);
        p8(8'hdd); p8(8'h80); p16(16'h0004); st_a(16'h2309); // + (SP+4)
        ld_a(8'h0f);
        p8(8'hdd); p8(8'hae); p8(8'h18); st_a(16'h230a);     // xor (IX+18)
        // DD word INCW/DECW
        ld_hl(16'h2400);
        ld_a(8'h34); st_a(16'h2400);
        ld_a(8'h12); st_a(16'h2401);
        p8(8'hdd); p8(8'h03);                 // incw (HL)
        p8(8'hdd); p8(8'h0b);                 // decw (HL)
        ld_a(8'hff); st_a(16'h2410);
        ld_a(8'hff); st_a(16'h2411);
        p8(8'hdd); p8(8'h13); p16(16'h2410);  // incw (2410)
        pc_target = at + 4 + 16;
        p8(8'hdd); p8(8'h33); p16(16'h0010);  // incw (PC+10)
        mem[pc_target] = 8'h10; mem[pc_target+1] = 8'h20;
        p8(8'h76);
        do_reset();
        run_halt();
        check("DD field0 SP+d", mem[16'h7004] == 8'haa);
        check("DD field1 HL+IX", mem[16'h2010] == 8'h77);
        check("DD field2 HL+IY", mem[16'h2110] == 8'h88);
        check("DD field3 IX+IY", mem[16'h4100] == 8'h99);
        check("DD field6 IX+d8", mem[16'h2018] == 8'h55);
        check("DD field7 abs", mem[16'h2200] == 8'h51 &&
              mem[16'h2300] == 8'h66);
        check("DD LD IXH/IXL", peek16(16'h2310) == 16'h1234);
        check("DD LD A fields", mem[16'h2301] == 8'haa &&
              mem[16'h2302] == 8'h77 && mem[16'h2303] == 8'h88 &&
              mem[16'h2304] == 8'h99 && mem[16'h2307] == 8'h55 &&
              mem[16'h2308] == 8'h51 &&
              mem[16'h2305] == 8'h20 && mem[16'h2306] == 8'h00);
        check("DD ALU ext operands", mem[16'h2309] == 8'hab &&
              mem[16'h230a] == 8'h5a);
        check("DD word INCW/DECW", peek16(16'h2400) == 16'h1234 &&
              peek16(16'h2410) == 16'h0000 &&
              peek16(pc_target) == 16'h2011);

        // ------------------------------------------------------
        // 2. FD-prefixed super-extended base operand fields
        // ------------------------------------------------------
        clear_mem();
        at = 16'h0100;
        p8(8'h31); p16(16'h7000);
        ld_ix(16'h2000); ld_iy(16'h2100); ld_hl(16'h0010);
        ld_a(8'h11); st_a(16'h2020);
        ld_a(8'h22); st_a(16'h2120);
        ld_a(8'h33); st_a(16'h0030);
        ld_a(8'h44); st_a(16'h2118);
        ld_a(8'h55); st_a(16'h2200);
        p8(8'hfd); p8(8'h0c); p16(16'h0020);  // INC (IX+20)
        p8(8'hfd); p8(8'h14); p16(16'h0020);  // INC (IY+20)
        p8(8'hfd); p8(8'h1c); p16(16'h0020);  // INC (HL+20)
        p8(8'hfd); p8(8'h34); p8(8'h18);      // INC (IY+18)
        p8(8'hfd); p8(8'h3c); p16(16'h2200);  // INC abs
        ld_iy(16'h2000);
        p8(8'hfd); p8(8'h24);                 // INC IYH -> 21
        p8(8'hfd); p8(8'h2c);                 // INC IYL -> 01
        p8(8'hfd); p8(8'h22); p16(16'h2312);  // LD (2312),IY
        ld_iy(16'h2100);
        p8(8'hfd); p8(8'h0e); p16(16'h0020); p8(8'h77); // LD (IX+20),77
        p8(8'hfd); p8(8'h16); p16(16'h0020); p8(8'h88); // LD (IY+20),88
        p8(8'hfd); p8(8'h1e); p16(16'h0020); p8(8'h99); // LD (HL+20),99
        p8(8'hfd); p8(8'h2e); p8(8'h34);      // LD IYL,34
        p8(8'hfd); p8(8'h3e); p16(16'h2300); p8(8'h66);
        ld_ix(16'h2000); ld_iy(16'h2100); ld_hl(16'h0010);
        p8(8'hfd); p8(8'h79); p16(16'h0020); st_a(16'h2301);
        p8(8'hfd); p8(8'h7a); p16(16'h0020); st_a(16'h2302);
        p8(8'hfd); p8(8'h7b); p16(16'h0020); st_a(16'h2303);
        p8(8'hfd); p8(8'h7c); st_a(16'h2304);
        p8(8'hfd); p8(8'h7d); st_a(16'h2305);
        p8(8'hfd); p8(8'h7e); p8(8'h18); st_a(16'h2306);
        p8(8'hfd); p8(8'h7f); p16(16'h2200); st_a(16'h2307);
        // FD field0 PC-relative load/inc
        ld_a(8'h00);
        pc_target = 16'h2600;
        p8(8'hfd); p8(8'h78); p16(pc_target - (at + 2)); st_a(16'h2308);
        mem[pc_target] = 8'h5a;
        // FD ALU field1 (IX+d16)
        ld_a(8'h01);
        p8(8'hfd); p8(8'h81); p16(16'h0020); st_a(16'h2309);
        // FD word inc/dec IX+d / IY+d and no-op FD33/3B
        ld_a(8'hff); st_a(16'h2010);
        ld_a(8'h00); st_a(16'h2011);
        p8(8'hfd); p8(8'h03); p16(16'h0010);  // incw (IX+10)
        p8(8'hfd); p8(8'h0b); p16(16'h0010);  // decw (IX+10)
        ld_a(8'h34); st_a(16'h2110);
        ld_a(8'h12); st_a(16'h2111);
        p8(8'hfd); p8(8'h13); p16(16'h0010);  // incw (IY+10)
        p8(8'hfd); p8(8'h1b); p16(16'h0010);  // decw (IY+10)
        p8(8'hfd); p8(8'h33);                 // nop, no operands
        ld_a(8'h5a); st_a(16'h230a);
        p8(8'hfd); p8(8'h3b);                 // nop, no operands
        ld_a(8'h6b); st_a(16'h230b);
        p8(8'h76);
        do_reset();
        run_halt();
        check("FD field1 IX+d16", mem[16'h2020] == 8'h77);
        check("FD field2 IY+d16", mem[16'h2120] == 8'h88);
        check("FD field3 HL+d16", mem[16'h0030] == 8'h99);
        check("FD field6 IY+d8", mem[16'h2118] == 8'h45);
        check("FD field7 abs", mem[16'h2200] == 8'h56 &&
              mem[16'h2300] == 8'h66);
        check("FD IYH/IYL fields", peek16(16'h2312) == 16'h2101 &&
              mem[16'h2304] == 8'h21 && mem[16'h2305] == 8'h00);
        check("FD LD A fields", mem[16'h2301] == 8'h77 &&
              mem[16'h2302] == 8'h88 && mem[16'h2303] == 8'h99 &&
              mem[16'h2306] == 8'h45 && mem[16'h2307] == 8'h56);
        check("FD field0 PC+d16", mem[16'h2308] == 8'h5a);
        check("FD ALU IX+d16", mem[16'h2309] == 8'h78);
        check("FD word inc/dec", peek16(16'h2010) == 16'h00ff &&
              peek16(16'h2110) == 16'h1234);
        check("FD33/FD3B no-op", mem[16'h230a] == 8'h5a &&
              mem[16'h230b] == 8'h6b);

        // ------------------------------------------------------
        // 3. indexed CB writes result back to register field z
        // ------------------------------------------------------
        clear_mem();
        at = 16'h0100;
        p8(8'h31); p16(16'h7000);
        ld_ix(16'h2000);
        ld_a(8'h81); st_a(16'h2010);
        p8(8'h06); p8(8'h81);                 // LD B,81
        p8(8'hdd); p8(8'hcb); p8(8'h10); p8(8'h00); // RLC (IX+10),B
        p8(8'h78); st_a(16'h2390);            // store B
        ld_a(8'h55); st_a(16'h2020);
        p8(8'hdd); p8(8'hcb); p8(8'h20); p8(8'h06); // RLC (IX+20) only
        p8(8'h76);
        do_reset(); run_halt();
        check("indexed CB register writeback", mem[16'h2390] == 8'h03 &&
              mem[16'h2010] == 8'h03);
        check("indexed CB z=6 memory only", mem[16'h2020] == 8'haa);

        $display("fail=%0d cycles=%0d", fail, cycles);
        $finish;
    end
endmodule
