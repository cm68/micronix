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
    integer i, at, fail, cycles, endpc, steppc, ldir_pc;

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
            mem[0] = 8'hc3; mem[1] = 8'h00; mem[2] = 8'h01; // JP 0100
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
                   cycles < 4000) begin
                @(negedge clk);
                cycles = cycles + 1;
            end
            if (cycles >= 4000)
                $display("TIMEOUT waiting for pc=%04x (pc=%04x fs=%0d)",
                         target, dut.u_front.pc, dut.u_front.state);
        end
    endtask

    initial begin
        fail = 0;

        // ------------------------------------------------------
        // 1. mode-3 maskable interrupt, standard vector
        // ------------------------------------------------------
        clear_mem();
        set_vector(16'h0008, 16'h0000, 16'h0500);
        at = 16'h0100;
        p8(8'h31); p16(16'h7000);          // LD SP,7000
        setup_iop_itv(16'h0000);
        p8(8'hed); p8(8'h4e);              // IM 3
        p8(8'hed); p8(8'h7f); p8(8'h01);   // EI mask 01
        p8(8'h00);                         // NOP
        endpc = at;
        mem[16'h0500] = 8'h76;             // handler HALT
        do_reset();
        run_to_pc(endpc[15:0]);
        int_n = 0; ack_data = 8'h55;
        cycles = 0;
        while (halt_n && cycles < 4000) begin
            @(posedge clk);
            cycles = cycles + 1;
        end
        check("INT enters mode-3 vector", !halt_n &&
              dut.u_front.pc == 16'h0501);
        check("INT saves reason", peek16(16'h6ffa) == 16'h0055);
        check("INT saves MSR", peek16(16'h6ffc) == 16'h0001);
        check("INT saves next PC", peek16(16'h6ffe) == endpc[15:0]);

        // ------------------------------------------------------
        // 2. vectored line A interrupt (ISR bit 13)
        // ------------------------------------------------------
        clear_mem();
        set_vector(16'h0008, 16'h0000, 16'h0500);
        mem[16'h00c4] = 8'h00; mem[16'h00c5] = 8'h06; // PC 0600 at 70+54
        at = 16'h0100;
        p8(8'h31); p16(16'h7000);
        setup_iop_itv(16'h0000);
        ld_hl(16'h2000); ldctl_wr(8'h16);  // ISR vector line A
        p8(8'hed); p8(8'h4e);              // IM 3
        p8(8'hed); p8(8'h7f); p8(8'h01);   // EI mask 01
        p8(8'h00);
        endpc = at;
        mem[16'h0600] = 8'h76;
        do_reset();
        run_to_pc(endpc[15:0]);
        int_n = 0; ack_data = 8'h54;
        cycles = 0;
        while (halt_n && cycles < 4000) begin
            @(posedge clk);
            cycles = cycles + 1;
        end
        check("vectored INT uses vector list", !halt_n &&
              dut.u_front.pc == 16'h0601 &&
              peek16(16'h6ffa) == 16'h0054);

        // ------------------------------------------------------
        // 3. single-step trap with SS set
        // ------------------------------------------------------
        clear_mem();
        set_vector(16'h003c, 16'h0000, 16'h0600);
        at = 16'h0100;
        p8(8'h31); p16(16'h7000);
        setup_iop_itv(16'h0000);
        ld_hl(16'h0100); ldctl_wr(8'h00);  // MSR SS=1
        p8(8'h00);                         // first NOP
        steppc = at;
        p8(8'h00);                         // second NOP
        mem[16'h0600] = 8'h76;             // handler HALT
        do_reset();
        cycles = 0;
        while (halt_n && cycles < 4000) begin
            @(posedge clk);
            cycles = cycles + 1;
        end
        check("single-step trap entered", !halt_n &&
              dut.u_front.pc == 16'h0601);
        check("single-step saves next PC", peek16(16'h6ffe) == steppc[15:0]);
        check("single-step saves MSR with SSP clear",
              peek16(16'h6ffc) == 16'h0100);

        // ------------------------------------------------------
        // 4. Repeated block instruction runs one iteration at a time
        //    and can be interrupted between iterations
        // ------------------------------------------------------
        clear_mem();
        set_vector(16'h0008, 16'h0000, 16'h0500);
        mem[16'h2000] = 8'h11; mem[16'h2001] = 8'h22;
        mem[16'h2002] = 8'h33; mem[16'h2003] = 8'h44;
        at = 16'h0100;
        p8(8'h31); p16(16'h7000);
        setup_iop_itv(16'h0000);
        p8(8'hed); p8(8'h4e);              // IM 3
        p8(8'hed); p8(8'h7f); p8(8'h01);   // EI mask 01
        p8(8'h21); p16(16'h2000);          // LD HL,2000
        p8(8'h11); p16(16'h2100);          // LD DE,2100
        p8(8'h01); p16(16'h0004);          // LD BC,0004
        ldir_pc = at;
        p8(8'hed); p8(8'hb0);              // LDIR
        p8(8'h76);                         // HALT
        // Handler at 0500: count interrupts, discard reason, RETIL.
        mem[16'h0500] = 8'h3a; mem[16'h0501] = 8'h00; mem[16'h0502] = 8'h30;
        mem[16'h0503] = 8'h3c;             // INC A
        mem[16'h0504] = 8'h32; mem[16'h0505] = 8'h00; mem[16'h0506] = 8'h30;
        mem[16'h0507] = 8'hf1;             // POP AF (discard reason)
        mem[16'h0508] = 8'hed; mem[16'h0509] = 8'h4d; // RETIL
        do_reset();
        cycles = 0;
        while (!(dut.u_exec.rf[0] == 8'h03 &&
                 dut.u_front.pc == ldir_pc[15:0] &&
                 dut.u_front.state == 4'd9) && cycles < 12000) begin
            @(negedge clk);
            cycles = cycles + 1;
        end
        check("LDIR stops at instruction boundary after one iteration",
              cycles < 12000);
        int_n = 0; ack_data = 8'h55;
        cycles = 0;
        while (mem[16'h3000] == 8'h00 && cycles < 4000) begin
            @(posedge clk);
            cycles = cycles + 1;
        end
        int_n = 1;
        cycles = 0;
        while (halt_n && cycles < 20000) begin
            @(posedge clk);
            cycles = cycles + 1;
        end
        check("LDIR is interruptible between iterations",
              !halt_n && mem[16'h3000] == 8'h01);
        check("LDIR resumes to complete after interrupt",
              mem[16'h2100] == 8'h11 && mem[16'h2101] == 8'h22 &&
              mem[16'h2102] == 8'h33 && mem[16'h2103] == 8'h44 &&
              {dut.u_exec.rf[5], dut.u_exec.rf[4]} == 16'h2004 &&
              {dut.u_exec.rf[1], dut.u_exec.rf[0]} == 16'h0000);

        $display("fail=%0d", fail);
        $finish;
    end
endmodule
