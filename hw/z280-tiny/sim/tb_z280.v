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
    integer i;
    integer fail = 0;
    integer cycles;
    integer sc_next, badpc, loop_pc;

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
            mem[0] = 8'hc3; mem[1] = 8'h00; mem[2] = 8'h01; // JP 0100
        end
    endtask

    task do_reset;
        begin
            reset_n = 0;
            repeat (4) @(posedge clk);
            reset_n = 1;
        end
    endtask

    task run_cycles(input integer n);
        integer k;
        begin
            for (k = 0; k < n; k = k + 1) @(posedge clk);
        end
    endtask

    task run_until_halt(input integer max);
        begin
            cycles = 0;
            while (halt_n && cycles < max) begin
                @(posedge clk);
                cycles = cycles + 1;
            end
        end
    endtask

    // ---- program emitter helpers ----
    integer at;
    task p8(input [7:0] v);
        begin mem[at] = v; at = at + 1; end
    endtask
    task p16(input [15:0] v);
        begin mem[at] = v[7:0]; mem[at + 1] = v[15:8]; at = at + 2; end
    endtask
    task ld_hl(input [15:0] v);
        begin p8(8'h21); p16(v); end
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
    task set_vector(input [15:0] tbl, input [15:0] off,
                    input [15:0] msr_v, input [15:0] pc_v);
        integer ba;
        begin
            ba = tbl + off;
            mem[ba] = msr_v[7:0]; mem[ba+1] = msr_v[15:8];
            mem[ba+2] = pc_v[7:0]; mem[ba+3] = pc_v[15:8];
        end
    endtask
    function [15:0] peek16(input integer ad);
        peek16 = {mem[ad+1], mem[ad]};
    endfunction

    initial begin
        // ------------------------------------------------------
        // 1. control registers, user/system stack, privileged trap, RETIL
        // ------------------------------------------------------
        clear_mem();
        set_vector(16'h0000, 16'h0054, 16'h0000, 16'h0200);
        at = 16'h0100;
        p8(8'h31); p16(16'h7000);          // LD SP,9000
        ld_hl(16'h6000);                   // LD HL,a000
        p8(8'hed); p8(8'h8f);              // LDCTL USP,HL
        setup_iop_itv(16'h0000);
        ld_hl(16'h4000); ldctl_wr(8'h00);  // enter user (US=1)
        ld_c(8'h00);
        // badpc:
        p8(8'hed); p8(8'h66);              // privileged LDCTL HL,(C)
        // afterpc:
        p8(8'h00);                         // NOP
        loop_pc = at;
        p8(8'h18); p8(8'hfe);              // JR $ (user mode cannot HALT)
        // handler at 0x0200: skip the 2-byte privileged instruction, RETIL
        mem[16'h0200] = 8'h2a; mem[16'h0201] = 8'hfe; mem[16'h0202] = 8'h6f; // LD HL,(8ffe)
        mem[16'h0203] = 8'h23; mem[16'h0204] = 8'h23; // INC HL; INC HL
        mem[16'h0205] = 8'h22; mem[16'h0206] = 8'hfe; mem[16'h0207] = 8'h6f; // LD (8ffe),HL
        mem[16'h0208] = 8'hed; mem[16'h0209] = 8'h55; // RETIL
        do_reset();
        cycles = 0;
        while ((dut.u_front.pc != loop_pc[15:0] || dut.u_front.state != 4'd9) &&
               cycles < 5000) begin
            @(negedge clk);
            cycles = cycles + 1;
        end
        if (cycles >= 5000)
            $display("T1 TIMEOUT pc=%04x fs=%0d es=%0d upc=%0d uop=%0d m=%02x%02x%02x%02x%02x%02x hl=%02x%02x sp=%02x%02x sp2=%02x%02x",
            dut.u_front.pc, dut.u_front.state, dut.u_exec.state,
            dut.u_exec.upc, dut.u_exec.uop,
            mem[16'h6fff], mem[16'h6ffe], mem[16'h6ffd], mem[16'h6ffc],
            mem[16'h6ffb], mem[16'h6ffa],
            dut.u_exec.rf[5], dut.u_exec.rf[4],
            dut.u_exec.rf[21], dut.u_exec.rf[20],
            dut.u_exec.rf[23], dut.u_exec.rf[22]);
        check("priv trap reached handler/ret",
              cycles < 5000 && dut.u_front.pc == loop_pc[15:0]);
        check("privileged trap returns to user mode", dut.u_exec.msr[14] == 1'b1);
        check("RETIL restores user stack", {dut.u_exec.rf[23], dut.u_exec.rf[22]} == 16'h6000);
        check("system stack preserved", {dut.u_exec.rf[21], dut.u_exec.rf[20]} == 16'h7000);

        // ------------------------------------------------------
        // 2. system call trap stack contents
        // ------------------------------------------------------
        clear_mem();
        set_vector(16'h0000, 16'h0050, 16'h0000, 16'h0300);
        at = 16'h0100;
        p8(8'h31); p16(16'h7000);
        setup_iop_itv(16'h0000);
        // sc 1234 at bad/return pc:
        p8(8'hed); p8(8'h71); p16(16'h1234);
        sc_next = at;
        mem[16'h0300] = 8'h76;             // HALT handler
        do_reset();
        run_until_halt(4000);
        if (halt_n) $display("T2 TIMEOUT pc=%04x fs=%0d es=%0d upc=%0d uop=%0d",
            dut.u_front.pc, dut.u_front.state, dut.u_exec.state,
            dut.u_exec.upc, dut.u_exec.uop);
        check("SC reached vector handler", !halt_n);
        check("SC reason on stack", peek16(16'h6ffa) == 16'h1234);
        check("SC old MSR on stack", peek16(16'h6ffc) == 16'h0000);
        check("SC next PC on stack", peek16(16'h6ffe) == sc_next[15:0]);

        // ------------------------------------------------------
        // 3. MMU flat translation (system PDR0..9, STE)
        // ------------------------------------------------------
        clear_mem();
        set_vector(16'h0000, 16'h004c, 16'h0000, 16'h0400);
        at = 16'h0100;
        p8(8'h31); p16(16'h7000);
        setup_iop_itv(16'h0000);
        out_ptr(8'h10);                    // sys PDR0
        outw(8'hf4, 16'h000a);             // PDR0 phys 0
        outw(8'hf4, 16'h000a);             // PDR1 phys 0
        outw(8'hf4, 16'h003a);             // PDR2 phys 3 (virtual 2000 -> phys 3000)
        outw(8'hf4, 16'h0002);             // PDR3 invalid
        outw(8'hf4, 16'h000e);             // PDR4 valid WP
        outw(8'hf4, 16'h000a);             // PDR5
        outw(8'hf4, 16'h006a);             // PDR6 stack page 6 identity
        outw(8'hf4, 16'h007a);             // PDR7 identity
        outw(8'hf0, 16'h0800);             // STE flat 4K
        // ld a,5a ; ld (2000),a ; ld a,(2001)
        p8(8'h3e); p8(8'h5a);
        p8(8'h32); p16(16'h2000);
        p8(8'h3a); p16(16'h2001);
        p8(8'h76);
        mem[16'h3001] = 8'ha5;
        do_reset();
        run_until_halt(4000);
        if (halt_n) $display("T3 TIMEOUT pc=%04x fs=%0d es=%0d upc=%0d uop=%0d",
            dut.u_front.pc, dut.u_front.state, dut.u_exec.state,
            dut.u_exec.upc, dut.u_exec.uop);
        check("MMU flat store lands at physical page",
              mem[16'h3000] == 8'h5a && mem[16'h2000] == 8'h00);
        check("MMU flat load reads physical page", dut.u_exec.rf[7] == 8'ha5);
        check("MMU flat run halted", !halt_n);

        // ------------------------------------------------------
        // 4. access violation trap and PFI
        // ------------------------------------------------------
        clear_mem();
        set_vector(16'h0000, 16'h004c, 16'h0000, 16'h0400);
        at = 16'h0100;
        p8(8'h31); p16(16'h7000);
        setup_iop_itv(16'h0000);
        out_ptr(8'h10);
        outw(8'hf4, 16'h000a);
        outw(8'hf4, 16'h000a);
        outw(8'hf4, 16'h000a);
        outw(8'hf4, 16'h0002);             // sys PDR3 invalid
        outw(8'hf4, 16'h000a);             // PDR4
        outw(8'hf4, 16'h000a);             // PDR5
        outw(8'hf4, 16'h006a);             // PDR6 stack
        outw(8'hf4, 16'h007a);             // PDR7 stack
        outw(8'hf0, 16'h0800);             // STE
        // badpc: ld a,(3000)
        badpc = at;
        p8(8'h3a); p16(16'h3000);
        p8(8'h76);
        // handler at 0400: LD C,F0 ; INW HL,(C) ; HALT
        mem[16'h0400] = 8'h0e; mem[16'h0401] = 8'hf0;
        mem[16'h0402] = 8'hed; mem[16'h0403] = 8'hb7;
        mem[16'h0404] = 8'h76;
        do_reset();
        run_until_halt(4000);
        if (halt_n) $display("T4 TIMEOUT pc=%04x fs=%0d es=%0d upc=%0d uop=%0d",
            dut.u_front.pc, dut.u_front.state, dut.u_exec.state,
            dut.u_exec.upc, dut.u_exec.uop);
        check("access violation entered handler", !halt_n);
        check("access violation saved PC", peek16(16'h6ffe) == badpc[15:0]);
        check("access violation saved MSR", peek16(16'h6ffc) == 16'h0000);
        check("access violation PFI/PDR", {dut.u_exec.rf[5], dut.u_exec.rf[4]} == 16'h0813);

        // ------------------------------------------------------
        // 5. split user I+D translation, fetch from program page
        // ------------------------------------------------------
        clear_mem();
        at = 16'h0100;
        p8(8'h31); p16(16'h7000);
        setup_iop_itv(16'h0000);
        ld_hl(16'h6000); p8(8'hed); p8(8'h8f); // USP = 6000
        out_ptr(8'h00);
        for (i = 0; i < 8; i = i + 1)
            outw(8'hf4, 16'h004a);             // user data -> phys 0x4000
        out_ptr(8'h08);
        for (i = 0; i < 8; i = i + 1)
            outw(8'hf4, 16'h002a);             // user program -> phys 0x2000
        outw(8'hf0, 16'h4000 | 16'h8000);      // UTE + UPD (8K split)
        ld_hl(16'h1000); p8(8'he5);            // push user PC
        ld_hl(16'h4000); p8(8'he5);            // push user MSR
        p8(8'hed); p8(8'h55);                  // RETIL to user 0x1000
        // user code at virtual 0x1000 = physical 0x3000
        mem[16'h3000] = 8'h3e; mem[16'h3001] = 8'h77; // LD A,77
        mem[16'h3002] = 8'h32; mem[16'h3003] = 8'h00; mem[16'h3004] = 8'h10; // LD (1000),A
        mem[16'h3005] = 8'h18; mem[16'h3006] = 8'hfe; // JR $ (user mode)
        do_reset();
        cycles = 0;
        while ((dut.u_front.pc != 16'h1005 || dut.u_front.state != 4'd9) &&
               cycles < 6000) begin
            @(negedge clk);
            cycles = cycles + 1;
        end
        if (cycles >= 6000) $display("T5 TIMEOUT pc=%04x", dut.u_front.pc);
        check("split user code fetched from program page",
              cycles < 6000 && dut.u_front.pc == 16'h1005);
        check("split user store lands in data page",
              mem[16'h5000] == 8'h77 && mem[16'h3000] == 8'h3e);
        check("split user mode/stack", dut.u_exec.msr[14] == 1'b1 &&
              {dut.u_exec.rf[23], dut.u_exec.rf[22]} == 16'h6000);

        $display("fail=%0d", fail);
        $finish;
    end
endmodule
