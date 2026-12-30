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
    integer target, target2;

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
    task ld_bc(input [15:0] v); begin p8(8'h01); p16(v); end endtask
    task ld_de(input [15:0] v); begin p8(8'h11); p16(v); end endtask
    task ld_a(input [7:0] v); begin p8(8'h3e); p8(v); end endtask
    task st_a(input [15:0] ad); begin p8(8'h32); p16(ad); end endtask
    task st_hl(input [15:0] ad); begin p8(8'h22); p16(ad); end endtask
    function [15:0] peek16(input integer ad);
        peek16 = {mem[ad+1], mem[ad]};
    endfunction

    initial begin
        fail = 0;

        // ------------------------------------------------------
        // 1. prefixed stack/exchange instructions
        // ------------------------------------------------------
        clear_mem();
        at = 16'h0100;
        p8(8'h31); p16(16'h7000);
        ld_hl(16'h2000);
        ld_a(8'h34); st_a(16'h2000);
        ld_a(8'h12); st_a(16'h2001);
        p8(8'hdd); p8(8'hc5);                 // PUSH (HL)
        ld_a(8'h00); st_a(16'h2000); st_a(16'h2001);
        p8(8'hdd); p8(8'hc1);                 // POP (HL)
        ld_hl(16'h2002);
        ld_a(8'h78); st_a(16'h2002);
        ld_a(8'h56); st_a(16'h2003);
        p8(8'hfd); p8(8'hc5);                 // FD PUSH (HL)
        ld_a(8'h00); st_a(16'h2002); st_a(16'h2003);
        p8(8'hfd); p8(8'hc1);                 // FD POP (HL)
        ld_ix(16'h1234);
        p8(8'hdd); p8(8'he5);                 // PUSH IX
        ld_ix(16'h0000);
        p8(8'hdd); p8(8'he1);                 // POP IX
        p8(8'hdd); p8(8'h22); p16(16'h2010);
        ld_iy(16'h5678);
        p8(8'hfd); p8(8'he5);
        ld_iy(16'h0000);
        p8(8'hfd); p8(8'he1);
        p8(8'hfd); p8(8'h22); p16(16'h2012);
        // DD D1 / D5
        ld_bc(16'habcd);
        p8(8'hc5);
        p8(8'hdd); p8(8'hd1); p16(16'h2400);
        ld_a(8'h34); st_a(16'h2410);
        ld_a(8'h12); st_a(16'h2411);
        p8(8'hdd); p8(8'hd5); p16(16'h2410);
        p8(8'hc1);                           // POP BC
        p8(8'hed); p8(8'h43); p16(16'h2014);
        // DD F1: PC-relative target
        ld_bc(16'h5678);
        p8(8'hc5);
        target = 16'h2600;
        p8(8'hdd); p8(8'hf1); p16(target - (at + 2));
        // DD F5: PC-relative source
        ld_a(8'h9a); st_a(16'h2610);
        ld_a(8'hbc); st_a(16'h2611);
        target = 16'h2610;
        p8(8'hdd); p8(8'hf5); p16(target - (at + 2));
        p8(8'hc1); p8(8'hed); p8(8'h43); p16(16'h2018);
        // FD D1 / D5 / F1 / F5
        ld_bc(16'h1111); p8(8'hc5);
        p8(8'hfd); p8(8'hd1);                 // pop DE
        p8(8'hed); p8(8'h53); p16(16'h2020);
        ld_de(16'h2222); p8(8'hfd); p8(8'hd5); // push DE
        p8(8'hc1); p8(8'hed); p8(8'h43); p16(16'h2022);
        ld_bc(16'h4245); p8(8'hc5);
        p8(8'hfd); p8(8'hf1);                 // pop AF
        st_a(16'h2024);
        p8(8'hf5); p8(8'hc1); p8(8'h79); st_a(16'h2025);
        p8(8'hfd); p8(8'hf5); p16(16'h5678);  // push imm16
        p8(8'hc1); p8(8'hed); p8(8'h43); p16(16'h2026);
        // EB swaps
        ld_hl(16'h1111); ld_ix(16'h2222);
        p8(8'hdd); p8(8'heb);
        st_hl(16'h2028);
        p8(8'hdd); p8(8'h22); p16(16'h202a);
        ld_hl(16'h3333); ld_iy(16'h4444);
        p8(8'hfd); p8(8'heb);
        st_hl(16'h202c);
        p8(8'hfd); p8(8'h22); p16(16'h202e);
        p8(8'h76);
        do_reset();
        run_halt();
        check("DD/FD PUSH/POP (HL)", peek16(16'h2000) == 16'h1234 &&
              peek16(16'h2002) == 16'h5678);
        check("E1/E5 IX/IY", peek16(16'h2010) == 16'h1234 &&
              peek16(16'h2012) == 16'h5678);
        check("DD D1/D5", peek16(16'h2400) == 16'habcd &&
              peek16(16'h2014) == 16'h1234);
        check("DD F1/F5", peek16(16'h2600) == 16'h5678 &&
              peek16(16'h2018) == 16'hbc9a);
        check("FD D1/D5", peek16(16'h2020) == 16'h1111 &&
              peek16(16'h2022) == 16'h2222);
        check("FD F1/F5", mem[16'h2024] == 8'h42 &&
              mem[16'h2025] == 8'h45 &&
              peek16(16'h2026) == 16'h5678);
        check("DD/FD EB swaps", peek16(16'h2028) == 16'h2222 &&
              peek16(16'h202a) == 16'h1111 &&
              peek16(16'h202c) == 16'h4444 &&
              peek16(16'h202e) == 16'h3333);
        check("stack pointer balanced", {dut.u_exec.rf[21], dut.u_exec.rf[20]} == 16'h7000);

        // ------------------------------------------------------
        // 2. prefixed JP/CALL forms
        // ------------------------------------------------------
        // DD C3 JP HL
        clear_mem();
        at = 16'h0100;
        p8(8'h31); p16(16'h7000);
        ld_hl(16'h0200);
        p8(8'hdd); p8(8'hc3);
        p8(8'h76);
        mem[16'h0200] = 8'h3e; mem[16'h0201] = 8'h11;
        mem[16'h0202] = 8'h32; mem[16'h0203] = 8'h00; mem[16'h0204] = 8'h23;
        mem[16'h0205] = 8'h76;
        do_reset(); run_halt();
        check("DD C3 JP HL", mem[16'h2300] == 8'h11);

        // FD C3 relative
        clear_mem();
        at = 16'h0100;
        p8(8'h31); p16(16'h7000);
        target = 16'h0200;
        p8(8'hfd); p8(8'hc3); p16(target - (at + 2));
        p8(8'h76);
        mem[16'h0200] = 8'h3e; mem[16'h0201] = 8'h22;
        mem[16'h0202] = 8'h32; mem[16'h0203] = 8'h01; mem[16'h0204] = 8'h23;
        mem[16'h0205] = 8'h76;
        do_reset(); run_halt();
        check("FD C3 JP relative", mem[16'h2301] == 8'h22);

        // DD CA / FD CA conditional JP
        clear_mem();
        at = 16'h0100;
        p8(8'h31); p16(16'h7000);
        p8(8'haf);                         // XOR A -> Z=1
        ld_hl(16'h0200);
        p8(8'hdd); p8(8'hca);              // JP Z,HL
        p8(8'h76);
        mem[16'h0200] = 8'h3e; mem[16'h0201] = 8'h33;
        mem[16'h0202] = 8'h32; mem[16'h0203] = 8'h02; mem[16'h0204] = 8'h23;
        mem[16'h0205] = 8'h76;
        do_reset(); run_halt();
        check("DD CA conditional JP HL", mem[16'h2302] == 8'h33);

        clear_mem();
        at = 16'h0100;
        p8(8'h31); p16(16'h7000);
        p8(8'haf);                         // Z=1
        target = 16'h0200;
        p8(8'hfd); p8(8'hca); p16(target - (at + 2));
        p8(8'h76);
        mem[16'h0200] = 8'h3e; mem[16'h0201] = 8'h44;
        mem[16'h0202] = 8'h32; mem[16'h0203] = 8'h03; mem[16'h0204] = 8'h23;
        mem[16'h0205] = 8'h76;
        do_reset(); run_halt();
        check("FD CA conditional JP relative", mem[16'h2303] == 8'h44);

        // DD C2 false (NZ with Z=1) falls through
        clear_mem();
        at = 16'h0100;
        p8(8'h31); p16(16'h7000);
        p8(8'haf);
        ld_hl(16'h0200);
        p8(8'hdd); p8(8'hc2);
        ld_a(8'h55); st_a(16'h2304);
        p8(8'h76);
        mem[16'h0200] = 8'h3e; mem[16'h0201] = 8'hee;
        mem[16'h0202] = 8'h32; mem[16'h0203] = 8'h05; mem[16'h0204] = 8'h23;
        mem[16'h0205] = 8'h76;
        do_reset(); run_halt();
        check("DD C2 false falls through", mem[16'h2304] == 8'h55 &&
              mem[16'h2305] == 8'h00);

        // DD CD call HL
        clear_mem();
        at = 16'h0100;
        p8(8'h31); p16(16'h7000);
        ld_hl(16'h0200);
        p8(8'hdd); p8(8'hcd);
        st_a(16'h2306);
        p8(8'h76);
        mem[16'h0200] = 8'h3e; mem[16'h0201] = 8'h66;
        mem[16'h0202] = 8'hc9;             // RET
        do_reset(); run_halt();
        check("DD CD call HL", mem[16'h2306] == 8'h66 &&
              {dut.u_exec.rf[21], dut.u_exec.rf[20]} == 16'h7000);

        // FD CD relative call
        clear_mem();
        at = 16'h0100;
        p8(8'h31); p16(16'h7000);
        target = 16'h0210;
        p8(8'hfd); p8(8'hcd); p16(target - (at + 2));
        st_a(16'h2307);
        p8(8'h76);
        mem[16'h0210] = 8'h3e; mem[16'h0211] = 8'h77;
        mem[16'h0212] = 8'hc9;
        do_reset(); run_halt();
        check("FD CD relative call", mem[16'h2307] == 8'h77 &&
              {dut.u_exec.rf[21], dut.u_exec.rf[20]} == 16'h7000);

        // DD CC conditional call true
        clear_mem();
        at = 16'h0100;
        p8(8'h31); p16(16'h7000);
        p8(8'haf);                         // Z=1
        ld_hl(16'h0200);
        p8(8'hdd); p8(8'hcc);              // CALL Z,HL
        st_a(16'h2308);
        p8(8'h76);
        mem[16'h0200] = 8'h3e; mem[16'h0201] = 8'h88;
        mem[16'h0202] = 8'hc9;
        do_reset(); run_halt();
        check("DD CC conditional call HL", mem[16'h2308] == 8'h88 &&
              {dut.u_exec.rf[21], dut.u_exec.rf[20]} == 16'h7000);

        // FD C4 conditional call false (NZ with Z=1)
        clear_mem();
        at = 16'h0100;
        p8(8'h31); p16(16'h7000);
        p8(8'haf);
        target = 16'h0220;
        p8(8'hfd); p8(8'hc4); p16(target - (at + 2));
        ld_a(8'h99); st_a(16'h2309);
        p8(8'h76);
        mem[16'h0220] = 8'h3e; mem[16'h0221] = 8'hee;
        mem[16'h0222] = 8'h32; mem[16'h0223] = 8'h0a; mem[16'h0224] = 8'h23;
        mem[16'h0225] = 8'h76;
        do_reset(); run_halt();
        check("FD C4 false falls through", mem[16'h2309] == 8'h99 &&
              mem[16'h230a] == 8'h00 &&
              {dut.u_exec.rf[21], dut.u_exec.rf[20]} == 16'h7000);

        $display("fail=%0d", fail);
        $finish;
    end
endmodule
