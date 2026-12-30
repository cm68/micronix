`timescale 1ns/1ps
module tb;
    reg clk = 0;
    reg reset_n = 0;
    reg wait_n = 1;
    reg int_n = 1;
    reg nmi_n = 1;
    reg [7:0] di;
    wire [7:0] do_;
    wire [23:0] pa;
    wire [15:0] a;
    wire m1_n, mreq_n, iorq_n, rd_n, wr_n, rfsh_n, halt_n, busak_n;

    reg [7:0] mem [0:32767];
    reg [7:0] ack_data;
    reg [1:0] inta_phase;
    integer i, at, fail, cycles, endpc, haltpc, badpc;

    z280_tiny dut (
        .reset_n(reset_n), .clk_bus(clk), .clk_core(clk), .wait_n(wait_n),
        .int_n(int_n), .nmi_n(nmi_n), .busrq_n(1'b1), .rdy_n(4'b1111),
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
        if (!iorq_n && !rd_n && !m1_n) begin
            case (inta_phase)
            2'd0: di = 8'hcd;      // 8080-mode 8259 CALL opcode
            2'd1: di = ack_data;   // aligned mode-3 vector byte
            default: di = 8'ha5;   // third CALL high byte, discarded
            endcase
        end
    end
    always @(posedge clk) begin
        if (!m1_n && !iorq_n && !rd_n)
            inta_phase <= (inta_phase == 2'd2) ? 2'd0 : inta_phase + 2'd1;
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
            reset_n = 0; int_n = 1; nmi_n = 1; ack_data = 8'h00;
            inta_phase = 2'd0;
            repeat (4) @(posedge clk);
            reset_n = 1;
        end
    endtask
    task p8(input [7:0] v);
        begin mem[at] = v; at = at + 1; end
    endtask
    task p16(input [15:0] v);
        begin mem[at] = v[7:0]; mem[at+1] = v[15:8]; at = at + 2; end
    endtask
    task ld_hl(input [15:0] v); begin p8(8'h21); p16(v); end endtask
    task ld_c(input [7:0] v); begin p8(8'h0e); p8(v); end endtask
    task ldctl_wr(input [7:0] cr);
        begin ld_c(cr); p8(8'hed); p8(8'h6e); end
    endtask
    task setup_iop_itv(input [15:0] itv);
        begin
            ld_hl(16'h00ff); ldctl_wr(8'h08);
            ld_hl(itv); ldctl_wr(8'h06);
        end
    endtask
    task set_vector(input [15:0] off, input [15:0] msr_v, input [15:0] pc_v);
        begin
            mem[off] = msr_v[7:0]; mem[off+1] = msr_v[15:8];
            mem[off+2] = pc_v[7:0]; mem[off+3] = pc_v[15:8];
        end
    endtask
    function [15:0] peek16(input integer ad);
        peek16 = {mem[ad+1], mem[ad]};
    endfunction
    task run_to_pc(input [15:0] target);
        begin
            cycles = 0;
            while ((dut.u_front.pc != target || dut.u_front.state != 4'd9) &&
                   cycles < 5000) begin
                @(negedge clk);
                cycles = cycles + 1;
            end
        end
    endtask
    task wait_halt;
        begin
            cycles = 0;
            while (halt_n && cycles < 6000) begin
                @(posedge clk);
                cycles = cycles + 1;
            end
        end
    endtask

    initial begin
        fail = 0;

        // ------------------------------------------------------
        // 1. IM 0 RST vector and default 0066 vector
        // ------------------------------------------------------
        clear_mem();
        mem[16'h0008] = 8'h76;
        mem[16'h0066] = 8'h76;
        at = 16'h0100;
        p8(8'h31); p16(16'h7000);
        p8(8'hed); p8(8'h46);              // IM 0
        p8(8'hed); p8(8'h7f); p8(8'h01);   // EI mask 01
        p8(8'h00);
        endpc = at;
        do_reset();
        run_to_pc(endpc[15:0]);
        ack_data = 8'hcf; int_n = 0;
        wait_halt();
        check("IM0 RST vector enters handler", !halt_n &&
              dut.u_front.pc == 16'h0009);
        check("IM0 saves only PC", peek16(16'h6ffe) == endpc[15:0] &&
              {dut.u_exec.rf[21], dut.u_exec.rf[20]} == 16'h6ffe);
        check("IM0 clears interrupts/system", dut.u_exec.msr == 16'h0000);

        // IM0 non-RST -> 0066
        clear_mem();
        mem[16'h0008] = 8'h76;
        mem[16'h0066] = 8'h76;
        at = 16'h0100;
        p8(8'h31); p16(16'h7000);
        p8(8'hed); p8(8'h46);
        p8(8'hed); p8(8'h7f); p8(8'h01);
        p8(8'h00);
        endpc = at;
        do_reset();
        run_to_pc(endpc[15:0]);
        ack_data = 8'h00; int_n = 0;
        wait_halt();
        check("IM0 non-RST -> 0066", !halt_n &&
              dut.u_front.pc == 16'h0067);
        check("IM0 non-RST saved PC", peek16(16'h6ffe) == endpc[15:0]);

        // ------------------------------------------------------
        // 2. IM 1 fixed 0038 vector
        // ------------------------------------------------------
        clear_mem();
        mem[16'h0038] = 8'h76;
        at = 16'h0100;
        p8(8'h31); p16(16'h7000);
        p8(8'hed); p8(8'h56);              // IM 1
        p8(8'hed); p8(8'h7f); p8(8'h01);
        p8(8'h00);
        endpc = at;
        do_reset();
        run_to_pc(endpc[15:0]);
        int_n = 0;
        wait_halt();
        check("IM1 enters 0038 handler", !halt_n &&
              dut.u_front.pc == 16'h0039);
        check("IM1 saves PC/clears MSR", peek16(16'h6ffe) == endpc[15:0] &&
              dut.u_exec.msr == 16'h0000);

        // ------------------------------------------------------
        // 3. IM 2 vector through I register
        // ------------------------------------------------------
        clear_mem();
        mem[16'h2040] = 8'h00; mem[16'h2041] = 8'h05;
        mem[16'h0500] = 8'h76;
        at = 16'h0100;
        p8(8'h31); p16(16'h7000);
        p8(8'h3e); p8(8'h20);              // LD A,20
        p8(8'hed); p8(8'h47);              // LD I,A
        p8(8'hed); p8(8'h5e);              // IM 2
        p8(8'hed); p8(8'h7f); p8(8'h01);
        p8(8'h00);
        endpc = at;
        do_reset();
        run_to_pc(endpc[15:0]);
        ack_data = 8'h40; int_n = 0;
        wait_halt();
        check("IM2 vector enters handler", !halt_n &&
              dut.u_front.pc == 16'h0501);
        check("IM2 saves PC/clears MSR", peek16(16'h6ffe) == endpc[15:0] &&
              dut.u_exec.msr == 16'h0000);

        // ------------------------------------------------------
        // 4. HALT wake on maskable interrupt (IM 1)
        // ------------------------------------------------------
        clear_mem();
        mem[16'h0038] = 8'h76;
        at = 16'h0100;
        p8(8'h31); p16(16'h7000);
        p8(8'hed); p8(8'h56);
        p8(8'hed); p8(8'h7f); p8(8'h01);
        haltpc = at;
        p8(8'h76);                         // HALT
        do_reset();
        // wait for HALT to take effect
        cycles = 0;
        while ((dut.u_front.state != 4'd8) && cycles < 4000) begin
            @(posedge clk); cycles = cycles + 1;
        end
        check("HALT enters halted state", dut.u_front.state == 4'd8 &&
              !halt_n);
        int_n = 0;
        cycles = 0;
        while ((dut.u_front.pc != 16'h0039) && cycles < 4000) begin
            @(posedge clk); cycles = cycles + 1;
        end
        check("HALT wakes on interrupt", dut.u_front.pc == 16'h0039);
        check("HALT wake saves HALT PC", peek16(16'h6ffe) == haltpc[15:0]);
        check("HALT wake SP/msr", {dut.u_exec.rf[21], dut.u_exec.rf[20]} == 16'h6ffe &&
              dut.u_exec.msr == 16'h0000);

        // ------------------------------------------------------
        // 5. NMI wake from HALT
        // ------------------------------------------------------
        clear_mem();
        mem[16'h0600] = 8'h76;
        at = 16'h0100;
        p8(8'h31); p16(16'h7000);
        setup_iop_itv(16'h0000);
        set_vector(16'h0004, 16'h0000, 16'h0600);
        haltpc = at;
        p8(8'h76);
        do_reset();
        cycles = 0;
        // setup_iop_itv's LDCTL writes require a few instructions before HALT
        while ((dut.u_front.state != 4'd8) && cycles < 8000) begin
            @(posedge clk); cycles = cycles + 1;
        end
        check("HALT before NMI", dut.u_front.state == 4'd8);
        nmi_n = 0;
        repeat (3) @(posedge clk);
        nmi_n = 1;
        cycles = 0;
        while ((dut.u_front.pc != 16'h0601) && cycles < 6000) begin
            @(posedge clk); cycles = cycles + 1;
        end
        check("NMI wakes HALT and enters handler", dut.u_front.pc == 16'h0601);
        check("NMI saves HALT PC", peek16(16'h6ffe) == haltpc[15:0]);
        // NMI trap saves PC and MSR (4 bytes)
        check("NMI stack SP", {dut.u_exec.rf[21], dut.u_exec.rf[20]} == 16'h6ffc);

        // ------------------------------------------------------
        // 6. Privilege checks on HALT, RETN, IM, IO
        // ------------------------------------------------------
        // user HALT -> priv trap
        clear_mem();
        set_vector(16'h0054, 16'h0000, 16'h0700);
        mem[16'h0700] = 8'h76;
        at = 16'h0100;
        p8(8'h31); p16(16'h7000);
        setup_iop_itv(16'h0000);
        ld_hl(16'h6000); p8(8'hed); p8(8'h8f); // USP
        ld_hl(16'h4000); ldctl_wr(8'h00);      // enter user
        badpc = at;
        p8(8'h76);                             // HALT in user mode
        do_reset();
        wait_halt();
        check("user HALT traps priv", !halt_n &&
              dut.u_front.pc == 16'h0701);
        check("user HALT saved PC/MSR", peek16(16'h6ffe) == badpc[15:0] &&
              peek16(16'h6ffc) == 16'h4000);

        // user RETN -> priv trap
        clear_mem();
        set_vector(16'h0054, 16'h0000, 16'h0700);
        mem[16'h0700] = 8'h76;
        at = 16'h0100;
        p8(8'h31); p16(16'h7000);
        setup_iop_itv(16'h0000);
        ld_hl(16'h4000); ldctl_wr(8'h00);
        badpc = at;
        p8(8'hed); p8(8'h45);                  // RETN in user
        do_reset();
        wait_halt();
        check("user RETN traps priv", !halt_n &&
              dut.u_front.pc == 16'h0701 &&
              peek16(16'h6ffe) == badpc[15:0]);

        // user IM 1 -> priv trap
        clear_mem();
        set_vector(16'h0054, 16'h0000, 16'h0700);
        mem[16'h0700] = 8'h76;
        at = 16'h0100;
        p8(8'h31); p16(16'h7000);
        setup_iop_itv(16'h0000);
        ld_hl(16'h4000); ldctl_wr(8'h00);
        badpc = at;
        p8(8'hed); p8(8'h56);                  // IM 1 in user
        do_reset();
        wait_halt();
        check("user IM traps priv", !halt_n &&
              dut.u_front.pc == 16'h0701 &&
              peek16(16'h6ffe) == badpc[15:0]);

        // user IO with TCR_I -> priv trap
        clear_mem();
        set_vector(16'h0054, 16'h0000, 16'h0700);
        mem[16'h0700] = 8'h76;
        at = 16'h0100;
        p8(8'h31); p16(16'h7000);
        setup_iop_itv(16'h0000);
        ld_hl(16'h0004); ldctl_wr(8'h10);      // TCR_I
        ld_hl(16'h4000); ldctl_wr(8'h00);      // enter user
        badpc = at;
        p8(8'hdb); p8(8'h12);                  // IN A,(12) in user
        do_reset();
        wait_halt();
        check("user TCR_I IO traps priv", !halt_n &&
              dut.u_front.pc == 16'h0701 &&
              peek16(16'h6ffe) == badpc[15:0]);

        // ------------------------------------------------------
        // 7. HALT breakpoint trap (MSR_BH)
        // ------------------------------------------------------
        clear_mem();
        set_vector(16'h0040, 16'h0000, 16'h0800);
        mem[16'h0800] = 8'h76;
        at = 16'h0100;
        p8(8'h31); p16(16'h7000);
        setup_iop_itv(16'h0000);
        ld_hl(16'h1000); ldctl_wr(8'h00);      // MSR_BH
        badpc = at;
        p8(8'h76);                             // HALT
        do_reset();
        wait_halt();
        check("HALT BH traps breakpoint", !halt_n &&
              dut.u_front.pc == 16'h0801);
        check("HALT BH saved PC", peek16(16'h6ffe) == badpc[15:0]);
        check("HALT BH saved MSR", peek16(16'h6ffc) == 16'h1000);

        // ------------------------------------------------------
        // 8. single-step pending trap clears SSP in saved MSR
        // ------------------------------------------------------
        clear_mem();
        set_vector(16'h003c, 16'h0000, 16'h0800);
        mem[16'h0800] = 8'h76;
        at = 16'h0100;
        p8(8'h31); p16(16'h7000);
        setup_iop_itv(16'h0000);
        ld_hl(16'h0200); ldctl_wr(8'h00);      // MSR_SSP
        badpc = at;
        p8(8'h00);                             // NOP never fetched
        do_reset();
        wait_halt();
        check("SSP pending traps single-step", !halt_n &&
              dut.u_front.pc == 16'h0801);
        check("single-step saved PC", peek16(16'h6ffe) == badpc[15:0]);
        check("single-step clears SSP in saved MSR",
              peek16(16'h6ffc) == 16'h0000);

        $display("fail=%0d", fail);
        $finish;
    end
endmodule
