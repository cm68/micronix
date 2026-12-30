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
        if (!mreq_n && !rd_n && pa[23:16] == 8'h00 && pa[15:15] == 1'b0)
            di = mem[pa[14:0]];
    end

    always @(posedge clk) begin
        if (!mreq_n && !wr_n && pa[23:16] == 8'h00 && pa[15:15] == 1'b0)
            mem[pa[14:0]] <= do_;
    end

    task check(input [255:0] what, input ok);
        begin
            if (!ok) begin
                $display("FAIL %0s", what);
                fail = fail + 1;
            end else
                $display("ok   %0s", what);
        end
    endtask

    initial begin
        for (i = 0; i < 32768; i = i + 1) mem[i] = 8'h00;

        // 0000: LD SP,8000
        mem[16'h0000] = 8'h31; mem[16'h0001] = 8'h00; mem[16'h0002] = 8'h80;
        // 0003: LD A,12 ; LD B,34 ; ADD A,B
        mem[16'h0003] = 8'h3e; mem[16'h0004] = 8'h12;
        mem[16'h0005] = 8'h06; mem[16'h0006] = 8'h34;
        mem[16'h0007] = 8'h80;
        // 0008: LD (1000),A ; LD HL,1000 ; LD A,(HL) ; INC A
        mem[16'h0008] = 8'h32; mem[16'h0009] = 8'h00; mem[16'h000a] = 8'h10;
        mem[16'h000b] = 8'h21; mem[16'h000c] = 8'h00; mem[16'h000d] = 8'h10;
        mem[16'h000e] = 8'h7e;
        mem[16'h000f] = 8'h3c;
        // 0010: LD B,A ; LD A,00 ; CALL 0200
        mem[16'h0010] = 8'h47;
        mem[16'h0011] = 8'h3e; mem[16'h0012] = 8'h00;
        mem[16'h0013] = 8'hcd; mem[16'h0014] = 8'h00; mem[16'h0015] = 8'h02;
        // 0016: LD (1001),A ; PUSH HL ; POP DE ; LD A,E ; LD (1002),A
        mem[16'h0016] = 8'h32; mem[16'h0017] = 8'h01; mem[16'h0018] = 8'h10;
        mem[16'h0019] = 8'he5;
        mem[16'h001a] = 8'hd1;
        mem[16'h001b] = 8'h7b;
        mem[16'h001c] = 8'h32; mem[16'h001d] = 8'h02; mem[16'h001e] = 8'h10;
        // 001f: HALT
        mem[16'h001f] = 8'h76;

        // subroutine at 0200: LD A,B ; RET
        mem[16'h0200] = 8'h78;
        mem[16'h0201] = 8'hc9;

        repeat (5) @(posedge clk);
        reset_n = 1;

        i = 0;
        while (halt_n && i < 2000) begin
            @(posedge clk);
            i = i + 1;
        end
        if (halt_n) begin
            $display("TIMEOUT pc=%04x fs=%0d freq=%b bvalid=%b es=%0d upc=%0d uop=%0d bstate=%0d",
                dut.u_front.pc, dut.u_front.state, dut.f_req,
                dut.b_valid, dut.u_exec.state, dut.u_exec.upc,
                dut.u_exec.uop, dut.bstate);
            fail = fail + 1;
        end

        check("memory result 0x1000 = 46", mem[16'h1000] == 8'h46);
        check("memory result 0x1001 = 47", mem[16'h1001] == 8'h47);
        check("memory result 0x1002 = 00", mem[16'h1002] == 8'h00);
        check("SP after call/pop", {dut.u_exec.rf[21], dut.u_exec.rf[20]} == 16'h8000);
        check("A final", dut.u_exec.rf[7] == 8'h00);
        check("DE=HL", {dut.u_exec.rf[3], dut.u_exec.rf[2]} == 16'h1000);

        $display("fail=%0d cycles=%0d", fail, i);
        $finish;
    end
endmodule
