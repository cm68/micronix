`timescale 1ns/1ps
// Embedded effective-address path: SP-relative 16-bit offsets (with wrap),
// indexed byte/word forms, word high-byte +1, and RMW write-back.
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
            while (halt_n && cycles < 6000) begin
                @(posedge clk);
                cycles = cycles + 1;
            end
            if (halt_n) $display("TIMEOUT pc=%04x", dut.u_front.pc);
        end
    endtask
    task p8(input [7:0] v); begin mem[at] = v; at = at + 1; end endtask
    task p16(input [15:0] v); begin mem[at] = v[7:0]; mem[at+1] = v[15:8]; at = at + 2; end endtask
    function [15:0] peek16(input integer ad);
        peek16 = {mem[ad+1], mem[ad]};
    endfunction

    initial begin
        fail = 0;
        for (i = 0; i < 32768; i = i + 1) mem[i] = 8'h00;
        mem[0] = 8'hc3; mem[1] = 8'h00; mem[2] = 8'h02;
        at = 16'h0200;

        p8(8'h31); p16(16'h7000);                 // LD SP,7000
        p8(8'h21); p16(16'h1234);                 // LD HL,1234
        p8(8'hed); p8(8'h05); p16(16'h0004);      // LD (SP+4),HL
        p8(8'h21); p16(16'h0000);
        p8(8'hed); p8(8'h04); p16(16'h0004);      // LD HL,(SP+4)
        p8(8'h22); p16(16'h3000);                 // LD (3000),HL
        p8(8'h3e); p8(8'h5a);
        p8(8'hed); p8(8'h03); p16(16'h000a);      // LD (SP+10),A
        p8(8'h3e); p8(8'h00);
        p8(8'hdd); p8(8'h78); p16(16'h000a);      // LD A,(SP+10)
        p8(8'h32); p16(16'h3002);
        p8(8'hdd); p8(8'h06); p16(16'h000e); p8(8'h6b); // LD (SP+14),6B
        p8(8'h3e); p8(8'h00);
        p8(8'hdd); p8(8'h78); p16(16'h000e);      // LD A,(SP+14)
        p8(8'h32); p16(16'h3003);
        p8(8'hdd); p8(8'h21); p16(16'h2020);      // LD IX,2020
        p8(8'h3e); p8(8'hc3);
        p8(8'hdd); p8(8'h77); p8(8'h03);          // LD (IX+3),A
        p8(8'hdd); p8(8'h36); p8(8'h04); p8(8'h99); // LD (IX+4),99
        p8(8'hdd); p8(8'h34); p8(8'h03);          // INC (IX+3)
        p8(8'hdd); p8(8'h7e); p8(8'h03);          // LD A,(IX+3)
        p8(8'h32); p16(16'h3004);
        p8(8'h21); p16(16'habcd);
        p8(8'hdd); p8(8'hed); p8(8'h2e); p8(8'h06); // LD (IX+6),HL
        p8(8'h21); p16(16'h0000);
        p8(8'hdd); p8(8'hed); p8(8'h26); p8(8'h06); // LD HL,(IX+6)
        p8(8'h22); p16(16'h3006);
        // 16-bit SP+n wrap: FFFE + 6 = 0004/0005
        p8(8'h31); p16(16'hfffe);
        p8(8'h21); p16(16'h7788);
        p8(8'hed); p8(8'h05); p16(16'h0006);      // LD (SP+6),HL
        p8(8'h21); p16(16'h0000);
        p8(8'hed); p8(8'h04); p16(16'h0006);      // LD HL,(SP+6)
        p8(8'h22); p16(16'h3010);
        p8(8'h76);
        do_reset();
        run_halt();
        check("LD (SP+4),HL / LD HL,(SP+4)",
              peek16(16'h7004) == 16'h1234 && peek16(16'h3000) == 16'h1234);
        check("LD (SP+10),A / LD A,(SP+10)",
              mem[16'h700a] == 8'h5a && mem[16'h3002] == 8'h5a);
        check("LD (SP+14),n / LD A,(SP+14)",
              mem[16'h700e] == 8'h6b && mem[16'h3003] == 8'h6b);
        check("IX byte store/n/inc/load",
              mem[16'h2023] == 8'hc4 && mem[16'h2024] == 8'h99 &&
              mem[16'h3004] == 8'hc4);
        check("LD (IX+6),HL / LD HL,(IX+6)",
              peek16(16'h2026) == 16'habcd && peek16(16'h3006) == 16'habcd);
        check("SP+6 16-bit wrap", mem[16'h0004] == 8'h88 &&
              mem[16'h0005] == 8'h77 && peek16(16'h3010) == 16'h7788);
        $display("fail=%0d cycles=%0d", fail, cycles);
        $finish;
    end
endmodule
