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
    integer i, at, fail, cycles, badpc;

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

    task run_until_halt(input integer max);
        begin
            cycles = 0;
            while (halt_n && cycles < max) begin
                @(posedge clk);
                cycles = cycles + 1;
            end
            if (halt_n) $display("TIMEOUT pc=%04x", dut.u_front.pc);
        end
    endtask

    integer atp;
    task p8(input [7:0] v);
        begin mem[atp] = v; atp = atp + 1; end
    endtask
    task p16(input [15:0] v);
        begin mem[atp] = v[7:0]; mem[atp + 1] = v[15:8]; atp = atp + 2; end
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
    task ld_c(input [7:0] v);
        begin p8(8'h0e); p8(v); end
    endtask
    task ldctl_wr(input [7:0] cr);
        begin ld_c(cr); p8(8'hed); p8(8'h6e); end
    endtask
    task setup_iop_itv(input [15:0] itv);
        begin
            ld_hl(16'h00ff); ldctl_wr(8'h08);
            ld_hl(itv); ldctl_wr(8'h06);
        end
    endtask
    task out_ptr(input [7:0] v);
        begin p8(8'h3e); p8(v); p8(8'hd3); p8(8'hf1); end
    endtask
    task outw(input [7:0] port, input [15:0] v);
        begin ld_hl(v); ld_c(port); p8(8'hed); p8(8'hbf); end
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

    initial begin
        fail = 0;

        // ------------------------------------------------------
        // 1. write-protect fault on INC (HL): flags and HL must
        //    not be written back when the write bus cycle faults.
        // ------------------------------------------------------
        clear_mem();
        set_vector(16'h004c, 16'h0000, 16'h0400);
        mem[16'h3000] = 8'h55;
        atp = 16'h0100;
        p8(8'h31); p16(16'h7000);
        setup_iop_itv(16'h0000);
        out_ptr(8'h10);
        outw(8'hf4, 16'h000a);             // sys PDR0 -> phys 0, valid
        outw(8'hf4, 16'h000a);             // PDR1
        outw(8'hf4, 16'h003e);             // PDR2 -> phys 3, valid WP
        outw(8'hf4, 16'h003a);             // PDR3
        outw(8'hf4, 16'h000a);             // PDR4
        outw(8'hf4, 16'h000a);             // PDR5
        outw(8'hf4, 16'h006a);             // PDR6 stack
        outw(8'hf4, 16'h007a);             // PDR7
        outw(8'hf0, 16'h0800);             // STE flat 4K
        ld_hl(16'h2000);
        p8(8'haf);                         // XOR A -> Z=1,PV=1
        p8(8'h37);                         // SCF -> C=1 (F=45)
        badpc = atp;
        p8(8'h34);                         // INC (HL) read ok, write faults
        p8(8'h76);                         // (should not execute)
        mem[16'h0400] = 8'h76;             // handler HALT
        do_reset();
        run_until_halt(6000);
        check("WP fault entered handler", !halt_n &&
              dut.u_front.pc == 16'h0401);
        check("precise trap saved faulting PC",
              peek16(16'h6ffe) == badpc[15:0]);
        check("precise trap restored flags", dut.u_exec.f_reg == 8'h45);
        check("precise trap preserved HL", {dut.u_exec.rf[5], dut.u_exec.rf[4]} == 16'h2000);
        check("precise trap left target memory", mem[16'h3000] == 8'h55);

        // ------------------------------------------------------
        // 2. signed word divide overflow: working DE:HL was
        //    negated before overflow detection; writeback inhibit
        //    must discard it while preserving divide reason flags.
        // ------------------------------------------------------
        clear_mem();
        set_vector(16'h0044, 16'h0000, 16'h0700);
        atp = 16'h0100;
        p8(8'h31); p16(16'h7000);
        setup_iop_itv(16'h0000);
        ld_bc(16'h0001);
        ld_de(16'hffff);
        ld_hl(16'h0000);
        p8(8'haf);                         // XOR A -> Z=1,PV=1
        p8(8'h37);                         // SCF -> C=1 (F=45)
        badpc = atp;
        p8(8'hed); p8(8'hca);              // DIVW BC, -65536/1 overflow
        mem[16'h0700] = 8'h76;
        do_reset();
        run_until_halt(4000);
        check("DIVW overflow entered handler", !halt_n &&
              dut.u_front.pc == 16'h0701);
        check("DIVW overflow saved faulting PC",
              peek16(16'h6ffe) == badpc[15:0]);
        check("DIVW overflow preserved DE:HL",
              {dut.u_exec.rf[3], dut.u_exec.rf[2]} == 16'hffff &&
              {dut.u_exec.rf[5], dut.u_exec.rf[4]} == 16'h0000);
        check("DIVW overflow reason flags",
              dut.u_exec.f_reg[2] == 1'b1 && dut.u_exec.f_reg[6] == 1'b0 &&
              dut.u_exec.f_reg[0] == 1'b1);

        $display("fail=%0d", fail);
        $finish;
    end
endmodule
