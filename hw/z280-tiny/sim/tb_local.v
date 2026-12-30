`timescale 1ns/1ps
// Fast local memory port: local physical accesses (fetch, data, stack,
// write-buffer drain, cache fills) must complete through local_* with no
// S-100 bus cycle, while non-local addresses still use the external bus.
module tb;
    reg clk = 0;
    reg reset_n = 0;
    reg wait_n = 1;
    reg [7:0] di;
    wire [7:0] do_;
    wire [23:0] pa;
    wire [15:0] a;
    wire m1_n, mreq_n, iorq_n, rd_n, wr_n, rfsh_n, halt_n, busak_n;

    wire [23:0] local_addr;
    wire        local_req, local_we;
    wire [7:0]  local_wdata;
    reg  [7:0]  local_rdata;
    wire        local_hit = (local_addr[23:15] == 9'd0); // 32K test window
    reg         strap_drive;
    reg  [7:0]  strap_val;
    integer     wait_cycles;

    reg [7:0] lmem [0:32767];
    reg [7:0] emem [0:32767];
    integer i, at, fail, cycles;
    integer ext_reads, ext_writes, bad_ext, local_ops, local_writes;

    z280_tiny dut (
        .reset_n(reset_n), .clk_bus(clk), .clk_core(clk), .wait_n(wait_n),
        .int_n(1'b1), .nmi_n(1'b1), .busrq_n(1'b1), .rdy_n(4'b1111),
        .m1_n(m1_n), .mreq_n(mreq_n), .iorq_n(iorq_n),
        .rd_n(rd_n), .wr_n(wr_n), .rfsh_n(rfsh_n),
        .halt_n(halt_n), .busak_n(busak_n),
        .a(a), .pa(pa), .di(di), .do_o(do_),
        .local_addr(local_addr), .local_sel(local_hit),
        .local_req(local_req), .local_we(local_we),
        .local_wdata(local_wdata), .local_rdata(local_rdata),
        .local_ready(1'b1)
    );

    always #5 clk = ~clk;

    always @* begin
        di = 8'hff;
        if (strap_drive)
            di = strap_val;
        else if (!mreq_n && !rd_n && !local_hit)
            di = emem[pa[14:0]];
        local_rdata = lmem[local_addr[14:0]];
    end

    always @(posedge clk) begin
        if (local_req && local_we)
            lmem[local_addr[14:0]] <= local_wdata;
        if (local_req) begin
            local_ops <= local_ops + 1;
            if (local_we) local_writes <= local_writes + 1;
        end
        if (dut.local_can && !local_req)
            wait_cycles <= wait_cycles + 1;
        if (!mreq_n && !wr_n) begin
            if (pa[23:15] == 9'd0) bad_ext <= bad_ext + 1;
            else begin
                emem[pa[14:0]] <= do_;
                ext_writes <= ext_writes + 1;
            end
        end
        if (!mreq_n && !rd_n) begin
            if (pa[23:15] == 9'd0) bad_ext <= bad_ext + 1;
            else ext_reads <= ext_reads + 1;
        end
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
    task p8(input [7:0] v); begin lmem[at] = v; at = at + 1; end endtask
    task p16(input [15:0] v); begin lmem[at] = v[7:0]; lmem[at+1] = v[15:8]; at = at + 2; end endtask
    function [15:0] lpeek16(input integer ad);
        lpeek16 = {lmem[ad+1], lmem[ad]};
    endfunction
    function [15:0] epeek16(input integer ad);
        epeek16 = {emem[ad+1], emem[ad]};
    endfunction
    task clear_mems;
        integer k;
        begin
            for (k = 0; k < 32768; k = k + 1) begin
                lmem[k] = 8'h00;
                emem[k] = 8'h00;
            end
            lmem[0] = 8'hc3; lmem[1] = 8'h00; lmem[2] = 8'h01;
        end
    endtask
    task do_reset;
        begin
            reset_n = 0; wait_n = 1; strap_drive = 0;
            repeat (4) @(posedge clk);
            reset_n = 1;
        end
    endtask
    task do_reset_strap(input [7:0] v);
        begin
            reset_n = 0; wait_n = 0; strap_drive = 1; strap_val = v;
            repeat (4) @(posedge clk);
            reset_n = 1;
            repeat (2) @(posedge clk);
            wait_n = 1; strap_drive = 0;
        end
    endtask
    task run_halt;
        begin
            cycles = 0;
            while (halt_n && cycles < 8000) begin
                @(posedge clk); cycles = cycles + 1;
            end
            if (halt_n) $display("TIMEOUT pc=%04x", dut.u_front.pc);
            repeat (20) @(posedge clk);
        end
    endtask

    initial begin
        fail = 0;
        ext_reads = 0; ext_writes = 0; bad_ext = 0;
        local_ops = 0; local_writes = 0; wait_cycles = 0;
        strap_drive = 0; strap_val = 8'h00;

        // ----------------------------------------------------------
        // 1. Default CCR (data cache off): local fetch/data/stack plus
        //    one non-local address that must still use the bus.
        // ----------------------------------------------------------
        clear_mems();
        at = 16'h0100;
        p8(8'h31); p16(16'h7000);                 // LD SP,7000
        p8(8'h21); p16(16'h2000);                 // LD HL,2000
        p8(8'h3e); p8(8'h5a);                     // LD A,5A
        p8(8'h77);                                // LD (HL),A
        p8(8'h3e); p8(8'h00);
        p8(8'h7e);                                // LD A,(HL)
        p8(8'h32); p16(16'h3000);                 // LD (3000),A
        p8(8'h21); p16(16'h8000);                 // LD HL,8000 (external)
        p8(8'h3e); p8(8'ha5);
        p8(8'h77);                                // LD (8000),A
        p8(8'h3e); p8(8'h00);
        p8(8'h7e);                                // LD A,(8000)
        p8(8'h32); p16(16'h3110);                 // LD (3110),A
        p8(8'h21); p16(16'h1234);
        p8(8'he5);                                // PUSH HL (local stack)
        p8(8'hd1);                                // POP DE
        p8(8'h22); p16(16'h3020);                 // LD (3020),HL
        p8(8'h76);
        do_reset();
        run_halt();
        check("local data write/read", lmem[16'h2000] == 8'h5a &&
              lmem[16'h3000] == 8'h5a);
        check("local stack/push/pop", lpeek16(16'h3020) == 16'h1234);
        check("non-local store uses bus", emem[0] == 8'ha5 &&
              ext_writes > 0);
        check("non-local load returns bus data", lmem[16'h3110] == 8'ha5 &&
              ext_reads > 0);
        check("no local address goes to bus", bad_ext == 0);
        check("local fast port used", local_ops > 0 && local_writes > 0);

        // ----------------------------------------------------------
        // 2. Cache + burst enabled: local fetch fills and write-buffer
        //    drains stay entirely on the local port.
        // ----------------------------------------------------------
        clear_mems();
        at = 16'h0100;
        p8(8'h0e); p8(8'h12);                     // LD C,12 (CCR)
        p8(8'h21); p16(16'h0010);                 // LD HL,0010 (burst low)
        p8(8'hed); p8(8'h6e);                     // LDCTL
        p8(8'h31); p16(16'h7000);
        p8(8'h21); p16(16'h2000);
        p8(8'h3e); p8(8'h5a);
        p8(8'h77);                                // LD (HL),A
        p8(8'h32); p16(16'h3040);
        p8(8'h21); p16(16'h1234);
        p8(8'h22); p16(16'h3042);
        p8(8'h21); p16(16'h2000);
        p8(8'h7e);                                // LD A,(HL) cached read
        p8(8'h32); p16(16'h3044);
        p8(8'h76);
        ext_reads = 0; ext_writes = 0; bad_ext = 0;
        local_ops = 0; local_writes = 0; wait_cycles = 0;
        strap_drive = 0; strap_val = 8'h00;
        do_reset();
        run_halt();
        check("cached local write through", lmem[16'h2000] == 8'h5a &&
              lmem[16'h3040] == 8'h5a);
        check("cached local word write", lpeek16(16'h3042) == 16'h1234);
        check("cached local data readback", lmem[16'h3044] == 8'h5a);
        check("cache/burst local fetches use fast port",
              local_ops > 0 && ext_reads == 0 && ext_writes == 0 &&
              bad_ext == 0);


        // ----------------------------------------------------------
        // 3. BTI reset strap slow (0x8E: LM=3, CS=CPU/4), then
        //    software writes BTI to clear LM/MP for fast local access.
        // ----------------------------------------------------------
        clear_mems();
        at = 16'h0100;
        p8(8'h0e); p8(8'hff);                     // LD C,FF (BTI)
        p8(8'hed); p8(8'h66);                     // LDCTL HL,(C): read BTI
        p8(8'h7d);                                // LD A,L
        p8(8'h32); p16(16'h3000);                 // store initial strap
        p8(8'h21); p16(16'h0000);
        p8(8'hed); p8(8'h6e);                     // LDCTL (C),HL: clear LM/MP
        p8(8'h0e); p8(8'hff);
        p8(8'hed); p8(8'h66);                     // read BTI back
        p8(8'h7d);                                // LD A,L
        p8(8'h32); p16(16'h3001);
        p8(8'h76);
        ext_reads = 0; ext_writes = 0; bad_ext = 0;
        local_ops = 0; local_writes = 0; wait_cycles = 0;
        do_reset_strap(8'h8e);
        run_halt();
        check("BTI strap loaded from reset bus", lmem[16'h3000] == 8'h8e);
        check("BTI software write clears LM/MP and preserves CS",
              lmem[16'h3001] == 8'h82);
        check("BTI.LM=3 inserted local wait states", wait_cycles > 0);
        check("strapped local accesses still bypass bus",
              ext_reads == 0 && ext_writes == 0 && bad_ext == 0);
        $display("fail=%0d cycles=%0d", fail, cycles);
        $finish;
    end
endmodule
