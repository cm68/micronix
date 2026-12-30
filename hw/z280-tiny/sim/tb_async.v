`timescale 1ns/1ps
module tb;
    reg clk_core = 0;
    reg clk_bus = 0;
    reg reset_n = 0;
    reg wait_n = 1;
    reg [7:0] di;
    wire [7:0] do_;
    wire [23:0] pa;
    wire [15:0] a;
    wire m1_n, mreq_n, iorq_n, rd_n, wr_n, rfsh_n, halt_n, busak_n;

    reg [7:0] mem [0:32767];
    integer i, fail, cycles;

    // core 50 MHz (20 ns), bus asynchronous 14.285 MHz (70 ns)
    always #10 clk_core = ~clk_core;
    always #35 clk_bus = ~clk_bus;

    z280_tiny dut (
        .reset_n(reset_n), .clk_bus(clk_bus), .clk_core(clk_core),
        .wait_n(wait_n), .int_n(1'b1), .nmi_n(1'b1), .busrq_n(1'b1), .rdy_n(4'b1111),
        .m1_n(m1_n), .mreq_n(mreq_n), .iorq_n(iorq_n),
        .rd_n(rd_n), .wr_n(wr_n), .rfsh_n(rfsh_n),
        .halt_n(halt_n), .busak_n(busak_n),
        .a(a), .pa(pa), .di(di), .do_o(do_),
        .local_addr(), .local_sel(1'b0),
        .local_req(), .local_we(), .local_wdata(),
        .local_rdata(8'h00), .local_ready(1'b0)
);

    always @* begin
        di = 8'hff;
        if (!mreq_n && !rd_n && pa[23:15] == 9'd0)
            di = mem[pa[14:0]];
    end
    always @(posedge clk_bus) begin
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

    task p8(input [7:0] v);
        begin mem[i] = v; i = i + 1; end
    endtask
    task p16(input [15:0] v);
        begin mem[i] = v[7:0]; mem[i + 1] = v[15:8]; i = i + 2; end
    endtask

    initial begin
        fail = 0;
        for (i = 0; i < 32768; i = i + 1) mem[i] = 8'h00;
        mem[0] = 8'hc3; mem[1] = 8'h00; mem[2] = 8'h01; // reset -> 0100
        i = 16'h0100;
        p8(8'h31); p16(16'h7000);          // LD SP,7000
        p8(8'h3e); p8(8'h12);              // LD A,12
        p8(8'h06); p8(8'h34);              // LD B,34
        p8(8'h80);                         // ADD A,B
        p8(8'h32); p16(16'h1000);          // LD (1000),A
        p8(8'h21); p16(16'h1000);          // LD HL,1000
        p8(8'h7e);                         // LD A,(HL)
        p8(8'h3c);                         // INC A
        p8(8'h32); p16(16'h1001);          // LD (1001),A
        p8(8'hcd); p16(16'h0200);          // CALL 0200
        p8(8'h32); p16(16'h1002);          // LD (1002),A
        p8(8'h76);                         // HALT
        mem[16'h0200] = 8'h78;             // LD A,B
        mem[16'h0201] = 8'hc9;             // RET

        repeat (6) @(posedge clk_bus);
        reset_n = 1;
        cycles = 0;
        while (halt_n && cycles < 20000) begin
            @(posedge clk_core);
            cycles = cycles + 1;
        end
        if (halt_n) $display("TIMEOUT pc=%04x", dut.u_front.pc);
        check("async bus memory write 1000/1001",
              mem[16'h1000] == 8'h46 && mem[16'h1001] == 8'h47);
        check("async bus call/ret result 1002", mem[16'h1002] == 8'h34);
        check("async bus halted", !halt_n);
        check("async bus SP restored", {dut.u_exec.rf[21], dut.u_exec.rf[20]} == 16'h7000);
        $display("fail=%0d core_cycles=%0d", fail, cycles);
        $finish;
    end
endmodule
