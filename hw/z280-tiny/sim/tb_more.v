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
    integer i, at, fail, cycles, steppc;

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
            reset_n = 0; repeat (4) @(posedge clk); reset_n = 1;
        end
    endtask

    task run_halt;
        begin
            cycles = 0;
            while (halt_n && cycles < 8000) begin
                @(posedge clk); cycles = cycles + 1;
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
    task ld_bc(input [15:0] v);
        begin p8(8'h01); p16(v); end
    endtask
    task ld_de(input [15:0] v);
        begin p8(8'h11); p16(v); end
    endtask
    task ld_c(input [7:0] v);
        begin p8(8'h0e); p8(v); end
    endtask
    task ldctl_wr(input [7:0] cr);
        begin ld_c(cr); p8(8'hed); p8(8'h6e); end
    endtask
    task out_ptr(input [7:0] v);
        begin p8(8'h3e); p8(v); p8(8'hd3); p8(8'hf1); end
    endtask
    task outw(input [7:0] port, input [15:0] v);
        begin ld_hl(v); ld_c(port); p8(8'hed); p8(8'hbf); end
    endtask
    task setup_iop_itv(input [15:0] itv);
        begin
            ld_hl(16'h00ff); ldctl_wr(8'h08);
            ld_hl(itv); ldctl_wr(8'h06);
        end
    endtask

    initial begin
        fail = 0;

        // ------------------------------------------------------
        // 1. ADD/ADC/SBC 16-bit and EX (SP),HL
        // ------------------------------------------------------
        clear_mem();
        at = 16'h0100;
        p8(8'h31); p16(16'h7000);          // LD SP,7000
        ld_hl(16'h1234); ld_bc(16'h0fff);
        p8(8'h09);                         // ADD HL,BC -> 2233
        p8(8'h22); p16(16'h2000);          // LD (2000),HL
        p8(8'h3f);                         // CCF? clear C via SCF? use XOR A not flags
        p8(8'h37);                         // SCF -> carry in = 1
        ld_hl(16'h7fff); ld_de(16'h0001);
        p8(8'hed); p8(8'h5a);              // ADC HL,DE -> 8001, F=94
        p8(8'h22); p16(16'h2002);
        p8(8'hf5); p8(8'hc1);              // PUSH AF ; POP BC (save F in C)
        p8(8'h79); p8(8'h32); p16(16'h2008); // LD A,C ; LD (2008),A
        ld_hl(16'h8001);
        ld_bc(16'h0001);
        p8(8'h37);                         // SCF -> carry in = 1
        p8(8'hed); p8(8'h42);              // SBC HL,BC: 8001-1-1 -> 7fff
        p8(8'h22); p16(16'h2004);
        // EX (SP),HL: push HL=1234, HL=ABCD, EX(SP),HL
        ld_hl(16'h1234);
        p8(8'he5);                         // PUSH HL
        ld_hl(16'habcd);
        p8(8'he3);                         // EX (SP),HL
        p8(8'h22); p16(16'h2006);          // HL now 1234
        p8(8'h76);                         // HALT
        do_reset();
        run_halt();
        check("ADD HL,BC", {mem[16'h2001], mem[16'h2000]} == 16'h2233);
        check("ADC HL,DE result/flags",
              {mem[16'h2003], mem[16'h2002]} == 16'h8001 &&
              mem[16'h2008] == 8'h94);
        check("SBC HL,BC", {mem[16'h2005], mem[16'h2004]} == 16'h7fff);
        check("EX (SP),HL HL", {mem[16'h2007], mem[16'h2006]} == 16'h1234);
        check("EX (SP),HL stack", {mem[16'h6fff], mem[16'h6ffe]} == 16'habcd);
        check("EX (SP),HL SP", {dut.u_exec.rf[21], dut.u_exec.rf[20]} == 16'h6ffe);

        // ------------------------------------------------------
        // 2. LDIR / CPIR
        // ------------------------------------------------------
        clear_mem();
        mem[16'h2000] = 8'h11; mem[16'h2001] = 8'h22;
        mem[16'h2002] = 8'h33; mem[16'h2003] = 8'h44;
        at = 16'h0100;
        p8(8'h31); p16(16'h7000);
        ld_hl(16'h2000); ld_de(16'h2100); ld_bc(16'h0004);
        p8(8'hed); p8(8'hb0);              // LDIR
        p8(8'h78); p8(8'h32); p16(16'h200f); // LD A,B ; LD (200f),A
        p8(8'h79); p8(8'h32); p16(16'h2010); // LD A,C ; LD (2010),A
        // CPIR: find 0x33 in 4 bytes at 2200
        mem[16'h2200] = 8'h10; mem[16'h2201] = 8'h20;
        mem[16'h2202] = 8'h30; mem[16'h2203] = 8'h40;
        ld_hl(16'h2200); ld_bc(16'h0004);
        p8(8'h3e); p8(8'h30);
        p8(8'hed); p8(8'hb1);              // CPIR
        p8(8'h76);
        do_reset();
        run_halt();
        check("LDIR copy/BC=0", mem[16'h2100] == 8'h11 &&
              mem[16'h2101] == 8'h22 && mem[16'h2102] == 8'h33 &&
              mem[16'h2103] == 8'h44 && mem[16'h200f] == 8'h00 &&
              mem[16'h2010] == 8'h00);
        check("CPIR found", {dut.u_exec.rf[5], dut.u_exec.rf[4]} == 16'h2203 &&
              dut.u_exec.rf[0] == 8'h01 && dut.u_exec.rf[1] == 8'h00 &&
              dut.u_exec.f_reg[6] == 1'b1);

        // ------------------------------------------------------
        // 3. OTIRW to MMU descriptors (word, repeat, HL+=2)
        // ------------------------------------------------------
        clear_mem();
        at = 16'h0100;
        p8(8'h31); p16(16'h7000);
        setup_iop_itv(16'h0000);
        out_ptr(8'h10);                    // sys PDR0 pointer
        mem[16'h2100] = 8'h0a; mem[16'h2101] = 8'h00;
        mem[16'h2102] = 8'h1a; mem[16'h2103] = 8'h00;
        mem[16'h2104] = 8'h2a; mem[16'h2105] = 8'h00;
        mem[16'h2106] = 8'h3a; mem[16'h2107] = 8'h00;
        ld_hl(16'h2100);
        ld_bc(16'h04f4);                   // B=4 words, C=F4
        p8(8'hed); p8(8'h93);              // OTIRW
        p8(8'h76);
        do_reset();
        run_halt();
        check("OTIRW advances HL by 2 per word",
              {dut.u_exec.rf[5], dut.u_exec.rf[4]} == 16'h2108);
        check("OTIRW decrements B", dut.u_exec.rf[1] == 8'h00);
        check("OTIRW writes descriptors",
              dut.u_exec.pdr_valid[16] && dut.u_exec.pdr_valid[17] &&
              dut.u_exec.pdr_valid[18] && dut.u_exec.pdr_valid[19] &&
              dut.u_exec.pdr[16][15:4] == 12'h000 &&
              dut.u_exec.pdr[17][15:4] == 12'h001 &&
              dut.u_exec.pdr[18][15:4] == 12'h002 &&
              dut.u_exec.pdr[19][15:4] == 12'h003);

        // ------------------------------------------------------
        // 4. LDUD / LDUP use user data/program descriptors in system mode
        // ------------------------------------------------------
        clear_mem();
        at = 16'h0100;
        p8(8'h31); p16(16'h7000);
        setup_iop_itv(16'h0000);
        out_ptr(8'h00);
        // user data descriptors 0..7 -> phys 0x4000 (PFN 2)
        // user program descriptors 8..15 -> phys 0x2000 (PFN 1)
        for (i = 0; i < 8; i = i + 1) outw(8'hf4, 16'h004a);
        out_ptr(8'h08);
        for (i = 0; i < 8; i = i + 1) outw(8'hf4, 16'h002a);
        outw(8'hf0, 16'hc000);             // UTE + UPD
        mem[16'h5000] = 8'h5a;             // user data at virtual 1000
        mem[16'h3000] = 8'ha5;             // user program at virtual 1000
        ld_hl(16'h1000);
        p8(8'hed); p8(8'h86);              // LDUD A,(HL) -> 5a
        p8(8'h32); p16(16'h2000);          // store in system identity? STE off -> phys 2000
        p8(8'hed); p8(8'h96);              // LDUP A,(HL) -> a5
        p8(8'h32); p16(16'h2001);
        p8(8'h76);
        do_reset();
        run_halt();
        check("LDUD reads user data page", mem[16'h2000] == 8'h5a);
        check("LDUP reads user program page", mem[16'h2001] == 8'ha5);

        // ------------------------------------------------------
        // 5. Z280 NEG HL / EXTS / ADD HL,A / ADDW / SUBW / CPW
        // ------------------------------------------------------
        clear_mem();
        at = 16'h0100;
        p8(8'h31); p16(16'h7000);
        ld_hl(16'h8000);
        p8(8'hed); p8(8'h4c);              // NEG HL -> 8000, S/PV/C/N
        p8(8'h22); p16(16'h2000);
        p8(8'hf5); p8(8'hc1);              // save flags via PUSH AF/POP BC
        p8(8'h79); p8(8'h32); p16(16'h200e); // LD A,C; LD (200e),A
        p8(8'h3e); p8(8'h80);
        p8(8'hed); p8(8'h64);              // EXTS A -> HL=ffff
        p8(8'h22); p16(16'h2002);
        ld_hl(16'h7fff);
        p8(8'hed); p8(8'h6c);              // EXTS HL -> DE=0000
        // store DE via EX DE,HL then LD (nn),HL then swap back not needed
        p8(8'heb); p8(8'h22); p16(16'h2004); // EX DE,HL; LD (2004),HL => DE value
        ld_hl(16'h1000);
        p8(8'h3e); p8(8'hfe);              // A=-2
        p8(8'hed); p8(8'h6d);              // ADD HL,A -> 0ffe
        p8(8'h22); p16(16'h2006);
        ld_hl(16'h1234); ld_bc(16'h0fff);
        p8(8'hed); p8(8'hc6);              // ADDW HL,BC -> 2233
        p8(8'h22); p16(16'h2008);
        ld_de(16'h0002);
        p8(8'hed); p8(8'hde);              // SUBW HL,DE -> 2231
        p8(8'h22); p16(16'h200a);
        ld_bc(16'h2231);
        p8(8'hed); p8(8'hc7);              // CPW HL,BC -> equal, Z=1
        p8(8'hf5); p8(8'hc1); p8(8'h79); p8(8'h32); p16(16'h200c);
        p8(8'h76);
        do_reset();
        run_halt();
        check("NEG HL result/flags",
              {mem[16'h2001], mem[16'h2000]} == 16'h8000 &&
              mem[16'h200e] == 8'h87);
        check("EXTS A -> HL", {mem[16'h2003], mem[16'h2002]} == 16'hffff);
        check("EXTS HL -> DE", {mem[16'h2005], mem[16'h2004]} == 16'h0000);
        check("ADD HL,A signed", {mem[16'h2007], mem[16'h2006]} == 16'h0ffe);
        check("ADDW HL,BC", {mem[16'h2009], mem[16'h2008]} == 16'h2233);
        check("SUBW HL,DE", {mem[16'h200b], mem[16'h200a]} == 16'h2231);
        check("CPW equal Z=1", mem[16'h200c][6] == 1'b1 &&
              {dut.u_exec.rf[5],dut.u_exec.rf[4]} == 16'h2231);

        // ------------------------------------------------------
        // 6. byte multiply/divide and divide-by-zero trap
        // ------------------------------------------------------
        clear_mem();
        at = 16'h0100;
        p8(8'h31); p16(16'h7000);
        p8(8'h3e); p8(8'h07);              // LD A,7
        p8(8'h06); p8(8'h09);              // LD B,9
        p8(8'hed); p8(8'hc0);              // MULT A,B -> HL=003f
        p8(8'h22); p16(16'h2000);
        p8(8'h3e); p8(8'hfd); p8(8'h06); p8(8'h04);
        p8(8'hed); p8(8'hc0);              // MULT A,B: -3*4 = -12 = fff4
        p8(8'h22); p16(16'h2002);
        ld_hl(16'h0064);
        p8(8'h06); p8(8'h07);
        p8(8'hed); p8(8'hc5);              // DIVU B: 100/7 -> A=0e,L=02
        p8(8'h32); p16(16'h2004);          // A
        p8(8'h7d); p8(8'h32); p16(16'h2005); // L
        ld_hl(16'hff9c);                   // -100
        p8(8'h06); p8(8'h07);
        p8(8'hed); p8(8'hc4);              // DIV B: -100/7 -> A=f2,L=fe
        p8(8'h32); p16(16'h2006);
        p8(8'h7d); p8(8'h32); p16(16'h2007);
        mem[16'h2100] = 8'h05;
        ld_hl(16'h2100); p8(8'h3e); p8(8'h07);
        p8(8'hed); p8(8'hf0);              // MULT A,(HL) -> 0035
        p8(8'h22); p16(16'h2008);
        p8(8'h76);
        do_reset();
        run_halt();
        check("MULT signed positive", {mem[16'h2001], mem[16'h2000]} == 16'h003f);
        check("MULT signed negative", {mem[16'h2003], mem[16'h2002]} == 16'hfff4);
        check("DIVU byte", mem[16'h2004] == 8'h0e && mem[16'h2005] == 8'h02);
        check("DIV signed byte", mem[16'h2006] == 8'hf2 && mem[16'h2007] == 8'hfe);
        check("MULT memory operand", {mem[16'h2009], mem[16'h2008]} == 16'h0023);

        // divide by zero trap
        clear_mem();
        mem[16'h0044] = 8'h00; mem[16'h0045] = 8'h00;
        mem[16'h0046] = 8'h00; mem[16'h0047] = 8'h04;
        at = 16'h0100;
        p8(8'h31); p16(16'h7000);
        setup_iop_itv(16'h0000);
        ld_hl(16'h0064);
        p8(8'h06); p8(8'h00);
        steppc = at;
        p8(8'hed); p8(8'hc5);              // DIVU B by zero
        mem[16'h0400] = 8'h76;
        do_reset();
        run_halt();
        check("divide-by-zero trap", !halt_n && dut.u_front.pc == 16'h0401);
        check("divide trap saved pc", {mem[16'h6fff], mem[16'h6ffe]} == steppc[15:0]);
        check("divide trap saved MSR", {mem[16'h6ffd], mem[16'h6ffc]} == 16'h0000);
        check("divide trap flags Z/PV", dut.u_exec.f_reg[6] == 1'b1 &&
              dut.u_exec.f_reg[2] == 1'b1);

        // ------------------------------------------------------
        // 7. word multiply/divide
        // ------------------------------------------------------
        clear_mem();
        at = 16'h0100;
        p8(8'h31); p16(16'h7000);
        ld_hl(16'h1234); ld_de(16'h0010);
        p8(8'hed); p8(8'hd2);              // MULTW HL,DE signed -> 0001:2340
        p8(8'h22); p16(16'h2000);          // store HL=2340
        p8(8'heb); p8(8'h22); p16(16'h2002); // EX DE,HL; store DE=0001
        ld_hl(16'hfff6); ld_de(16'h0003);
        p8(8'hed); p8(8'hd2);              // MULTW -10*3 = ffff:ffe2
        p8(8'h22); p16(16'h2004);
        p8(8'heb); p8(8'h22); p16(16'h2006);
        ld_hl(16'hffff); ld_de(16'hffff);
        p8(8'hed); p8(8'hd3);              // MULTUW ffff*ffff = fffe:0001
        p8(8'h22); p16(16'h2008);
        p8(8'heb); p8(8'h22); p16(16'h200a);
        ld_de(16'h0000); ld_hl(16'h0064); ld_bc(16'h0007);
        p8(8'hed); p8(8'hcb);              // DIVUW BC: 100/7 -> q=000e,r=0002
        p8(8'h22); p16(16'h200c);          // HL q
        p8(8'heb); p8(8'h22); p16(16'h200e); // DE r
        ld_de(16'hffff); ld_hl(16'hff9c); ld_bc(16'h0007);
        p8(8'hed); p8(8'hca);              // DIVW BC: -100/7 -> q=fff2,r=fffe
        p8(8'h22); p16(16'h2010);
        p8(8'heb); p8(8'h22); p16(16'h2012);
        p8(8'h76);
        do_reset();
        run_halt();
        check("MULTW signed positive",
              {mem[16'h2003], mem[16'h2002]} == 16'h0001 &&
              {mem[16'h2001], mem[16'h2000]} == 16'h2340);
        check("MULTW signed negative",
              {mem[16'h2007], mem[16'h2006]} == 16'hffff &&
              {mem[16'h2005], mem[16'h2004]} == 16'hffe2);
        check("MULTUW ffff^2",
              {mem[16'h200b], mem[16'h200a]} == 16'hfffe &&
              {mem[16'h2009], mem[16'h2008]} == 16'h0001);
        check("DIVUW 100/7",
              {mem[16'h200d], mem[16'h200c]} == 16'h000e &&
              {mem[16'h200f], mem[16'h200e]} == 16'h0002);
        check("DIVW signed -100/7",
              {mem[16'h2011], mem[16'h2010]} == 16'hfff2 &&
              {mem[16'h2013], mem[16'h2012]} == 16'hfffe);

        $display("fail=%0d", fail);
        $finish;
    end
endmodule
