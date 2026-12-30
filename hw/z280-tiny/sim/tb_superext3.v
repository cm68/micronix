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
    reg [7:0] io_last;
    integer i, at, fail, cycles;
    integer target;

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
        if (!iorq_n && !wr_n)
            io_last <= do_;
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
            while (halt_n && cycles < 15000) begin
                @(posedge clk);
                cycles = cycles + 1;
            end
            if (halt_n) $display("TIMEOUT pc=%04x", dut.u_front.pc);
        end
    endtask
    task p8(input [7:0] v); begin mem[at] = v; at = at + 1; end endtask
    task p16(input [15:0] v);
        begin mem[at] = v[7:0]; mem[at+1] = v[15:8]; at = at + 2; end
    endtask
    task ld_hl(input [15:0] v); begin p8(8'h21); p16(v); end endtask
    task ld_ix(input [15:0] v); begin p8(8'hdd); p8(8'h21); p16(v); end endtask
    task ld_iy(input [15:0] v); begin p8(8'hfd); p8(8'h21); p16(v); end endtask
    task ld_bc(input [15:0] v); begin p8(8'h01); p16(v); end endtask
    task ld_de(input [15:0] v); begin p8(8'h11); p16(v); end endtask
    task ld_a(input [7:0] v); begin p8(8'h3e); p8(v); end endtask
    task ld_c(input [7:0] v); begin p8(8'h0e); p8(v); end endtask
    task st_a(input [15:0] ad); begin p8(8'h32); p16(ad); end endtask
    task st_hl(input [15:0] ad); begin p8(8'h22); p16(ad); end endtask
    function [15:0] peek16(input integer ad);
        peek16 = {mem[ad+1], mem[ad]};
    endfunction

    initial begin
        fail = 0;
        io_last = 0;
        for (i = 0; i < 256; i = i + 1) io_rd[i] = 8'hff;

        // ------------------------------------------------------
        // 1. prefixed ED word loads, EX A, LDUD/LDUP, IN/OUT
        // ------------------------------------------------------
        clear_mem();
        io_rd[8'h12] = 8'h80;
        at = 16'h0100;
        p8(8'h31); p16(16'h7000);
        ld_ix(16'h2000); ld_iy(16'h2100);
        ld_a(8'h34); st_a(16'h2030);
        ld_a(8'h12); st_a(16'h2031);
        ld_a(8'h78); st_a(16'h2130);
        ld_a(8'h56); st_a(16'h2131);
        // DD ED 16 30: LD DE,(IX+30)
        p8(8'hdd); p8(8'hed); p8(8'h16); p8(8'h30);
        p8(8'hed); p8(8'h53); p16(16'h2300);
        // DD ED 0E 30: LD (IX+30),BC
        ld_bc(16'habcd);
        p8(8'hdd); p8(8'hed); p8(8'h0e); p8(8'h30);
        // FD ED 26 30: LD HL,(IY+30)
        p8(8'hfd); p8(8'hed); p8(8'h26); p8(8'h30);
        st_hl(16'h2302);
        // FD ED 1E 30: LD (IY+30),DE
        ld_de(16'h1357);
        p8(8'hfd); p8(8'hed); p8(8'h1e); p8(8'h30);
        // prefixed EX A,IXH / IYL / (IX+d8)
        ld_ix(16'h1234);
        ld_a(8'haa);
        p8(8'hdd); p8(8'hed); p8(8'h27);      // EX A,IXH
        p8(8'hdd); p8(8'h22); p16(16'h2304);
        st_a(16'h2306);
        ld_iy(16'h2100);
        ld_a(8'hbb);
        p8(8'hfd); p8(8'hed); p8(8'h2f);      // EX A,IYL
        p8(8'hfd); p8(8'h22); p16(16'h2308);
        st_a(16'h230a);
        ld_ix(16'h2000);
        ld_a(8'h77); st_a(16'h2018);
        ld_a(8'hcc);
        p8(8'hdd); p8(8'hed); p8(8'h37); p8(8'h18); // EX A,(IX+18)
        st_a(16'h230c);
        // prefixed LDUD/LDUP indexed
        ld_ix(16'h2000);
        ld_a(8'h5a); st_a(16'h2020);
        ld_a(8'h00);
        p8(8'hdd); p8(8'hed); p8(8'h86); p8(8'h20); // LDUD A,(IX+20)
        st_a(16'h230e);
        ld_iy(16'h2100);
        ld_a(8'h6b);
        p8(8'hfd); p8(8'hed); p8(8'h9e); p8(8'h20); // LDUP (IY+20),A
        // prefixed ED IN/OUT operand forms
        ld_bc(16'h3412);
        p8(8'h37);                           // SCF
        p8(8'hdd); p8(8'hed); p8(8'h70); p8(8'h20); // IN (IX+20),(C)
        p8(8'hf5); p8(8'hc1); p8(8'h79); st_a(16'h2310);
        ld_hl(16'h0010); ld_ix(16'h2000);
        ld_a(8'h42); st_a(16'h2010);
        ld_bc(16'h3412);
        p8(8'hdd); p8(8'hed); p8(8'h49);     // OUT (C),(HL+IX)
        p8(8'h76);
        do_reset();
        run_halt();
        check("DD ED LD rr,(IX+d)", peek16(16'h2300) == 16'h1234);
        check("DD ED LD (IX+d),rr", peek16(16'h2030) == 16'habcd);
        check("FD ED LD rr,(IY+d)", peek16(16'h2302) == 16'h5678);
        check("FD ED LD (IY+d),rr", peek16(16'h2130) == 16'h1357);
        check("DD ED EX A,IXH", peek16(16'h2304) == 16'haa34 &&
              mem[16'h2306] == 8'h12);
        check("FD ED EX A,IYL", peek16(16'h2308) == 16'h21bb &&
              mem[16'h230a] == 8'h00);
        check("DD ED EX A,(IX+d)", mem[16'h230c] == 8'h77 &&
              mem[16'h2018] == 8'hcc);
        check("DD/FD ED LDUD/LDUP indexed", mem[16'h230e] == 8'h5a &&
              mem[16'h2120] == 8'h6b);
        check("DD ED IN (IX+d),(C)", mem[16'h2020] == 8'h80 &&
              mem[16'h2310] == 8'h81);
        check("DD ED OUT (C),(HL+IX)", io_last == 8'h42);

        // ------------------------------------------------------
        // 2. prefixed ED byte multiply/divide
        // ------------------------------------------------------
        clear_mem();
        at = 16'h0100;
        p8(8'h31); p16(16'h7000);
        ld_ix(16'h0400); ld_a(8'hfd);        // -3 * 4
        p8(8'hdd); p8(8'hed); p8(8'he0);     // MULT A,IXH signed
        st_hl(16'h2320);
        ld_iy(16'h0002); ld_a(8'h02);
        p8(8'hfd); p8(8'hed); p8(8'he9);     // MULTU A,IYL
        st_hl(16'h2322);
        ld_hl(16'hfff4); ld_ix(16'h0400);
        p8(8'hdd); p8(8'hed); p8(8'he4);     // DIV HL,IXH signed
        st_a(16'h2324);
        ld_a(8'h00); p8(8'h7d); st_a(16'h2325); // L remainder
        ld_hl(16'h0064); ld_iy(16'h0007);
        p8(8'hfd); p8(8'hed); p8(8'hed);     // DIVU HL,IYL
        st_a(16'h2326);
        ld_a(8'h00); p8(8'h7d); st_a(16'h2327);
        p8(8'h76);
        do_reset();
        run_halt();
        check("prefixed ED MULT signed", peek16(16'h2320) == 16'hfff4);
        check("prefixed ED MULTU", peek16(16'h2322) == 16'h0004);
        check("prefixed ED DIV signed", mem[16'h2324] == 8'hfd &&
              mem[16'h2325] == 8'h00);
        check("prefixed ED DIVU", mem[16'h2326] == 8'h0e &&
              mem[16'h2327] == 8'h02);

        // ------------------------------------------------------
        // 3. prefixed ED word ops (ADDW/SUBW/CPW/MULTW/DIVW)
        // ------------------------------------------------------
        clear_mem();
        at = 16'h0100;
        p8(8'h31); p16(16'h7000);
        // DD ED C6: ADDW HL,(HL)
        ld_hl(16'h2400);
        ld_a(8'h34); st_a(16'h2400);
        ld_a(8'h12); st_a(16'h2401);
        p8(8'hdd); p8(8'hed); p8(8'hc6);
        st_hl(16'h2330);
        // DD ED D6: ADDW HL,(addr16)
        ld_hl(16'h1000);
        ld_a(8'h00); st_a(16'h2500);
        ld_a(8'h01); st_a(16'h2501);
        p8(8'hdd); p8(8'hed); p8(8'hd6); p16(16'h2500);
        st_hl(16'h2332);
        // DD ED E6: ADDW HL,IX
        ld_hl(16'h1000); ld_ix(16'h0234);
        p8(8'hdd); p8(8'hed); p8(8'he6);
        st_hl(16'h2334);
        // DD ED F6: ADDW HL,(PC+d)
        ld_hl(16'h0100);
        ld_a(8'h00); st_a(16'h2700);
        ld_a(8'h10); st_a(16'h2701);
        target = 16'h2700;
        p8(8'hdd); p8(8'hed); p8(8'hf6); p16(target - (at + 2));
        st_hl(16'h2336);
        // FD ED C6: ADDW HL,(IX+d16)
        ld_hl(16'h1000); ld_ix(16'h2000);
        ld_a(8'h00); st_a(16'h2700);
        ld_a(8'h02); st_a(16'h2701);
        p8(8'hfd); p8(8'hed); p8(8'hc6); p16(16'h0700); // 2000+700=2700
        st_hl(16'h2338);
        // FD ED D6: ADDW HL,(IY+d16)
        ld_hl(16'h1000); ld_iy(16'h2100);
        ld_a(8'h00); st_a(16'h2600);
        ld_a(8'h01); st_a(16'h2601);
        p8(8'hfd); p8(8'hed); p8(8'hd6); p16(16'h0500); // 2100+500=2600
        st_hl(16'h233a);
        // FD ED E6: ADDW HL,IY
        ld_hl(16'h1000); ld_iy(16'h0234);
        p8(8'hfd); p8(8'hed); p8(8'he6);
        st_hl(16'h233c);
        // FD ED F6: ADDW HL,imm16
        ld_hl(16'h1000);
        p8(8'hfd); p8(8'hed); p8(8'hf6); p16(16'h1234);
        st_hl(16'h233e);
        // DD ED CE: SUBW HL,(HL)
        ld_hl(16'h2410);
        ld_a(8'h00); st_a(16'h2410);
        ld_a(8'h01); st_a(16'h2411);
        p8(8'hdd); p8(8'hed); p8(8'hce);
        st_hl(16'h2340);
        // FD ED C7: CPW HL,(IX+d16) equal
        ld_hl(16'h1234); ld_ix(16'h2000);
        ld_a(8'h34); st_a(16'h2420);
        ld_a(8'h12); st_a(16'h2421);
        p8(8'hfd); p8(8'hed); p8(8'hc7); p16(16'h0420); // 2000+420=2420
        p8(8'hf5); p8(8'hc1); p8(8'h79); st_a(16'h2342);
        // DD ED E2: MULTW signed HL,IX
        ld_hl(16'h0003); ld_ix(16'h0004);
        p8(8'hdd); p8(8'hed); p8(8'he2);
        st_hl(16'h2344);
        p8(8'heb); st_hl(16'h2346);
        // FD ED F3: MULTW unsigned HL,imm16
        ld_hl(16'h0003);
        p8(8'hfd); p8(8'hed); p8(8'hf3); p16(16'h0004);
        st_hl(16'h2348);
        p8(8'heb); st_hl(16'h234a);
        // FD ED CA d16: DIVW signed DEHL / (IX+d16)
        ld_de(16'h0000); ld_hl(16'h0064);
        ld_ix(16'h2000);
        ld_a(8'h07); st_a(16'h2440);
        ld_a(8'h00); st_a(16'h2441);
        p8(8'hfd); p8(8'hed); p8(8'hca); p16(16'h0440); // 2000+440=2440
        st_hl(16'h234c);
        p8(8'heb); st_hl(16'h234e);
        p8(8'h76);
        do_reset();
        run_halt();
        check("prefixed ADDW modes",
              peek16(16'h2330) == 16'h3634 &&
              peek16(16'h2332) == 16'h1100 &&
              peek16(16'h2334) == 16'h1234 &&
              peek16(16'h2336) == 16'h1100 &&
              peek16(16'h2338) == 16'h1200 &&
              peek16(16'h233a) == 16'h1100 &&
              peek16(16'h233c) == 16'h1234 &&
              peek16(16'h233e) == 16'h2234);
        check("prefixed SUBW/CPW",
              peek16(16'h2340) == 16'h2310 &&
              (mem[16'h2342] & 8'h40) != 0);
        check("prefixed MULTW signed",
              peek16(16'h2344) == 16'h000c &&
              peek16(16'h2346) == 16'h0000);
        check("prefixed MULTW unsigned",
              peek16(16'h2348) == 16'h000c &&
              peek16(16'h234a) == 16'h0000);
        check("prefixed DIVW signed",
              peek16(16'h234c) == 16'h000e &&
              peek16(16'h234e) == 16'h0002);

        $display("fail=%0d cycles=%0d", fail, cycles);
        $finish;
    end
endmodule
