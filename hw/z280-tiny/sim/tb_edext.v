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
    integer i, at, fail, cycles;
    integer exp_pc;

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
    // external I/O read/write model
    wire [7:0] io_port = pa[7:0];
    always @* begin
        di = 8'hff;
        if (!mreq_n && !rd_n && pa[23:15] == 9'd0)
            di = mem[pa[14:0]];
        if (!iorq_n && !rd_n)
            di = io_rd[io_port];
    end
    reg [7:0] io_last;
    reg [7:0] io_writes;
    always @(posedge clk) begin
        if (!mreq_n && !wr_n && pa[23:15] == 9'd0)
            mem[pa[14:0]] <= do_;
        if (!iorq_n && !wr_n) begin
            io_last <= do_;
            io_writes <= io_writes + 8'd1;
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
            while (halt_n && cycles < 8000) begin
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
    task ld_de(input [15:0] v); begin p8(8'h11); p16(v); end endtask
    task ld_bc(input [15:0] v); begin p8(8'h01); p16(v); end endtask
    task ld_ix(input [15:0] v); begin p8(8'hdd); p8(8'h21); p16(v); end endtask
    task ld_iy(input [15:0] v); begin p8(8'hfd); p8(8'h21); p16(v); end endtask
    task st_hl(input [15:0] ad);
        begin p8(8'h22); p16(ad); end
    endtask
    task st_a(input [15:0] ad);
        begin p8(8'h32); p16(ad); end
    endtask
    function [15:0] peek16(input integer ad);
        peek16 = {mem[ad+1], mem[ad]};
    endfunction

    initial begin
        fail = 0;
        io_writes = 0; io_last = 0;
        for (i = 0; i < 256; i = i + 1) io_rd[i] = 8'hff;

        // ------------------------------------------------------
        // 1. LDA and ED extended address/word forms
        // ------------------------------------------------------
        clear_mem();
        at = 16'h0100;
        p8(8'h31); p16(16'h7000);          // LD SP,7000
        // LDA HL,(SP+4) = ED 02
        p8(8'hed); p8(8'h02); p16(16'h0004);
        st_hl(16'h3000);
        // LDA HL,(HL+IX), (HL+IY), (IX+IY)
        ld_hl(16'h0010); ld_ix(16'h2000);
        p8(8'hed); p8(8'h0a);              // HL+IX
        st_hl(16'h3002);
        ld_hl(16'h0010); ld_iy(16'h2100);
        p8(8'hed); p8(8'h12);              // HL+IY
        st_hl(16'h3004);
        ld_ix(16'h2000); ld_iy(16'h2100);
        p8(8'hed); p8(8'h1a);              // IX+IY
        st_hl(16'h3006);
        // LDA HL,(PC+d16)
        exp_pc = at + 8;
        p8(8'hed); p8(8'h22); p16(16'h0004);
        st_hl(16'h3008);
        // LDA HL,(IX+d16), (IY+d16), (HL+d16)
        ld_ix(16'h2000);
        p8(8'hed); p8(8'h2a); p16(16'h0010);
        st_hl(16'h300a);
        ld_iy(16'h2100);
        p8(8'hed); p8(8'h32); p16(16'h0020);
        st_hl(16'h300c);
        ld_hl(16'h0100);
        p8(8'hed); p8(8'h3a); p16(16'h0020);
        st_hl(16'h300e);
        // prefixed LDA IX/IY destinations
        ld_ix(16'h2000);
        p8(8'hdd); p8(8'hed); p8(8'h2a); p16(16'h0010);
        p8(8'hdd); p8(8'h22); p16(16'h3010);
        ld_iy(16'h2100);
        p8(8'hfd); p8(8'hed); p8(8'h32); p16(16'h0020);
        p8(8'hfd); p8(8'h22); p16(16'h3012);
        // LD HL,(IX+d) / LD (IX+d),HL / LD (HL+d),A
        mem[16'h2200] = 8'h34; mem[16'h2201] = 8'h12;
        ld_ix(16'h2000);
        p8(8'hed); p8(8'h2c); p16(16'h0200); // LD HL,(IX+200)
        st_hl(16'h3014);
        ld_hl(16'habcd);
        ld_ix(16'h2000);
        p8(8'hed); p8(8'h2d); p16(16'h0010); // LD (IX+10),HL
        ld_hl(16'h3000);
        p8(8'h3e); p8(8'h5a);
        p8(8'hed); p8(8'h3b); p16(16'h0100); // LD (HL+100),A -> 3100
        // ED word load/store rr,(HL) and LD (nn),rr / rr,(nn)
        mem[16'h2400] = 8'h78; mem[16'h2401] = 8'h56;
        ld_hl(16'h2400);
        p8(8'hed); p8(8'h06);              // LD BC,(HL)
        p8(8'hed); p8(8'h43); p16(16'h3020); // LD (3020),BC
        ld_hl(16'h2400);
        p8(8'hed); p8(8'h16);              // LD DE,(HL)
        p8(8'hed); p8(8'h53); p16(16'h3022); // LD (3022),DE
        ld_hl(16'h2400);
        ld_bc(16'h1111);
        p8(8'hed); p8(8'h0e);              // LD (HL),BC
        ld_de(16'h2222);
        p8(8'hed); p8(8'h1e);              // LD (HL),DE
        mem[16'h3024] = 8'hef; mem[16'h3025] = 8'hbe;
        p8(8'hed); p8(8'h6b); p16(16'h3024); // LD HL,(3024)
        st_hl(16'h3026);
        ld_bc(16'h7777);
        p8(8'hed); p8(8'h4b); p16(16'h3020); // LD BC,(3020)
        p8(8'hed); p8(8'h43); p16(16'h3028); // store read-back BC
        ld_de(16'h8888);
        p8(8'hed); p8(8'h5b); p16(16'h3022); // LD DE,(3022)
        p8(8'hed); p8(8'h53); p16(16'h302a); // store read-back DE
        // EX A,C and EX A,(HL)
        p8(8'h3e); p8(8'h11); p8(8'h0e); p8(8'h22);
        p8(8'hed); p8(8'h0f);              // EX A,C
        st_a(16'h3030);
        ld_hl(16'h2420);
        p8(8'h36); p8(8'h44);              // LD (HL),44
        p8(8'h3e); p8(8'h33);
        p8(8'hed); p8(8'h37);              // EX A,(HL)
        st_a(16'h3031);
        // EX H,L and PCACHE
        ld_hl(16'h1234);
        p8(8'hed); p8(8'hef);              // EX H,L
        st_hl(16'h3032);
        p8(8'hed); p8(8'h65);              // PCACHE no-op
        p8(8'h76);
        do_reset();
        run_halt();
        check("LDA HL,(SP+d)", peek16(16'h3000) == 16'h7004);
        check("LDA HL,(HL+IX)", peek16(16'h3002) == 16'h2010);
        check("LDA HL,(HL+IY)", peek16(16'h3004) == 16'h2110);
        check("LDA HL,(IX+IY)", peek16(16'h3006) == 16'h4100);
        check("LDA HL,(PC+d)", peek16(16'h3008) == exp_pc[15:0]);
        check("LDA HL,(IX+d)", peek16(16'h300a) == 16'h2010);
        check("LDA HL,(IY+d)", peek16(16'h300c) == 16'h2120);
        check("LDA HL,(HL+d)", peek16(16'h300e) == 16'h0120);
        check("prefixed LDA IX", peek16(16'h3010) == 16'h2010);
        check("prefixed LDA IY", peek16(16'h3012) == 16'h2120);
        check("LD HL,(IX+d)", peek16(16'h3014) == 16'h1234);
        check("LD (IX+d),HL", peek16(16'h2010) == 16'habcd);
        check("LD (HL+d),A", mem[16'h3100] == 8'h5a);
        check("LD rr,(HL) / (nn),rr BC", peek16(16'h3020) == 16'h5678);
        check("LD rr,(HL) / (nn),rr DE", peek16(16'h3022) == 16'h5678);
        check("LD (HL),rr", peek16(16'h2400) == 16'h2222);
        check("LD HL,(nn)", peek16(16'h3026) == 16'hbeef);
        check("LD BC,(nn)", peek16(16'h3028) == 16'h5678);
        check("LD DE,(nn)", peek16(16'h302a) == 16'h5678);
        check("EX A,C", mem[16'h3030] == 8'h22 &&
              dut.u_exec.rf[0] == 8'h11);
        check("EX A,(HL)", mem[16'h3031] == 8'h44 && mem[16'h2420] == 8'h33);
        check("EX H,L", peek16(16'h3032) == 16'h3412);

        // ------------------------------------------------------
        // 2. RLD / RRD, I/R registers, LD A,I/R flags
        // ------------------------------------------------------
        clear_mem();
        at = 16'h0100;
        p8(8'h31); p16(16'h7000);
        ld_hl(16'h2000);
        mem[16'h2000] = 8'h34;
        p8(8'h3e); p8(8'h12);
        p8(8'hed); p8(8'h6f);              // RLD -> A=13, mem=42
        st_a(16'h3034);
        p8(8'hf5); p8(8'hc1); p8(8'h79); st_a(16'h3035); // flags via POP BC C
        ld_hl(16'h2002);
        mem[16'h2002] = 8'h34;
        p8(8'h3e); p8(8'h12);
        p8(8'hed); p8(8'h67);              // RRD -> A=14, mem=23
        st_a(16'h3036);
        // LD I,A / LD A,I and LD R,A / LD A,R
        p8(8'h3e); p8(8'h5a);
        p8(8'hed); p8(8'h47);              // LD I,A
        p8(8'h3e); p8(8'h00);
        p8(8'h37);                         // SCF
        p8(8'hed); p8(8'h57);              // LD A,I (IFF=0) -> A=5A, S=1,C=1
        st_a(16'h3038);
        p8(8'hf5); p8(8'hc1); p8(8'h79); st_a(16'h3039);
        p8(8'h3e); p8(8'h77);
        p8(8'hed); p8(8'h4f);              // LD R,A
        p8(8'h3e); p8(8'h00);
        p8(8'hed); p8(8'h5f);              // LD A,R
        st_a(16'h303a);
        // LD A,I with interrupt enabled sets PV
        p8(8'h3e); p8(8'h12);
        p8(8'hed); p8(8'h47);
        p8(8'h3e); p8(8'h00);
        p8(8'h37);                         // SCF
        p8(8'hfb);                         // EI (E mask all)
        p8(8'hed); p8(8'h57);              // LD A,I -> PV=1
        p8(8'hf5); p8(8'hc1); p8(8'h79); st_a(16'h303b);
        p8(8'h76);
        do_reset();
        run_halt();
        check("RLD result", mem[16'h3034] == 8'h13 &&
              mem[16'h2000] == 8'h42);
        check("RLD flags SZP", mem[16'h3035] == 8'h00);
        check("RRD result", mem[16'h3036] == 8'h14 &&
              mem[16'h2002] == 8'h23);
        check("LD I,A / LD A,I", mem[16'h3038] == 8'h5a);
        check("LD A,I flags", mem[16'h3039] == 8'h01);
        check("LD R,A / LD A,R", mem[16'h303a] == 8'h77);
        check("LD A,I IFF PV", mem[16'h303b] == 8'h05);

        // ------------------------------------------------------
        // 3. IN/OUT r,(C), TSTI
        // ------------------------------------------------------
        clear_mem();
        io_rd[8'h12] = 8'h80;
        io_writes = 0;
        at = 16'h0100;
        p8(8'h31); p16(16'h7000);
        ld_bc(16'h3412);                   // B=34, C=12
        p8(8'h37);                         // SCF (C=1)
        p8(8'hed); p8(8'h40);              // IN B,(C) -> B=80, flags S+C
        p8(8'h78); st_a(16'h3040);         // LD A,B
        p8(8'hf5); p8(8'hc1); p8(8'h79); st_a(16'h3041); // flags
        ld_bc(16'h3412);
        p8(8'h3e); p8(8'h42);              // LD A,42
        p8(8'hed); p8(8'h79);              // OUT (C),A
        // TSTI (C) after loading value 0x80
        ld_bc(16'h3412);
        p8(8'h37);                         // SCF
        p8(8'hed); p8(8'h70);              // TSTI (C) -> S+C
        p8(8'hf5); p8(8'hc1); p8(8'h79); st_a(16'h3042);
        p8(8'h76);
        do_reset();
        run_halt();
        check("IN B,(C) value/flags", mem[16'h3040] == 8'h80 &&
              mem[16'h3041] == 8'h81);
        check("OUT (C),A", io_writes == 8'd1 && io_last == 8'h42);
        check("TSTI (C) flags", mem[16'h3042] == 8'h81);

        $display("fail=%0d cycles=%0d", fail, cycles);
        $finish;
    end
endmodule
