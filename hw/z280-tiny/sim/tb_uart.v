`timescale 1ns/1ps
module tb;
    reg clk = 0;
    reg reset_n = 0;
    reg wait_n = 1;
    reg int_n = 1;
    reg nmi_n = 1;
    reg [7:0] di;
    reg uart_rx = 1'b1;
    wire uart_tx;
    wire [7:0] do_;
    wire [23:0] pa;
    wire [15:0] a;
    wire m1_n, mreq_n, iorq_n, rd_n, wr_n, rfsh_n, halt_n, busak_n;

    reg [7:0] mem [0:32767];
    integer at, fail, cycles, k;
    reg [7:0] bits;

    // C/T1 timer mode with time constant 2 gives a UART clock pulse
    // every 8 core clocks; UART x16 is therefore 128 clocks per bit.
    localparam integer BITCLKS = 128;

    z280_tiny dut (
        .reset_n(reset_n), .clk_bus(clk), .clk_core(clk), .wait_n(wait_n),
        .int_n(int_n), .nmi_n(nmi_n), .busrq_n(1'b1), .rdy_n(4'b1111),
        .m1_n(m1_n), .mreq_n(mreq_n), .iorq_n(iorq_n),
        .rd_n(rd_n), .wr_n(wr_n), .rfsh_n(rfsh_n),
        .halt_n(halt_n), .busak_n(busak_n),
        .a(a), .pa(pa), .di(di), .do_o(do_),
        .uart_rx(uart_rx), .uart_tx(uart_tx),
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
        begin
            for (k = 0; k < 32768; k = k + 1) mem[k] = 8'h00;
            mem[0] = 8'hc3; mem[1] = 8'h00; mem[2] = 8'h01; // JP 0100
        end
    endtask

    task do_reset;
        begin
            reset_n = 0; int_n = 1; nmi_n = 1; wait_n = 1; uart_rx = 1;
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
    task ld_hl(input [15:0] v); begin p8(8'h21); p16(v); end endtask
    task ld_bc(input [15:0] v); begin p8(8'h01); p16(v); end endtask
    task ld_c(input [7:0] v); begin p8(8'h0e); p8(v); end endtask
    task ldctl_wr(input [7:0] cr);
        begin ld_c(cr); p8(8'hed); p8(8'h6e); end
    endtask
    task setup_iop(input [7:0] page);
        begin ld_hl({8'h00, page}); ldctl_wr(8'h08); end
    endtask
    task setup_itv(input [15:0] itv);
        begin ld_hl(itv); ldctl_wr(8'h06); end
    endtask
    task outb(input [7:0] port, input [7:0] v);
        begin p8(8'h3e); p8(v); p8(8'hd3); p8(port); end
    endtask
    task inb(input [7:0] port);
        begin p8(8'hdb); p8(port); end
    endtask
    task st_a(input [15:0] ad);
        begin p8(8'h32); p16(ad); end
    endtask
    task outw(input [7:0] port, input [15:0] v);
        begin ld_hl(v); ld_c(port); p8(8'hed); p8(8'hbf); end
    endtask
    task inw(input [7:0] port, input [15:0] ad);
        begin ld_c(port); p8(8'hed); p8(8'hb7); p8(8'h22); p16(ad); end
    endtask
    task set_timer(input [15:0] tc);
        begin
            ld_bc(16'h00ea);
            outw(8'hea, tc);
            outb(8'he8, 8'h88);        // continuous timer output
            outb(8'he9, 8'he0);        // EN + GT + TR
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
                $display("TIMEOUT pc=%04x", dut.u_front.pc);
                fail = fail + 1;
            end
        end
    endtask

    initial begin
        fail = 0;

        // ------------------------------------------------------
        // 1. Reset register values, C/T1 programming and readback
        // ------------------------------------------------------
        clear_mem();
        at = 16'h0100;
        setup_iop(8'hfe);
        inb(8'h12); st_a(16'h2300);     // Tx status reset: BE=1
        inb(8'h14); st_a(16'h2301);     // Rx status reset: 0
        inb(8'h10); st_a(16'h2302);     // UART config reset: 0
        outb(8'he8, 8'h88);
        inb(8'he8); st_a(16'h2303);     // C/T1 config readback
        outw(8'hea, 16'h0002);          // time constant
        inw(8'hea, 16'h2304);           // time constant readback
        outb(8'he9, 8'he0);
        inb(8'he9); st_a(16'h2306);     // C/T1 command/status
        inw(8'heb, 16'h2308);           // count-time
        p8(8'h76);
        do_reset();
        run_halt(8000);
        check("UART Tx status reset BE=1", mem[16'h2300] == 8'h01);
        check("UART Rx status reset 0", mem[16'h2301] == 8'h00);
        check("UART config reset 0", mem[16'h2302] == 8'h00);
        check("C/T1 config readback", mem[16'h2303] == 8'h88);
        check("C/T1 time constant word readback",
              {mem[16'h2305], mem[16'h2304]} == 16'h0002);
        check("C/T1 command/status",
              (mem[16'h2306] & 8'hf8) == 8'hf8);
        check("C/T1 count-time readback nonzero",
              {mem[16'h2309], mem[16'h2308]} != 16'hffff);

        // ------------------------------------------------------
        // 2. UART loopback: transmit and receive a byte
        // ------------------------------------------------------
        clear_mem();
        at = 16'h0100;
        setup_iop(8'hfe);
        set_timer(16'h0002);
        outb(8'h10, 8'hcb);             // 8N1, CS=1, x16, loopback
        outb(8'h12, 8'h80);             // Tx enable
        outb(8'h14, 8'h80);             // Rx enable
        outb(8'h18, 8'h55);             // write transmit byte
        // Wait for transmitter buffer empty (BE bit 0).
        p8(8'hdb); p8(8'h12);
        p8(8'he6); p8(8'h01);
        p8(8'h28); p8(8'hfa);           // JR Z, back to IN
        // Wait for receiver character available (CA bit 4).
        p8(8'hdb); p8(8'h14);
        p8(8'he6); p8(8'h10);
        p8(8'h28); p8(8'hfa);
        inb(8'h16); st_a(16'h2300);
        inb(8'h14); st_a(16'h2301);
        p8(8'h76);
        do_reset();
        run_halt(20000);
        check("UART loopback received 55", mem[16'h2300] == 8'h55);
        check("UART read clears CA and no errors",
              (mem[16'h2301] & 8'h1f) == 8'h00);

        // ------------------------------------------------------
        // 3. External Rx pin receives a byte
        // ------------------------------------------------------
        clear_mem();
        at = 16'h0100;
        setup_iop(8'hfe);
        set_timer(16'h0002);
        outb(8'h10, 8'hca);             // 8N1, CS=1, x16, no loopback
        outb(8'h12, 8'h80);
        outb(8'h14, 8'h80);
        p8(8'hdb); p8(8'h14);
        p8(8'he6); p8(8'h10);
        p8(8'h28); p8(8'hfa);
        inb(8'h16); st_a(16'h2300);
        inb(8'h14); st_a(16'h2301);
        p8(8'h76);
        do_reset();
        wait (dut.u_uart.uart_cfg == 8'hca && dut.u_uart.rx_en);
        repeat (BITCLKS) @(posedge clk);
        // Start bit, 0xa3 LSB first, stop bit.
        uart_rx = 0; repeat (BITCLKS) @(posedge clk);
        bits = 8'ha3;
        for (k = 0; k < 8; k = k + 1) begin
            uart_rx = bits[k];
            repeat (BITCLKS) @(posedge clk);
        end
        uart_rx = 1;
        repeat (BITCLKS) @(posedge clk);
        cycles = 0;
        while (halt_n && cycles < 8000) begin
            @(posedge clk); cycles = cycles + 1;
        end
        check("UART external Rx received a3", mem[16'h2300] == 8'ha3);
        check("UART external Rx no framing/parity error",
              (mem[16'h2301] & 8'h1f) == 8'h00);

        // ------------------------------------------------------
        // 4. Transmit pin emits 8N1 at the programmed rate
        // ------------------------------------------------------
        clear_mem();
        at = 16'h0100;
        setup_iop(8'hfe);
        set_timer(16'h0002);
        outb(8'h10, 8'hca);
        outb(8'h12, 8'h80);
        outb(8'h14, 8'h80);
        outb(8'h18, 8'ha6);
        p8(8'h76);                      // HALT
        do_reset();
        @(negedge uart_tx);
        repeat (BITCLKS/2) @(posedge clk);
        check("UART Tx start bit", uart_tx == 1'b0);
        bits = 8'ha6;
        for (k = 0; k < 8; k = k + 1) begin
            repeat (BITCLKS) @(posedge clk);
            if (uart_tx !== bits[k]) begin
                $display("FAIL UART Tx bit %0d = %b exp %b", k, uart_tx, bits[k]);
                fail = fail + 1;
            end
        end
        repeat (BITCLKS) @(posedge clk);
        check("UART Tx stop bit", uart_tx == 1'b1);

        // ------------------------------------------------------
        // 5. UART receiver interrupt: mode-3 vector 34h, reason 0034,
        //    RETIL restores the interrupted context
        // ------------------------------------------------------
        clear_mem();
        // ITV table at physical 0x6000; Rx vector offset 0x34.
        mem[16'h6034] = 8'h00; mem[16'h6035] = 8'h00; // new MSR
        mem[16'h6036] = 8'h00; mem[16'h6037] = 8'h05; // handler 0500
        at = 16'h0500;
        p8(8'he1);                      // POP HL: reason
        p8(8'h22); p16(16'h2400);       // LD (2400),HL
        p8(8'hdb); p8(8'h16);           // IN A,(16h): read data, clear CA
        st_a(16'h2402);
        p8(8'hed); p8(8'h55);           // RETIL
        at = 16'h0100;
        p8(8'h31); p16(16'h7000);       // LD SP,7000
        setup_iop(8'hfe);
        setup_itv(16'h0060);
        set_timer(16'h0002);
        outb(8'h10, 8'hcb);             // loopback 8N1
        outb(8'h12, 8'h80);             // Tx enable, IE off
        outb(8'h14, 8'hc0);             // Rx enable + IE
        ld_hl(16'h0008); ldctl_wr(8'h00); // MSR E3 = UART Rx group
        outb(8'h18, 8'h5a);
        p8(8'h76);
        do_reset();
        cycles = 0;
        while (mem[16'h2400] != 8'h34 && cycles < 20000) begin
            @(posedge clk); cycles = cycles + 1;
        end
        repeat (200) @(posedge clk);
        check("UART Rx interrupt vector/reason",
              {mem[16'h2401], mem[16'h2400]} == 16'h0034);
        check("UART Rx interrupt handler read data", mem[16'h2402] == 8'h5a);
        cycles = 0;
        while (halt_n && cycles < 5000) begin
            @(posedge clk); cycles = cycles + 1;
        end
        check("UART Rx interrupt RETIL restored SP",
              {dut.u_exec.rf[21], dut.u_exec.rf[20]} == 16'h7000);

        $display("fail=%0d", fail);
        if (fail == 0)
            $display("PASS");
        $finish;
    end
endmodule
