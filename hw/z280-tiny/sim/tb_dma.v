`timescale 1ns/1ps
module tb;
    reg clk = 0;
    reg reset_n = 0;
    reg wait_n = 1;
    reg int_n = 1;
    reg nmi_n = 1;
    reg [3:0] rdy_n = 4'b1111;
    reg [7:0] di;
    wire [7:0] do_;
    wire [23:0] pa;
    wire [15:0] a;
    wire m1_n, mreq_n, iorq_n, rd_n, wr_n, rfsh_n, halt_n, busak_n;
    wire dma_stb_n;

    // Flyby write: the external peripheral drives the data bus during
    // the memory write cycle selected by DMASTB.
    wire ext_do_oe = (!dma_stb_n && !mreq_n && !wr_n);
    wire [7:0] ext_do_val = 8'hc0 + {6'b0, pa[1:0]};
    assign do_ = ext_do_oe ? ext_do_val : 8'hzz;

    reg [7:0] mem [0:32767];
    reg [7:0] io_rd [0:255];
    reg [7:0] io_wr [0:255];
    integer io_wr_cnt;
    integer i, at, fail, cycles;

    // Flyby strobe capture (one capture per low pulse)
    reg stb_prev;
    integer flyby_count;
    reg [7:0] flyby_data [0:15];
    always @(posedge clk) begin
        if (!reset_n) begin
            stb_prev <= 1'b1;
            flyby_count <= 0;
        end else begin
            if (!dma_stb_n && stb_prev) begin
                flyby_data[flyby_count] <= di;
                flyby_count <= flyby_count + 1;
            end
            stb_prev <= dma_stb_n;
        end
    end

    z280_tiny dut (
        .reset_n(reset_n), .clk_bus(clk), .clk_core(clk), .wait_n(wait_n),
        .int_n(int_n), .nmi_n(nmi_n), .busrq_n(1'b1), .rdy_n(rdy_n),
        .m1_n(m1_n), .mreq_n(mreq_n), .iorq_n(iorq_n),
        .rd_n(rd_n), .wr_n(wr_n), .rfsh_n(rfsh_n),
        .halt_n(halt_n), .busak_n(busak_n), .dma_stb_n(dma_stb_n),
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
        if (!iorq_n && !wr_n) begin
            io_wr[io_port] <= do_;
            io_wr_cnt <= io_wr_cnt + 1;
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
            for (k = 0; k < 32768; k = k + 1) mem[k] = 8'h00;
            for (k = 0; k < 256; k = k + 1) begin
                io_rd[k] = 8'hff;
                io_wr[k] = 8'h00;
            end
            io_wr_cnt = 0;
            mem[0] = 8'hc3; mem[1] = 8'h00; mem[2] = 8'h01;
        end
    endtask

    task do_reset;
        begin
            reset_n = 0; int_n = 1; nmi_n = 1; wait_n = 1;
            rdy_n = 4'b1111;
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
                $display("TIMEOUT pc=%04x state=%0d tstate=%0d", 
                         dut.u_front.pc, dut.u_dma.state, dut.u_exec.state);
                fail = fail + 1;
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
    task ld_bc(input [15:0] v); begin p8(8'h01); p16(v); end endtask
    task ld_de(input [15:0] v); begin p8(8'h11); p16(v); end endtask
    task ld_c(input [7:0] v); begin p8(8'h0e); p8(v); end endtask
    task st_hl(input [15:0] ad); begin p8(8'h22); p16(ad); end endtask
    task st_a(input [15:0] ad); begin p8(8'h32); p16(ad); end endtask
    task ldctl_wr(input [7:0] cr);
        begin ld_c(cr); p8(8'hed); p8(8'h6e); end
    endtask
    task setup_iop(input [7:0] page);
        begin ld_hl({8'h00, page}); ldctl_wr(8'h08); end
    endtask
    task setup_itv(input [15:0] itv);
        begin ld_hl(itv); ldctl_wr(8'h06); end
    endtask
    task outw(input [7:0] port, input [15:0] v);
        begin ld_hl(v); ld_c(port); p8(8'hed); p8(8'hbf); end
    endtask
    task inw(input [7:0] port, input [15:0] ad);
        begin ld_c(port); p8(8'hed); p8(8'hb7); st_hl(ad); end
    endtask
    task outb(input [7:0] port, input [7:0] v);
        begin p8(8'h3e); p8(v); p8(8'hd3); p8(port); end
    endtask
    function [15:0] peek16(input integer ad);
        peek16 = {mem[ad+1], mem[ad]};
    endfunction
    function [15:0] dma_cnt(input integer ch);
        dma_cnt = dut.u_dma.ram[ch*8 + 4];
    endfunction
    function [15:0] dma_desc(input integer ch);
        dma_desc = dut.u_dma.ram[ch*8 + 5];
    endfunction
    function dma_en(input integer ch);
        reg [15:0] d;
        begin d = dut.u_dma.ram[ch*8 + 5]; dma_en = d[15]; end
    endfunction
    function [23:0] dma_dst(input integer ch);
        reg [15:0] lo, hi;
        begin
            lo = dut.u_dma.ram[ch*8 + 0];
            hi = dut.u_dma.ram[ch*8 + 1];
            dma_dst = {hi[11:0], lo[11:0]};
        end
    endfunction
    function [23:0] dma_src(input integer ch);
        reg [15:0] lo, hi;
        begin
            lo = dut.u_dma.ram[ch*8 + 2];
            hi = dut.u_dma.ram[ch*8 + 3];
            dma_src = {hi[11:0], lo[11:0]};
        end
    endfunction
    task set_vector(input [15:0] off, input [15:0] msr_v, input [15:0] pc_v);
        begin
            mem[off] = msr_v[7:0]; mem[off+1] = msr_v[15:8];
            mem[off+2] = pc_v[7:0]; mem[off+3] = pc_v[15:8];
        end
    endtask

    initial begin
        fail = 0;

        // ------------------------------------------------------
        // 1. DMA register reset values and word I/O read/write
        // ------------------------------------------------------
        clear_mem();
        at = 16'h0100;
        p8(8'h31); p16(16'h7000);
        setup_iop(8'hff);
        // initial reset values
        inw(8'h00, 16'h2300);          // dst low -> F000
        inw(8'h01, 16'h2302);          // dst high -> 000F
        inw(8'h04, 16'h2304);          // count -> 0100
        inw(8'h05, 16'h2306);          // descriptor -> 0100
        inw(8'h1f, 16'h2308);          // master -> F080
        // write/read mask checks
        outw(8'h00, 16'h0abc); inw(8'h00, 16'h230a); // FABC
        outw(8'h01, 16'h123f); inw(8'h01, 16'h230c); // 123F
        outw(8'h02, 16'h0def); inw(8'h02, 16'h230e); // FDEF
        outw(8'h03, 16'h4560); inw(8'h03, 16'h2310); // 456F
        outw(8'h04, 16'h89ab); inw(8'h04, 16'h2312); // 89AB
        outw(8'h05, 16'h8000); inw(8'h05, 16'h2314); // 8000
        outw(8'h1f, 16'h005a); inw(8'h1f, 16'h2316); // F0DA
        // restore channel 0 registers for next test
        outw(8'h1f, 16'h0000);
        outw(8'h00, 16'h0100);
        outw(8'h01, 16'h0020);
        outw(8'h02, 16'h0100);
        outw(8'h03, 16'h0010);
        outw(8'h04, 16'h0004);
        outw(8'h05, 16'h8000);         // EN, single, inc/inc, flowthrough
        outw(8'h1f, 16'h0020);         // SR0 -> start
        // delay loop while DMA runs
        p8(8'h06); p8(8'h30);          // LD B,30h
        p8(8'h10); p8(8'hfe);          // DJNZ $
        inw(8'h04, 16'h2320);          // count should be 0
        inw(8'h05, 16'h2322);          // descriptor TC set, EN cleared
        inw(8'h00, 16'h2324);          // dst low (0x2104 -> F104)
        inw(8'h01, 16'h2326);          // dst high (0x002F)
        inw(8'h02, 16'h2328);          // src low (0x1104 -> F104)
        inw(8'h03, 16'h232a);          // src high (0x001F)
        p8(8'h76);
        // source data
        mem[16'h1100] = 8'h11; mem[16'h1101] = 8'h22;
        mem[16'h1102] = 8'h33; mem[16'h1103] = 8'h44;
        do_reset();
        run_halt(12000);
        check("DMA reset dst low", peek16(16'h2300) == 16'hf000);
        check("DMA reset dst high", peek16(16'h2302) == 16'h000f);
        check("DMA reset count", peek16(16'h2304) == 16'h0100);
        check("DMA reset desc", peek16(16'h2306) == 16'h0100);
        check("DMA reset master", peek16(16'h2308) == 16'hf080);
        check("DMA addr low mask", peek16(16'h230a) == 16'hfabc);
        check("DMA addr high mask", peek16(16'h230c) == 16'h123f);
        check("DMA src low mask", peek16(16'h230e) == 16'hfdef);
        check("DMA src high mask", peek16(16'h2310) == 16'h456f);
        check("DMA count rw", peek16(16'h2312) == 16'h89ab);
        check("DMA desc rw", peek16(16'h2314) == 16'h8000);
        check("DMA master rw", peek16(16'h2316) == 16'hf0da);
        check("DMA flowthrough copied data",
              mem[16'h2100] == 8'h11 && mem[16'h2101] == 8'h22 &&
              mem[16'h2102] == 8'h33 && mem[16'h2103] == 8'h44);
        check("DMA flowthrough count 0", peek16(16'h2320) == 16'h0000);
        check("DMA flowthrough TC/EN desc", peek16(16'h2322) == 16'h0010);
        check("DMA flowthrough dst inc", peek16(16'h2324) == 16'hf104 &&
              peek16(16'h2326) == 16'h002f);
        check("DMA flowthrough src inc", peek16(16'h2328) == 16'hf104 &&
              peek16(16'h232a) == 16'h001f);


        // ------------------------------------------------------
        // 2. Flowthrough memory -> I/O and I/O -> memory
        // ------------------------------------------------------
        clear_mem();
        mem[16'h1200] = 8'haa; mem[16'h1201] = 8'hbb;
        mem[16'h1202] = 8'hcc; mem[16'h1203] = 8'hdd;
        at = 16'h0100;
        p8(8'h31); p16(16'h7000);
        setup_iop(8'hff);
        outw(8'h00, 16'h0020);         // dst I/O port 0020h
        outw(8'h01, 16'h0000);
        outw(8'h02, 16'h0200);         // src mem 1200h
        outw(8'h03, 16'h0010);
        outw(8'h04, 16'h0004);
        outw(8'h05, 16'h8008);         // EN, SAD inc mem, DAD inc I/O
        outw(8'h1f, 16'h0020);         // SR0
        p8(8'h06); p8(8'h30); p8(8'h10); p8(8'hfe);
        inw(8'h00, 16'h2330);
        inw(8'h01, 16'h2332);
        inw(8'h02, 16'h2334);
        inw(8'h03, 16'h2336);
        inw(8'h04, 16'h2338);
        inw(8'h05, 16'h233a);
        p8(8'h76);
        do_reset();
        run_halt(12000);
        check("DMA mem->IO bytes",
              io_wr[8'h20] == 8'haa && io_wr[8'h21] == 8'hbb &&
              io_wr[8'h22] == 8'hcc && io_wr[8'h23] == 8'hdd);
        check("DMA mem->IO write count 4", io_wr_cnt == 4);
        check("DMA mem->IO dst inc", peek16(16'h2330) == 16'hf024 &&
              peek16(16'h2332) == 16'h000f);
        check("DMA mem->IO src inc", peek16(16'h2334) == 16'hf204 &&
              peek16(16'h2336) == 16'h001f);
        check("DMA mem->IO count/desc", peek16(16'h2338) == 16'h0000 &&
              peek16(16'h233a) == 16'h0018);

        clear_mem();
        io_rd[8'h30] = 8'h51; io_rd[8'h31] = 8'h52;
        io_rd[8'h32] = 8'h53; io_rd[8'h33] = 8'h54;
        at = 16'h0100;
        p8(8'h31); p16(16'h7000);
        setup_iop(8'hff);
        outw(8'h00, 16'h0200);         // dst mem 2200h
        outw(8'h01, 16'h0020);
        outw(8'h02, 16'h0030);         // src I/O port 0030h
        outw(8'h03, 16'h0000);
        outw(8'h04, 16'h0004);
        outw(8'h05, 16'hc000);         // EN, SAD inc I/O, DAD inc mem
        outw(8'h1f, 16'h0020);
        p8(8'h06); p8(8'h30); p8(8'h10); p8(8'hfe);
        inw(8'h00, 16'h2340);
        inw(8'h01, 16'h2342);
        inw(8'h02, 16'h2344);
        inw(8'h03, 16'h2346);
        inw(8'h04, 16'h2348);
        inw(8'h05, 16'h234a);
        p8(8'h76);
        do_reset();
        run_halt(12000);
        check("DMA IO->mem bytes",
              mem[16'h2200] == 8'h51 && mem[16'h2201] == 8'h52 &&
              mem[16'h2202] == 8'h53 && mem[16'h2203] == 8'h54);
        check("DMA IO->mem dst inc", peek16(16'h2340) == 16'hf204 &&
              peek16(16'h2342) == 16'h002f);
        check("DMA IO->mem src inc", peek16(16'h2344) == 16'hf034 &&
              peek16(16'h2346) == 16'h000f);
        check("DMA IO->mem count/desc", peek16(16'h2348) == 16'h0000 &&
              peek16(16'h234a) == 16'h4010);

        // ------------------------------------------------------
        // 3. Memory source decrement, destination fixed
        // ------------------------------------------------------
        clear_mem();
        mem[16'h1300] = 8'h11; mem[16'h1301] = 8'h22;
        mem[16'h1302] = 8'h33; mem[16'h1303] = 8'h44;
        at = 16'h0100;
        p8(8'h31); p16(16'h7000);
        setup_iop(8'hff);
        outw(8'h00, 16'h0300);         // dst fixed mem 2300h
        outw(8'h01, 16'h0020);
        outw(8'h02, 16'h0303);         // src mem 1303h
        outw(8'h03, 16'h0010);
        outw(8'h04, 16'h0004);
        outw(8'h05, 16'h9004);         // EN, SAD dec mem, DAD fixed mem
        outw(8'h1f, 16'h0020);
        p8(8'h06); p8(8'h30); p8(8'h10); p8(8'hfe);
        inw(8'h00, 16'h2350);
        inw(8'h01, 16'h2352);
        inw(8'h02, 16'h2354);
        inw(8'h03, 16'h2356);
        inw(8'h04, 16'h2358);
        inw(8'h05, 16'h235a);
        p8(8'h76);
        do_reset();
        run_halt(12000);
        check("DMA dec/fixed final byte", mem[16'h2300] == 8'h11 &&
              mem[16'h2301] == 8'h00);
        check("DMA dec/fixed dst fixed", peek16(16'h2350) == 16'hf300 &&
              peek16(16'h2352) == 16'h002f);
        check("DMA dec/fixed src dec", peek16(16'h2354) == 16'hf2ff &&
              peek16(16'h2356) == 16'h001f);
        check("DMA dec/fixed count/desc", peek16(16'h2358) == 16'h0000 &&
              peek16(16'h235a) == 16'h1014);

        // ------------------------------------------------------
        // 4. DMA interrupt: internal mode-3 vector 24h, reason, RETIL
        // ------------------------------------------------------
        clear_mem();
        // vector table at physical 0x6000 (ITV value 0x0060 in this core)
        mem[16'h6024] = 8'h00; mem[16'h6025] = 8'h00; // new MSR
        mem[16'h6026] = 8'h00; mem[16'h6027] = 8'h05; // handler 0500h
        // handler: pop reason, store it, clear DMA0 descriptor, RETIL
        at = 16'h0500;
        p8(8'he1);                      // POP HL
        st_hl(16'h2400);
        ld_hl(16'h0000);
        ld_c(8'h05);
        p8(8'hed); p8(8'hbf);           // OUTW (C),HL -> descriptor 0
        p8(8'hed); p8(8'h55);           // RETIL
        at = 16'h0100;
        p8(8'h31); p16(16'h7000);
        setup_iop(8'hff);
        setup_itv(16'h0060);
        ld_hl(16'h0002); ldctl_wr(8'h00); // MSR E1 = enabled
        mem[16'h1100] = 8'h01; mem[16'h1101] = 8'h02;
        mem[16'h1102] = 8'h03; mem[16'h1103] = 8'h04;
        outw(8'h00, 16'h0100);         // dst 2100h
        outw(8'h01, 16'h0020);
        outw(8'h02, 16'h0100);         // src 1100h
        outw(8'h03, 16'h0010);
        outw(8'h04, 16'h0004);
        outw(8'h05, 16'h8800);         // EN + IE, flowthrough single
        outw(8'h1f, 16'h0020);         // SR0 start
        p8(8'h76);                      // HALT
        do_reset();
        cycles = 0;
        while (peek16(16'h2400) != 16'h0024 && cycles < 20000) begin
            @(posedge clk);
            cycles = cycles + 1;
        end
        repeat (400) @(posedge clk);
        check("DMA interrupt handler ran", peek16(16'h2400) == 16'h0024);
        check("DMA interrupt copied data",
              mem[16'h2100] == 8'h01 && mem[16'h2101] == 8'h02 &&
              mem[16'h2102] == 8'h03 && mem[16'h2103] == 8'h04);
        check("DMA interrupt descriptor cleared", peek16(16'h2400) == 16'h0024 &&
              dma_desc(0) == 16'h0000);
        check("DMA interrupt RETIL restored SP",
              {dut.u_exec.rf[21], dut.u_exec.rf[20]} == 16'h7000);


        // ------------------------------------------------------
        // 5. Burst mode: external RDY start and stop
        // ------------------------------------------------------
        clear_mem();
        for (i = 0; i < 8; i = i + 1)
            mem[16'h1400 + i] = 8'h10 + i[7:0];
        at = 16'h0100;
        p8(8'h31); p16(16'h7000);
        setup_iop(8'hff);
        outw(8'h00, 16'h0500);         // dst 2500h
        outw(8'h01, 16'h0020);
        outw(8'h02, 16'h0400);         // src 1400h
        outw(8'h03, 16'h0010);
        outw(8'h04, 16'h0008);
        outw(8'h05, 16'h8080);         // EN, burst (BRP=01), mem inc
        outw(8'h1f, 16'h0000);         // SR0 off
        p8(8'h76);
        do_reset();
        run_halt(8000);
        check("DMA waits for RDY", mem[16'h2500] == 8'h00 &&
              dma_en(0) == 1'b1);
        rdy_n[0] = 1'b0;
        cycles = 0;
        while (!(!mreq_n && !wr_n && pa == 24'h002500) && cycles < 4000) begin
            @(negedge clk);
            cycles = cycles + 1;
        end
        rdy_n[0] = 1'b1;               // drop RDY during the first transfer
        repeat (300) @(posedge clk);
        check("DMA burst stops after RDY deassert",
              mem[16'h2500] == 8'h10 && mem[16'h2501] == 8'h00 &&
              dma_en(0) == 1'b1 && dma_cnt(0) != 0);
        rdy_n[0] = 1'b0;
        cycles = 0;
        while (dma_en(0) && cycles < 8000) begin
            @(posedge clk);
            cycles = cycles + 1;
        end
        check("DMA burst resumes and completes",
              mem[16'h2500] == 8'h10 && mem[16'h2501] == 8'h11 &&
              mem[16'h2502] == 8'h12 && mem[16'h2503] == 8'h13 &&
              mem[16'h2504] == 8'h14 && mem[16'h2505] == 8'h15 &&
              mem[16'h2506] == 8'h16 && mem[16'h2507] == 8'h17);
        check("DMA burst status", dma_cnt(0) == 16'h0000 &&
              dma_desc(0) == 16'h0090 &&
              dma_dst(0) == 24'h002508 &&
              dma_src(0) == 24'h001408);

        // ------------------------------------------------------
        // 6. Continuous mode holds the bus while RDY is inactive
        // ------------------------------------------------------
        clear_mem();
        for (i = 0; i < 4; i = i + 1)
            mem[16'h1500 + i] = 8'ha0 + i[7:0];
        at = 16'h0100;
        p8(8'h31); p16(16'h7000);
        setup_iop(8'hff);
        outw(8'h00, 16'h0580);         // dst 2580h
        outw(8'h01, 16'h0020);
        outw(8'h02, 16'h0500);         // src 1500h
        outw(8'h03, 16'h0010);
        outw(8'h04, 16'h0004);
        outw(8'h05, 16'h8100);         // EN, continuous (BRP=10)
        outw(8'h1f, 16'h0000);         // SR0 off; RDY pin starts inactive
        p8(8'h3e); p8(8'h00);          // LD A,0
        p8(8'h3c);                     // loop: INC A
        p8(8'h32); p16(16'h2600);      // LD (2600),A
        p8(8'h18); p8(8'hfa);          // JR loop
        do_reset();
        cycles = 0;
        while (mem[16'h2600] == 8'h00 && cycles < 4000) begin
            @(posedge clk);
            cycles = cycles + 1;
        end
        rdy_n[0] = 1'b0;
        cycles = 0;
        while (!(!mreq_n && !wr_n && pa == 24'h002580) && cycles < 4000) begin
            @(negedge clk);
            cycles = cycles + 1;
        end
        rdy_n[0] = 1'b1;               // pause RDY mid-block
        begin : cont_check
            reg [7:0] snap;
            snap = mem[16'h2600];
            repeat (250) @(posedge clk);
            check("DMA continuous holds bus while RDY inactive",
                  mem[16'h2600] == snap);
            rdy_n[0] = 1'b0;
            cycles = 0;
            while (dma_en(0) && cycles < 8000) begin
                @(posedge clk);
                cycles = cycles + 1;
            end
            repeat (500) @(posedge clk);
            check("DMA continuous completes and resumes CPU",
                  mem[16'h2580] == 8'ha0 && mem[16'h2581] == 8'ha1 &&
                  mem[16'h2582] == 8'ha2 && mem[16'h2583] == 8'ha3 &&
                  mem[16'h2600] != snap);
        end

        // ------------------------------------------------------
        // 7. DMA priority and software-ready bits SR0 / SR1
        // ------------------------------------------------------
        clear_mem();
        mem[16'h1520] = 8'haa; mem[16'h1521] = 8'haa;
        mem[16'h1530] = 8'hbb; mem[16'h1531] = 8'hbb;
        at = 16'h0100;
        p8(8'h31); p16(16'h7000);
        setup_iop(8'hff);
        // DMA0 writes AA to fixed 2700h, count 2
        outw(8'h00, 16'h0700);
        outw(8'h01, 16'h0020);
        outw(8'h02, 16'h0520);
        outw(8'h03, 16'h0010);
        outw(8'h04, 16'h0002);
        outw(8'h05, 16'h8004);         // EN, DAD fixed mem
        // DMA1 writes BB to fixed 2700h, count 2
        outw(8'h08, 16'h0700);
        outw(8'h09, 16'h0020);
        outw(8'h0a, 16'h0530);
        outw(8'h0b, 16'h0010);
        outw(8'h0c, 16'h0002);
        outw(8'h0d, 16'h8004);
        outw(8'h1f, 16'h0060);         // SR0 + SR1 start both
        p8(8'h06); p8(8'h40); p8(8'h10); p8(8'hfe);
        p8(8'h76);
        do_reset();
        run_halt(16000);
        check("DMA priority DMA0 before DMA1", mem[16'h2700] == 8'hbb);
        check("DMA priority both complete",
              dma_cnt(0) == 16'h0000 &&
              dma_cnt(1) == 16'h0000 &&
              dma_desc(0) == 16'h0014 &&
              dma_desc(1) == 16'h0014 &&
              dma_src(0) == 24'h001522 &&
              dma_src(1) == 24'h001532);

        // ------------------------------------------------------
        // 8. Flyby read (memory -> peripheral, TYPE=11) on DMA0
        // ------------------------------------------------------
        clear_mem();
        mem[16'h1600] = 8'hde; mem[16'h1601] = 8'had;
        mem[16'h1602] = 8'hbe; mem[16'h1603] = 8'hef;
        at = 16'h0100;
        p8(8'h31); p16(16'h7000);
        setup_iop(8'hff);
        outw(8'h00, 16'h0000);         // dest fixed mem 0 (unused)
        outw(8'h01, 16'h0000);
        outw(8'h02, 16'h0600);         // src 1600h
        outw(8'h03, 16'h0010);
        outw(8'h04, 16'h0004);
        outw(8'h05, 16'h8064);         // EN, TYPE=11, DAD fixed mem
        outw(8'h1f, 16'h0020);
        p8(8'h06); p8(8'h30); p8(8'h10); p8(8'hfe);
        p8(8'h76);
        do_reset();
        run_halt(12000);
        check("DMA flyby read strobes 4", flyby_count == 4);
        check("DMA flyby read data",
              flyby_data[0] == 8'hde && flyby_data[1] == 8'had &&
              flyby_data[2] == 8'hbe && flyby_data[3] == 8'hef);
        check("DMA flyby read no external I/O", io_wr_cnt == 0);
        check("DMA flyby read status", dma_cnt(0) == 16'h0000 &&
              dma_desc(0) == 16'h0074 &&
              dma_src(0) == 24'h001604 &&
              dma_dst(0) == 24'h000000);

        // ------------------------------------------------------
        // 9. Flyby write (peripheral -> memory, TYPE=10) on DMA0
        // ------------------------------------------------------
        clear_mem();
        at = 16'h0100;
        p8(8'h31); p16(16'h7000);
        setup_iop(8'hff);
        outw(8'h00, 16'h0900);         // dst 2900h
        outw(8'h01, 16'h0020);
        outw(8'h02, 16'h0000);         // src fixed mem (unused)
        outw(8'h03, 16'h0000);
        outw(8'h04, 16'h0004);
        outw(8'h05, 16'ha040);         // EN, TYPE=10, SAD fixed mem
        outw(8'h1f, 16'h0020);
        p8(8'h06); p8(8'h30); p8(8'h10); p8(8'hfe);
        p8(8'h76);
        do_reset();
        run_halt(12000);
        check("DMA flyby write strobes 4", flyby_count == 4);
        check("DMA flyby write data",
              mem[16'h2900] == 8'hc0 && mem[16'h2901] == 8'hc1 &&
              mem[16'h2902] == 8'hc2 && mem[16'h2903] == 8'hc3);
        check("DMA flyby write status", dma_cnt(0) == 16'h0000 &&
              dma_desc(0) == 16'h2050 &&
              dma_dst(0) == 24'h002904 &&
              dma_src(0) == 24'h000000);

        // ------------------------------------------------------
        // 10. Linked DMA2 loading DMA0 registers from memory
        // ------------------------------------------------------
        clear_mem();
        // configuration block for new DMA0 at 1700h (12 bytes, LSB first)
        // dst=002a00h src=001800h count=4 desc=8000h
        mem[16'h1700] = 8'h00; mem[16'h1701] = 8'hfa; // dest low 0xFA00
        mem[16'h1702] = 8'h2f; mem[16'h1703] = 8'h00; // dest high 0x002F
        mem[16'h1704] = 8'h00; mem[16'h1705] = 8'hf8; // src low 0xF800
        mem[16'h1706] = 8'h1f; mem[16'h1707] = 8'h00; // src high 0x001F
        mem[16'h1708] = 8'h04; mem[16'h1709] = 8'h00; // count 4
        mem[16'h170a] = 8'h00; mem[16'h170b] = 8'h80; // desc 0x8000
        mem[16'h1800] = 8'h5a; mem[16'h1801] = 8'ha5;
        mem[16'h1802] = 8'h3c; mem[16'h1803] = 8'hc3;
        at = 16'h0100;
        p8(8'h31); p16(16'h7000);
        setup_iop(8'hff);
        outw(8'h05, 16'h0000);         // master DMA0 TC=0
        // configure DMA2 (base 10h): dst FF0000, src 1700h, count 12
        outw(8'h10, 16'h0000);
        outw(8'h11, 16'hff00);
        outw(8'h12, 16'h0700);
        outw(8'h13, 16'h0010);
        outw(8'h14, 16'h000c);
        outw(8'h15, 16'h8088);         // EN, burst, SAD inc mem, DAD inc I/O
        outw(8'h1f, 16'h0024);         // D2L link + SR0 master ready
        outw(8'h05, 16'h0010);         // set master TC=1 to trigger DMA2
        p8(8'h06); p8(8'h60); p8(8'h10); p8(8'hfe);
        p8(8'h76);
        do_reset();
        run_halt(20000);
        check("DMA linked copy data",
              mem[16'h2a00] == 8'h5a && mem[16'h2a01] == 8'ha5 &&
              mem[16'h2a02] == 8'h3c && mem[16'h2a03] == 8'hc3);
        check("DMA linked master regs",
              dma_cnt(0) == 16'h0000 &&
              dma_desc(0) == 16'h0010 &&
              dma_dst(0) == 24'h002a04 &&
              dma_src(0) == 24'h001804);
        check("DMA linked loader complete",
              dma_cnt(2) == 16'h0000 &&
              dma_desc(2) == 16'h0098 &&
              dma_src(2) == 24'h00170c);


        // ------------------------------------------------------
        // 11. End-of-process input (shared Interrupt A) terminates DMA
        // ------------------------------------------------------
        clear_mem();
        for (i = 0; i < 8; i = i + 1)
            mem[16'h1900 + i] = 8'h70 + i[7:0];
        at = 16'h0100;
        p8(8'h31); p16(16'h7000);
        setup_iop(8'hff);
        outw(8'h00, 16'h0a80);         // dst 2a80h
        outw(8'h01, 16'h0020);
        outw(8'h02, 16'h0900);         // src 1900h
        outw(8'h03, 16'h0010);
        outw(8'h04, 16'h0008);
        outw(8'h05, 16'h8100);         // EN, continuous, IE=0
        outw(8'h1f, 16'h0010);         // EOP enable; wait for RDY pin
        p8(8'h76);
        do_reset();
        run_halt(8000);
        rdy_n[0] = 1'b0;
        cycles = 0;
        while (!(!mreq_n && !wr_n && pa == 24'h002a80) && cycles < 8000) begin
            @(negedge clk);
            cycles = cycles + 1;
        end
        int_n = 0;                     // EOP active
        cycles = 0;
        while (dma_en(0) && cycles < 4000) begin
            @(posedge clk);
            cycles = cycles + 1;
        end
        int_n = 1;
        repeat (50) @(posedge clk);
        check("DMA EOP sets EPS and clears EN",
              (dma_desc(0) & 16'h0001) != 0 == 1'b1 &&
              dma_en(0) == 1'b0 &&
              (dma_desc(0) & 16'h0010) != 0 == 1'b0);
        check("DMA EOP stops before terminal count",
              dma_cnt(0) != 16'h0000 &&
              dma_cnt(0) < 16'h0008);
        check("DMA EOP copied prefix",
              mem[16'h2a80] == 8'h70 && mem[16'h2a81] == 8'h00 &&
              dma_dst(0) == 24'h002a81 &&
              dma_src(0) == 24'h001901);

        $display("fail=%0d cycles=%0d", fail, cycles);
        $finish;
    end
endmodule
