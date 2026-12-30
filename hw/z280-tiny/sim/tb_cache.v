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
    wire m1_n, mreq_n, iorq_n, rd_n, wr_n, rfsh_n, halt_n, busak_n, dma_stb_n;

    reg [7:0] mem [0:32767];
    integer reads_at [0:32767];
    integer data_reads, data_writes, code_reads;
    integer i, at, fail, cycles;

    z280_tiny dut (
        .reset_n(reset_n), .clk_bus(clk), .clk_core(clk), .wait_n(wait_n),
        .int_n(int_n), .nmi_n(nmi_n), .busrq_n(1'b1), .rdy_n(4'b1111),
        .m1_n(m1_n), .mreq_n(mreq_n), .iorq_n(iorq_n),
        .rd_n(rd_n), .wr_n(wr_n), .rfsh_n(rfsh_n),
        .halt_n(halt_n), .busak_n(busak_n), .dma_stb_n(dma_stb_n),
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
        if (!mreq_n && !rd_n && pa[23:15] == 9'd0) begin
            reads_at[pa[14:0]] <= reads_at[pa[14:0]] + 1;
            if (pa[14:0] >= 15'h2000 && pa[14:0] < 15'h2800)
                data_reads <= data_reads + 1;
            if (pa[14:0] >= 15'h0180 && pa[14:0] < 15'h0190)
                code_reads <= code_reads + 1;
        end
        if (!mreq_n && !wr_n && pa[23:15] == 9'd0) begin
            if (pa[14:0] >= 15'h2000 && pa[14:0] < 15'h2800)
                data_writes <= data_writes + 1;
        end
    end

    integer wb_retire, write_stall, wr_accept_count, wr_accept_after_bus;
    integer pf_retire;
    always @(posedge clk) begin
        if (dut.u_cache.wb_valid && dut.retire_pulse)
            wb_retire <= wb_retire + 1;
        if (dut.retire_pulse &&
            (dut.u_cache.pf_mask != 8'h00 || dut.u_cache.pstate != 3'd0))
            pf_retire <= pf_retire + 1;
        if (dut.u_cache.state == 3'd2 && dut.u_cache.is_write &&
            dut.u_cache.write_cache_en && dut.u_cache.wb_valid)
            write_stall <= write_stall + 1;
        if (dut.u_cache.buf_wr_acc) begin
            wr_accept_count <= wr_accept_count + 1;
            if (data_writes > 0)
                wr_accept_after_bus <= wr_accept_after_bus + 1;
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

    task clear_mem;
        integer k;
        begin
            for (k = 0; k < 32768; k = k + 1) begin
                mem[k] = 8'h00;
                reads_at[k] = 0;
            end
            data_reads = 0; data_writes = 0; code_reads = 0;
            mem[0] = 8'hc3; mem[1] = 8'h00; mem[2] = 8'h01;
        end
    endtask

    task do_reset;
        begin
            reset_n = 0; int_n = 1; nmi_n = 1; wait_n = 1;
            repeat (4) @(posedge clk);
            reset_n = 1;
        end
    endtask

    task run_halt(input integer maxcyc);
        begin
            cycles = 0;
            while (halt_n && cycles < maxcyc) begin
                @(posedge clk);
                cycles = cycles + 1;
            end
            if (halt_n) begin
                $display("TIMEOUT pc=%04x state=%0d cstate=%0d",
                         dut.u_front.pc, dut.u_cache.state, dut.cstate);
                fail = fail + 1;
            end else begin
                while (dut.u_cache.wb_valid || dut.u_cache.dstate != 2'd0 ||
                       dut.u_cache.pf_mask != 8'h00 ||
                       dut.u_cache.pstate != 3'd0)
                    @(posedge clk);
            end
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
    task set_ccr(input [7:0] v);
        begin ld_hl({8'h00, v}); ldctl_wr(8'h12); end
    endtask

    initial begin
        fail = 0;
        wb_retire = 0; write_stall = 0;
        wr_accept_count = 0; wr_accept_after_bus = 0;
        pf_retire = 0;

        // ------------------------------------------------------
        // 1. Reset default: instruction cache only, data uncached
        // ------------------------------------------------------
        clear_mem();
        at = 16'h0100;
        ld_hl(16'h2000);
        p8(8'h7e);                    // LD A,(HL)
        p8(8'h7e);                    // LD A,(HL)
        p8(8'h76);
        mem[16'h2000] = 8'h42;
        do_reset();
        run_halt(12000);
        check("default data uncached (2 bus reads)",
              data_reads == 2 && reads_at[16'h2000] == 2);
        check("data read value", dut.u_exec.rf[7] == 8'h42);

        // ------------------------------------------------------
        // 2. Enable data cache: second read hits
        // ------------------------------------------------------
        clear_mem();
        at = 16'h0100;
        set_ccr(8'h00);
        ld_hl(16'h2000);
        p8(8'h7e);
        p8(8'h7e);
        p8(8'h76);
        mem[16'h2000] = 8'h42;
        do_reset();
        run_halt(12000);
        check("data cache hit after miss",
              data_reads == 1 && reads_at[16'h2000] == 1);
        check("data cache value", dut.u_exec.rf[7] == 8'h42);

        // ------------------------------------------------------
        // 3. Data write hit is write-through and updates cache
        // ------------------------------------------------------
        clear_mem();
        at = 16'h0100;
        set_ccr(8'h00);
        ld_hl(16'h2000);
        p8(8'h7e);                    // miss read -> cached
        p8(8'h3e); p8(8'h55);         // LD A,55
        p8(8'h77);                    // LD (HL),A -> write hit
        p8(8'h7e);                    // read hit should see 55
        p8(8'h76);
        mem[16'h2000] = 8'h11;
        do_reset();
        run_halt(12000);
        check("write-through hit bus", data_reads == 1 && data_writes == 1);
        check("write-through updates cache/memory",
              mem[16'h2000] == 8'h55 && dut.u_exec.rf[7] == 8'h55);

        // ------------------------------------------------------
        // 4. Data write miss does not allocate
        // ------------------------------------------------------
        clear_mem();
        at = 16'h0100;
        set_ccr(8'h00);
        ld_hl(16'h2010);
        p8(8'h3e); p8(8'h66);
        p8(8'h77);                    // write miss -> external only
        p8(8'h7e);                    // must miss -> external read
        p8(8'h76);
        do_reset();
        run_halt(12000);
        check("write miss does not allocate",
              data_reads == 1 && data_writes == 1 &&
              reads_at[16'h2010] == 1 &&
              mem[16'h2010] == 8'h66 && dut.u_exec.rf[7] == 8'h66);

        // ------------------------------------------------------
        // 5. PCACHE invalidates entries
        // ------------------------------------------------------
        clear_mem();
        at = 16'h0100;
        set_ccr(8'h00);
        ld_hl(16'h2000);
        p8(8'h7e);                    // read miss cache
        p8(8'hed); p8(8'h65);         // PCACHE
        p8(8'h7e);                    // read miss again
        p8(8'h76);
        mem[16'h2000] = 8'h33;
        do_reset();
        run_halt(12000);
        check("PCACHE invalidates",
              data_reads == 2 && reads_at[16'h2000] == 2 &&
              dut.u_exec.rf[7] == 8'h33);

        // ------------------------------------------------------
        // 6. Instruction cache enabled: loop bytes fetched once
        // ------------------------------------------------------
        clear_mem();
        at = 16'h0100;
        p8(8'h06); p8(8'h04);         // LD B,4
        p8(8'hc3); p16(16'h0180);     // JP 0180
        mem[16'h0180] = 8'h3c;        // INC A
        mem[16'h0181] = 8'h10;        // DJNZ 0180
        mem[16'h0182] = 8'hfd;
        mem[16'h0183] = 8'h76;        // HALT
        do_reset();
        run_halt(12000);
        check("instruction cache loop fetched once",
              code_reads == 4 && dut.u_exec.rf[7] == 8'h03);

        // ------------------------------------------------------
        // 7. Instruction cache disabled: loop bytes fetched every time
        // ------------------------------------------------------
        clear_mem();
        at = 16'h0100;
        set_ccr(8'h60);               // I=1 (disable instruction cache)
        p8(8'h06); p8(8'h04);
        p8(8'hc3); p16(16'h0180);
        mem[16'h0180] = 8'h3c;
        mem[16'h0181] = 8'h10;
        mem[16'h0182] = 8'hfd;
        mem[16'h0183] = 8'h76;
        do_reset();
        run_halt(12000);
        check("instruction cache disabled fetches each time",
              code_reads == 13 && dut.u_exec.rf[7] == 8'h03);

        // ------------------------------------------------------
        // 8. Fixed-address mode: loaded line hits without bus
        // ------------------------------------------------------
        clear_mem();
        at = 16'h0100;
        set_ccr(8'h40);               // data cache only for tag load
        ld_hl(16'h2000);
        p8(8'h7e);                    // miss, allocate line tag
        set_ccr(8'h80);               // M/C = fixed-address mode
        ld_hl(16'h2000);
        p8(8'h7e);                    // fixed read hit, no bus
        p8(8'h3e); p8(8'h77);
        p8(8'h77);                    // fixed write hit, no bus write
        p8(8'h3e); p8(8'h00);
        p8(8'h7e);                    // read back fixed value
        p8(8'h76);
        mem[16'h2000] = 8'h44;
        do_reset();
        run_halt(12000);
        check("fixed mode hits without bus",
              data_reads == 1 && data_writes == 0 &&
              reads_at[16'h2000] == 1);
        check("fixed mode data", dut.u_exec.rf[7] == 8'h77 &&
              mem[16'h2000] == 8'h44);

        // ------------------------------------------------------
        // 9. LRU replacement: re-accessing line0 keeps it over line1
        // ------------------------------------------------------
        clear_mem();
        at = 16'h0100;
        set_ccr(8'h40);               // data cache only, no instruction cache
        p8(8'h06); p8(8'h10);         // LD B,16
        ld_hl(16'h2000);
        p8(8'h11); p16(16'h0010);     // LD DE,0010
        p8(8'h7e);                    // loop: LD A,(HL)
        p8(8'h19);                    // ADD HL,DE
        p8(8'h10); p8(8'hfc);         // DJNZ loop
        ld_hl(16'h2000); p8(8'h7e);   // re-read line0 -> MRU
        ld_hl(16'h2100); p8(8'h7e);   // allocate line16 -> evict LRU line1
        ld_hl(16'h2000); p8(8'h7e);   // line0 should still hit
        ld_hl(16'h2010); p8(8'h7e);   // line1 should now miss
        p8(8'h76);
        do_reset();
        run_halt(16000);
        check("LRU keeps re-accessed line",
              reads_at[16'h2000] == 1);
        check("LRU evicts least-recently-used line",
              reads_at[16'h2010] == 2 && reads_at[16'h2100] == 1);


        // ------------------------------------------------------
        // 10. TSET data read always uses external bus
        // ------------------------------------------------------
        clear_mem();
        at = 16'h0100;
        set_ccr(8'h40);
        ld_hl(16'h2000);
        p8(8'h7e);
        p8(8'hcb); p8(8'h36);          // TSET (HL)
        p8(8'h7e);
        p8(8'h76);
        mem[16'h2000] = 8'h12;
        do_reset();
        run_halt(12000);
        check("TSET bypasses cached read",
              data_reads == 2 && data_writes == 1 &&
              reads_at[16'h2000] == 2 && dut.u_exec.rf[7] == 8'hff);

        // ------------------------------------------------------
        // 11. MMU non-cacheable page always uses external bus
        // ------------------------------------------------------
        clear_mem();
        at = 16'h0100;
        // IOP = FF and ITV = 0
        ld_hl(16'h00ff); p8(8'h0e); p8(8'h08); p8(8'hed); p8(8'h6e);
        ld_hl(16'h0000); p8(8'h0e); p8(8'h06); p8(8'hed); p8(8'h6e);
        // PDR ptr = 0, fill 16 descriptors; PDR2 maps 2000 -> 3000 noncacheable
        p8(8'h3e); p8(8'h10); p8(8'hd3); p8(8'hf1);   // OUT (F1),A = 0x10
        for (i = 0; i < 16; i = i + 1) begin
            ld_hl((i == 2) ? 16'h0038 : 16'h000a);
            p8(8'h0e); p8(8'hf4); p8(8'hed); p8(8'hbf);
        end
        // enable flat 4K system translation
        ld_hl(16'h0800); p8(8'h0e); p8(8'hf0); p8(8'hed); p8(8'hbf);
        set_ccr(8'h40);
        ld_hl(16'h2000);
        p8(8'h7e);
        p8(8'h7e);
        p8(8'h76);
        mem[16'h3000] = 8'h5a;
        do_reset();
        run_halt(16000);
        check("non-cacheable page bypasses cache",
              reads_at[16'h3000] == 2 && dut.u_exec.rf[7] == 8'h5a);

        // ------------------------------------------------------
        // 12. Recently written stack/argument bytes stay hot
        // ------------------------------------------------------
        clear_mem();
        at = 16'h0100;
        set_ccr(8'h40);               // data cache only
        ld_hl(16'h2000);
        p8(8'h7e);                    // read miss allocates line, byte 0 valid
        ld_hl(16'h2001);
        p8(8'h3e); p8(8'h55);
        p8(8'h77);                    // write hit: arg1 cached + write-through
        ld_hl(16'h2002);
        p8(8'h3e); p8(8'haa);
        p8(8'h77);                    // write hit: arg2 cached + write-through
        ld_hl(16'h2001); p8(8'h7e);   // should read cached arg1, no bus
        ld_hl(16'h2002); p8(8'h7e);   // should read cached arg2, no bus
        p8(8'h76);
        do_reset();
        run_halt(16000);
        check("write-hit args cached without bus",
              data_reads == 1 && data_writes == 2 &&
              reads_at[16'h2001] == 0 && reads_at[16'h2002] == 0);
        check("write-hit arg values",
              mem[16'h2001] == 8'h55 && mem[16'h2002] == 8'haa &&
              dut.u_exec.rf[7] == 8'haa);

        // ------------------------------------------------------
        // 13. Read of invalid byte in cached line fills then hits
        // ------------------------------------------------------
        clear_mem();
        at = 16'h0100;
        set_ccr(8'h40);               // data cache only
        ld_hl(16'h2000);
        p8(8'h7e);                    // allocate line, byte 0 valid
        ld_hl(16'h2001);
        p8(8'h7e);                    // tag hit, byte 1 invalid -> bus fill
        p8(8'h7e);                    // now byte 1 hits
        p8(8'h76);
        mem[16'h2000] = 8'h11;
        mem[16'h2001] = 8'h22;
        do_reset();
        run_halt(16000);
        check("invalid byte read fills line",
              data_reads == 2 && reads_at[16'h2000] == 1 &&
              reads_at[16'h2001] == 1);
        check("invalid byte then hit value",
              dut.u_exec.rf[7] == 8'h22 && mem[16'h2001] == 8'h22);

        // ------------------------------------------------------
        // 14. Write buffer: nonblocking write, next write stalls
        // ------------------------------------------------------
        clear_mem();
        wb_retire = 0; write_stall = 0;
        wr_accept_count = 0; wr_accept_after_bus = 0;
        at = 16'h0100;
        set_ccr(8'h00);               // instruction + data cache
        ld_hl(16'h2000);
        p8(8'h7e);                    // allocate line
        p8(8'h31); p16(16'h2002);     // LD SP,2002
        p8(8'h01); p16(16'h1234);     // LD BC,1234
        p8(8'hc5);                    // PUSH BC: two back-to-back writes
        p8(8'h00); p8(8'h00);         // NOPs execute while write drains
        ld_hl(16'h2000);
        p8(8'h7e);                    // hit cached low byte (34)
        p8(8'h2c);                    // INC L
        p8(8'h7e);                    // hit cached high byte (12)
        p8(8'h76);
        do_reset();
        run_halt(16000);
        check("write buffer overlaps execution",
              wb_retire > 0);
        check("write buffer blocks while write in flight",
              write_stall > 0 && wr_accept_count == 2 &&
              wr_accept_after_bus == 1);
        check("buffered writes drain in order",
              data_reads == 1 && data_writes == 2 &&
              mem[16'h2000] == 8'h34 && mem[16'h2001] == 8'h12 &&
              dut.u_exec.rf[7] == 8'h12);

        // ------------------------------------------------------
        // 15. Burst fill: nonblocking first byte, sequential bytes
        // ------------------------------------------------------
        clear_mem();
        at = 16'h0100;
        set_ccr(8'h10);               // I+D cache, LMB=1 (bit 4)
        p8(8'hc3); p16(16'h0180);     // JP 0180
        mem[16'h0180] = 8'h76;        // HALT at block base
        do_reset();
        cycles = 0;
        while (halt_n && cycles < 16000) begin
            @(posedge clk); cycles = cycles + 1;
        end
        check("burst first byte lets CPU halt",
              !halt_n && dut.u_cache.pf_mask != 8'h00);
        while (dut.u_cache.pf_mask != 8'h00 ||
               dut.u_cache.pstate != 3'd0)
            @(posedge clk);
        check("burst fills rest of 8-byte block",
              reads_at[16'h0180] == 1 &&
              reads_at[16'h0181] == 1 && reads_at[16'h0182] == 1 &&
              reads_at[16'h0183] == 1 && reads_at[16'h0184] == 1 &&
              reads_at[16'h0185] == 1 && reads_at[16'h0186] == 1 &&
              reads_at[16'h0187] == 1 && reads_at[16'h0188] == 0);

        // Mid-block fetch: requested byte first, then the following
        // sequential bytes before wrapping to the start of the block.
        clear_mem();
        pf_retire = 0;
        at = 16'h0100;
        set_ccr(8'h10);
        p8(8'hc3); p16(16'h0183);     // JP 0183 (offset 3 of block)
        mem[16'h0183] = 8'h3e;        // LD A,55
        mem[16'h0184] = 8'h55;
        mem[16'h0185] = 8'h76;        // HALT
        do_reset();
        run_halt(16000);
        check("burst mid-block decode continues", pf_retire > 0 &&
              dut.u_exec.rf[7] == 8'h55);
        check("burst fills aligned block once",
              reads_at[16'h0180] == 1 && reads_at[16'h0181] == 1 &&
              reads_at[16'h0182] == 1 && reads_at[16'h0183] == 1 &&
              reads_at[16'h0184] == 1 && reads_at[16'h0185] == 1 &&
              reads_at[16'h0186] == 1 && reads_at[16'h0187] == 1 &&
              reads_at[16'h0188] == 0);

        // Burst disabled: only bytes actually fetched are read.
        clear_mem();
        at = 16'h0100;
        set_ccr(8'h00);               // I+D cache, LMB=0
        p8(8'hc3); p16(16'h0183);
        mem[16'h0183] = 8'h3e;
        mem[16'h0184] = 8'h55;
        mem[16'h0185] = 8'h76;
        do_reset();
        run_halt(16000);
        check("burst disabled fetches only needed bytes",
              dut.u_exec.rf[7] == 8'h55 &&
              reads_at[16'h0183] == 1 && reads_at[16'h0184] == 1 &&
              reads_at[16'h0185] == 1 && reads_at[16'h0181] == 0 &&
              reads_at[16'h0186] == 0 && reads_at[16'h0187] == 0);

        // Data reads never trigger burst prefetch.
        clear_mem();
        at = 16'h0100;
        set_ccr(8'h10);
        ld_hl(16'h2003);
        p8(8'h7e);
        p8(8'h76);
        mem[16'h2003] = 8'h5a;
        do_reset();
        run_halt(16000);
        check("burst is instruction-fetch only",
              dut.u_exec.rf[7] == 8'h5a &&
              reads_at[16'h2003] == 1 && reads_at[16'h2000] == 0 &&
              reads_at[16'h2001] == 0 && reads_at[16'h2002] == 0 &&
              reads_at[16'h2004] == 0 && reads_at[16'h2005] == 0 &&
              reads_at[16'h2006] == 0 && reads_at[16'h2007] == 0);

        $display("fail=%0d cycles=%0d", fail, cycles);
        $finish;
    end
endmodule
