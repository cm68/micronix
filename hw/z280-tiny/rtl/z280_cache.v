// z280_cache.v - Z280-compatible 256-byte on-chip cache (fast parallel lookup)
//
// 16 fully associative lines x 16 bytes, 20-bit physical tags (A23:A4).
// All 16 tags are held in flip-flops and compared in parallel in one
// cycle.  Data bytes live in one 256 x 8 M9K and per-line byte-valid
// masks in one 16 x 16 M9K.  Cache read hits complete in two core clocks
// (lookup + data read) without an external bus cycle.  Cacheable data
// writes use a single-entry write buffer so write-through cycles drain in
// the background while execution continues; another write, or an external
// bus access, stalls until that write has drained.

`default_nettype none

module z280_cache_dram8 (
    input  wire        clk,
    input  wire        we,
    input  wire [7:0]  addr,
    input  wire [7:0]  wd,
    output wire [7:0]  q
);
`ifdef __ICARUS__
    reg [7:0] mem [0:255];
    reg [7:0] qr;
    integer ii;
    initial begin
        for (ii = 0; ii < 256; ii = ii + 1)
            mem[ii] = 8'h00;
        qr = 8'h00;
    end
    always @(posedge clk) begin
        if (we) mem[addr] <= wd;
        qr <= mem[addr];
    end
    assign q = qr;
`else
    altsyncram #(
        .operation_mode("SINGLE_PORT"),
        .width_a(8), .widthad_a(8), .numwords_a(256),
        .outdata_reg_a("UNREGISTERED"),
        .intended_device_family("Cyclone IV E"),
        .lpm_type("altsyncram"),
        .read_during_write_mode_mixed_ports("OLD_DATA")
    ) u_ram (
        .clock0(clk), .address_a(addr), .data_a(wd),
        .wren_a(we), .q_a(q)
    );
`endif
endmodule

module z280_cache_valid16 (
    input  wire        clk,
    input  wire        we,
    input  wire [3:0]  addr,
    input  wire [15:0] wd,
    output wire [15:0] q
);
`ifdef __ICARUS__
    reg [15:0] mem [0:15];
    reg [15:0] qr;
    integer ii;
    initial begin
        for (ii = 0; ii < 16; ii = ii + 1)
            mem[ii] = 16'h0000;
        qr = 16'h0000;
    end
    always @(posedge clk) begin
        if (we) mem[addr] <= wd;
        qr <= mem[addr];
    end
    assign q = qr;
`else
    altsyncram #(
        .operation_mode("SINGLE_PORT"),
        .width_a(16), .widthad_a(4), .numwords_a(16),
        .outdata_reg_a("UNREGISTERED"),
        .intended_device_family("Cyclone IV E"),
        .lpm_type("altsyncram"),
        .read_during_write_mode_mixed_ports("OLD_DATA")
    ) u_ram (
        .clock0(clk), .address_a(addr), .data_a(wd),
        .wren_a(we), .q_a(q)
    );
`endif
endmodule

module z280_cache (
    input  wire        clk,
    input  wire        reset_n,
    input  wire [7:0]  ccr,
    input  wire        purge,
    input  wire        dma_busy,

    input  wire        f_req,
    input  wire [23:0] fetch_pa,
    input  wire        fetch_cacheable,
    input  wire        fetch_nocache,
    output wire        f_done,
    output wire [7:0]  f_rdata,

    input  wire        x_req,
    input  wire        x_we,
    input  wire        x_io,
    input  wire        x_inta,
    input  wire        x_word,
    input  wire [23:0] x_pa,
    input  wire [7:0]  x_wdata,
    input  wire        data_cacheable,
    input  wire        data_nocache,
    output wire        x_done,
    output wire [7:0]  x_rdata,

    output wire        cb_req,
    output wire        cb_we,
    output wire        cb_io,
    output wire        cb_m1n,
    output wire [23:0] cb_pa,
    output wire [7:0]  cb_wdata,
    input  wire        cb_done,
    input  wire [7:0]  cb_rdata
);

    localparam [2:0]
        C_IDLE  = 3'd0,
        C_LOOK  = 3'd1,
        C_CHECK = 3'd2,
        C_BUS   = 3'd3,
        C_FILL  = 3'd4,
        C_DONE  = 3'd5,
        C_WAIT  = 3'd6;

    reg [2:0] state;
    reg       req_fetch;
    reg       req_direct;
    reg       req_inta_word;  // INTA word request: 3-byte 8080-mode INTA
    reg [1:0] inta_phase;     // 0=0xCD, 1=vector low, 2=high discarded
    reg [7:0] result_data;

    // Single-entry write-through buffer and background drain engine.
    localparam [1:0] D_IDLE = 2'd0, D_REQ = 2'd1, D_GAP = 2'd2;
    reg [1:0]  dstate;
    reg        wb_valid;
    reg [23:0] wb_pa;
    reg [7:0]  wb_data;
    wire       wb_busy = (dstate != D_IDLE);

    // Background 8-byte instruction burst prefetch engine.
    localparam [2:0]
        P_IDLE = 3'd0, P_REQ = 3'd1, P_GAP = 3'd2, P_WR = 3'd3;
    reg [2:0]  pstate;
    reg [7:0]  pf_mask;       // remaining byte offsets in the 8-byte block
    reg        pf_alive;      // target line still exists (not evicted/purged)
    reg [20:0] pf_block;      // physical address A23:A3 (includes half bit A3)
    reg [3:0]  pf_line;
    reg [2:0]  pf_cur_off;    // offset currently being fetched
    reg [2:0]  pf_scan;       // next sequential offset to try first
    reg [7:0]  pf_byte;
    reg [15:0] pf_vmask;      // shadow valid mask for pf_line
    reg        pf_cancel;
    wire       bus_ready = !wb_valid && !wb_busy && (pstate == P_IDLE);

    function [2:0] pick_off;
        input [7:0] mask;
        input [2:0] start;
        integer t;
        reg [2:0] idx;
        reg found;
        begin
            pick_off = 3'd0;
            found = 1'b0;
            for (t = 0; t < 8; t = t + 1) begin
                idx = start + t[2:0];
                if (!found && mask[idx]) begin
                    pick_off = idx;
                    found = 1'b1;
                end
            end
        end
    endfunction
    wire [2:0] pf_next_off = pick_off(pf_mask, pf_scan);

    wire [23:0] cur_pa = req_fetch ? fetch_pa : x_pa;
    wire [19:0] cur_tag = cur_pa[23:4];
    wire [3:0]  cur_off = cur_pa[3:0];

    // ------------------------------------------------------------------
    // Parallel tag store: all 16 x 20-bit tags live in flip-flops so
    // every comparison happens in the lookup cycle without M9K blocks.
    // ------------------------------------------------------------------
    reg  [15:0] line_en;
    reg  [19:0] tag_mem [0:15];
    reg  [3:0]  lru_ord_arr [0:15];

    wire [15:0] tag_match;
    wire        fill_alloc;

    genvar gl;
    generate
        for (gl = 0; gl < 16; gl = gl + 1) begin : g_cmp
            assign tag_match[gl] = line_en[gl] &&
                                   (tag_mem[gl] == cur_tag);
        end
    endgenerate

    wire [3:0] hit_line = {
        |(tag_match & 16'hFF00),
        |(tag_match & 16'hF0F0),
        |(tag_match & 16'hCCCC),
        |(tag_match & 16'hAAAA)
    };
    wire tag_any = |tag_match;
    wire line_ok = tag_any;

    wire [3:0] alloc_line = lru_line;
    wire [3:0] lru_upd_line;

    // ------------------------------------------------------------------
    // Exact LRU order array: lru_ord_arr[0] is least recently used.
    // ------------------------------------------------------------------
    reg [3:0] lru_line;
    reg [3:0] lru_pos;
    integer k;
    always @* begin
        lru_line = lru_ord_arr[0];
        lru_pos = 4'd0;
        for (k = 0; k < 16; k = k + 1)
            if (lru_ord_arr[k] == lru_upd_line) lru_pos = k;
    end

    wire fixed = ccr[7];
    wire fetch_en = !ccr[6] && fetch_cacheable && !fetch_nocache;
    wire data_rd_en = !ccr[5] && data_cacheable && !data_nocache;
    wire write_cache_en = !ccr[5] && data_cacheable && !data_nocache;
    wire read_en = req_fetch ? fetch_en : data_rd_en;
    wire wr_lru_en = !ccr[5] && data_cacheable;
    // Z280 CCR: bit 4 = low-memory burst (A23=0), bit 3 = high-memory burst
    wire burst_half_en = cur_pa[23] ? ccr[3] : ccr[4];

    wire [7:0] dram_q;
    wire [15:0] vram_q;
    wire valid_byte = vram_q[cur_off];

    wire is_read = req_fetch || (!x_we && !x_io && !x_inta);
    wire is_write = !req_fetch && x_we && !x_io;
    wire ccheck = (state == C_CHECK);
    wire fixed_wr_hit = ccheck && fixed && is_write && line_ok;
    wire serve_hit = ccheck && is_read && line_ok &&
                     (fixed || (read_en && valid_byte));
    // Cacheable memory writes complete as soon as the buffer is free;
    // if a previous write is still in flight they stall in C_CHECK.
    wire buf_wr_acc = ccheck && !dma_busy && is_write && !fixed &&
                      write_cache_en && !wb_valid;
    wire buf_wr_hit = buf_wr_acc && line_ok;
    wire read_served = ccheck && !dma_busy && serve_hit;
    wire check_done = ccheck && !dma_busy &&
                      (serve_hit || fixed_wr_hit || buf_wr_acc);

    wire fill_read = req_fetch || !x_we;
    wire fill_write = !req_fetch && x_we;
    wire fill_mode = (state == C_FILL) && !fixed;
    assign fill_alloc = fill_mode && fill_read && !line_ok && read_en;
    wire fill_hit_read = fill_mode && fill_read && line_ok;
    wire fill_hit_write = fill_mode && fill_write && line_ok;
    wire fill_update = fill_hit_read || fill_hit_write;

    // Prefetch the rest of the aligned 8-byte burst block on a cacheable
    // instruction-fetch miss, after the requested byte has been filled.
    wire pf_trigger = req_fetch && fetch_en && burst_half_en &&
                      (fill_alloc || fill_hit_read);
    wire pf_line_ok = pf_alive && line_en[pf_line];
    wire [3:0] pf_lineoff = {pf_block[0], pf_cur_off};
    wire [15:0] pf_onehot = 16'h0001 << pf_lineoff;
    wire [7:0] pf_bit = 8'h01 << pf_cur_off;
    wire cpu_dram_we = (fixed_wr_hit && !dma_busy) || buf_wr_hit ||
                       fill_alloc || fill_update;
    wire cpu_vram_we = buf_wr_hit || fill_alloc || fill_update;
    // Background prefetch writes only in slots that do not disturb the CPU
    // cache RAM read/write pipeline.
    wire ram_cpu_block = (state == C_LOOK) || (state == C_BUS) ||
                         (state == C_FILL) || cpu_dram_we || cpu_vram_we;
    wire bg_ram_wr = (pstate == P_WR) && pf_line_ok && !ram_cpu_block &&
                     !pf_vmask[pf_lineoff];

    // Data RAM (8 bits) and valid-mask RAM (16 bits per line).  The
    // valid-mask RAM read address is the matched line during lookup and
    // the written line during fill.
    wire dram_we = cpu_dram_we || bg_ram_wr;
    wire [3:0] dram_line = fill_alloc ? alloc_line : hit_line;
    wire [3:0] dram_off = cur_off;
    wire [7:0] dram_wdata = bg_ram_wr ? pf_byte :
                            (fill_read ? result_data : x_wdata);
    wire [7:0] dram_addr = bg_ram_wr ? {pf_line, pf_lineoff} :
                                       {dram_line, dram_off};

    wire vram_we = cpu_vram_we || bg_ram_wr;
    wire [3:0] vram_line = fill_alloc ? alloc_line : hit_line;
    wire [3:0] vram_addr = bg_ram_wr ? pf_line :
                           ((state == C_FILL) ? vram_line : hit_line);
    wire [15:0] byte_onehot = 16'h0001 << cur_off;
    wire [15:0] cpu_vram_wdata = fill_alloc ? byte_onehot :
                                 (vram_q | byte_onehot);
    wire [15:0] vram_wdata = bg_ram_wr ? (pf_vmask | pf_onehot) :
                                          cpu_vram_wdata;

    z280_cache_dram8 u_dram (
        .clk(clk), .we(dram_we), .addr(dram_addr),
        .wd(dram_wdata), .q(dram_q)
    );
    z280_cache_valid16 u_vram (
        .clk(clk), .we(vram_we), .addr(vram_addr),
        .wd(vram_wdata), .q(vram_q)
    );

    // LRU and line state updates
    wire lru_upd = (read_served && !fixed && read_en) ||
                   (buf_wr_hit && wr_lru_en) ||
                   fill_alloc || (fill_hit_read && read_en) ||
                   (fill_hit_write && wr_lru_en);
    assign lru_upd_line = fill_alloc ? alloc_line : hit_line;

    wire cpu_bus = (state == C_BUS);
    wire wb_bus = (dstate == D_REQ);
    wire pf_bus = (pstate == P_REQ);
    assign cb_req = cpu_bus || wb_bus || pf_bus;
    assign cb_we = cpu_bus ? (req_fetch ? 1'b0 : x_we) : wb_bus;
    assign cb_io = cpu_bus ? (req_direct ? x_io : 1'b0) : 1'b0;
    assign cb_pa = cpu_bus ? cur_pa : wb_bus ? wb_pa : {pf_block, pf_cur_off};
    assign cb_wdata = cpu_bus ? x_wdata : wb_bus ? wb_data : 8'h00;
    assign cb_m1n = cpu_bus ?
                    (req_fetch ? 1'b0 :
                     ((req_direct && x_inta) ? 1'b0 : 1'b1)) : wb_bus;

    wire cpu_miss_now = ccheck && !dma_busy &&
                        !(serve_hit || fixed_wr_hit || buf_wr_acc) &&
                        !(is_write && !fixed && write_cache_en);
    wire cpu_direct_now = (state == C_IDLE) && x_req && (x_io || x_inta);
    wire cpu_bus_need = (state == C_WAIT) || (state == C_BUS) ||
                        cpu_miss_now || cpu_direct_now ||
                        (req_direct && req_inta_word && inta_phase != 2'd0);

    // An INTA word request is split into three byte-wide INTA cycles for
    // an 8080-mode 8259 (0xCD, low/vector, high): discard the first 0xCD,
    // capture the second as the aligned vector byte, and discard the
    // third.  The gap state C_DONE drops cb_req between external cycles
    // so the bus bridge sees three separate M1+IORQ+RD transactions.
    wire done_allow = check_done ||
                      ((state == C_DONE) && !dma_busy &&
                       !(req_direct && req_inta_word && inta_phase != 2'd0));
    wire [7:0] done_data = (state == C_CHECK) ? dram_q : result_data;
    assign f_done = done_allow && req_fetch;
    assign x_done = done_allow && !req_fetch;
    assign f_rdata = done_data;
    assign x_rdata = done_data;

    integer m;
    always @(posedge clk) begin
        if (!reset_n) begin
            state <= C_IDLE;
            req_fetch <= 1'b0;
            req_direct <= 1'b0;
            req_inta_word <= 1'b0;
            inta_phase <= 2'd0;
            result_data <= 8'h00;
            line_en <= 16'h0000;
            for (m = 0; m < 16; m = m + 1)
                lru_ord_arr[m] <= m[3:0];
        end else begin
            case (state)
            C_IDLE: begin
                if (!dma_busy) begin
                    if (x_req) begin
                        req_fetch <= 1'b0;
                        if (x_io || x_inta) begin
                            req_direct <= 1'b1;
                            req_inta_word <= x_inta && x_word;
                            inta_phase <= 2'd0;
                            state <= bus_ready ? C_BUS : C_WAIT;
                        end else begin
                            req_direct <= 1'b0;
                            req_inta_word <= 1'b0;
                            state <= C_LOOK;
                        end
                    end else if (f_req) begin
                        req_fetch <= 1'b1;
                        req_direct <= 1'b0;
                        state <= C_LOOK;
                    end
                end
            end

            C_LOOK: begin
                state <= C_CHECK;
            end

            C_CHECK: begin
                if (!dma_busy) begin
                    if (serve_hit || fixed_wr_hit || buf_wr_acc) begin
                        result_data <= dram_q;
                        state <= C_IDLE;
                    end else if (is_write && !fixed && write_cache_en) begin
                        // A previous write is still in flight; block.
                        state <= C_CHECK;
                    end else if (bus_ready) begin
                        state <= C_BUS;
                    end else begin
                        state <= C_WAIT;
                    end
                end
            end

            C_WAIT: begin
                if (!dma_busy && bus_ready)
                    state <= req_direct ? C_BUS : C_LOOK;
            end

            C_BUS: begin
                if (cb_done) begin
                    if (req_direct && req_inta_word) begin
                        if (inta_phase == 2'd0) begin
                            // 0xCD lead-in: discard, gap, issue vector byte.
                            inta_phase <= 2'd1;
                            state <= C_DONE;
                        end else if (inta_phase == 2'd1) begin
                            // Aligned vector byte: capture for the CPU,
                            // gap, then consume the third high byte.
                            result_data <= cb_rdata;
                            inta_phase <= 2'd2;
                            state <= C_DONE;
                        end else begin
                            // Third byte: discard, complete the request.
                            inta_phase <= 2'd0;
                            state <= C_DONE;
                        end
                    end else begin
                        result_data <= cb_rdata;
                        if (req_direct)
                            state <= C_DONE;
                        else
                            state <= C_FILL;
                    end
                end
            end

            C_FILL: begin
                state <= C_DONE;
            end

            C_DONE: begin
                if (!dma_busy) begin
                    if (req_direct && req_inta_word && inta_phase != 2'd0)
                        state <= bus_ready ? C_BUS : C_WAIT;
                    else
                        state <= C_IDLE;
                end
            end

            default: state <= C_IDLE;
            endcase

            if (lru_upd) begin
                for (m = 0; m < 15; m = m + 1) begin
                    if (m >= lru_pos)
                        lru_ord_arr[m] <= lru_ord_arr[m+1];
                end
                lru_ord_arr[15] <= lru_upd_line;
            end

            if (fill_alloc) begin
                tag_mem[alloc_line] <= cur_tag;
                line_en[alloc_line] <= 1'b1;
            end
            if (purge && !fixed)
                line_en <= 16'h0000;
        end
    end

    // Background write-through drain: hold the external bus until done,
    // then leave one gap cycle so the CDC bridge can drop cb_req.
    always @(posedge clk) begin
        if (!reset_n) begin
            dstate <= D_IDLE;
            wb_valid <= 1'b0;
            wb_pa <= 24'd0;
            wb_data <= 8'h00;
        end else begin
            if (buf_wr_acc) begin
                wb_valid <= 1'b1;
                wb_pa <= cur_pa;
                wb_data <= x_wdata;
            end
            case (dstate)
            D_IDLE: begin
                if (wb_valid && !dma_busy && (state != C_BUS) &&
                    (pstate == P_IDLE))
                    dstate <= D_REQ;
            end
            D_REQ: begin
                if (cb_done) begin
                    wb_valid <= 1'b0;
                    dstate <= D_GAP;
                end
            end
            D_GAP: dstate <= D_IDLE;
            default: dstate <= D_IDLE;
            endcase
        end
    end

    // Background instruction burst prefetch: fetch the first requested
    // byte normally, then stream the rest of the aligned 8-byte burst block
    // one byte at a time while the CPU executes from cache hits.  The
    // engine yields the bus to CPU misses and draining writes.
    always @(posedge clk) begin
        if (!reset_n) begin
            pstate <= P_IDLE;
            pf_mask <= 8'h00;
            pf_alive <= 1'b0;
            pf_block <= 21'd0;
            pf_line <= 4'd0;
            pf_cur_off <= 3'd0;
            pf_scan <= 3'd0;
            pf_byte <= 8'h00;
            pf_vmask <= 16'h0000;
            pf_cancel <= 1'b0;
        end else if (pf_trigger) begin
            pstate <= P_IDLE;
            pf_line <= fill_alloc ? alloc_line : hit_line;
            pf_alive <= 1'b1;
            pf_block <= cur_pa[23:3];
            pf_cur_off <= 3'd0;
            pf_scan <= cur_pa[2:0] + 3'd1;
            pf_mask <= 8'hff & ~(8'h01 << cur_pa[2:0]);
            pf_vmask <= fill_alloc ? byte_onehot :
                                    (vram_q | byte_onehot);
            pf_cancel <= 1'b0;
        end else begin
            // Track CPU valid-mask updates to the line being prefetched so
            // a prefetched byte never overwrites a newer CPU write/fill.
            if (cpu_vram_we && (vram_line == pf_line) &&
                line_en[pf_line] && pf_alive)
                pf_vmask <= cpu_vram_wdata;

            if (purge && !fixed) begin
                pf_alive <= 1'b0;
                pf_mask <= 8'h00;
            end else if (fill_alloc && (alloc_line == pf_line)) begin
                pf_alive <= 1'b0;
                pf_mask <= 8'h00;
            end

            case (pstate)
            P_IDLE: begin
                if (pf_mask != 8'h00 && !pf_line_ok) begin
                    pf_mask <= 8'h00;
                    pf_alive <= 1'b0;
                    pf_cancel <= 1'b1;
                end else if (pf_mask != 8'h00 && !pf_cancel &&
                             !cpu_bus_need && !wb_valid && !wb_busy &&
                             !dma_busy && !buf_wr_acc &&
                             (state != C_FILL) && (state != C_LOOK) &&
                             !(purge && !fixed)) begin
                    pf_cur_off <= pf_next_off;
                    pstate <= P_REQ;
                end
            end

            P_REQ: begin
                if (cb_done) begin
                    pf_byte <= cb_rdata;
                    pstate <= P_GAP;
                end
            end

            P_GAP: begin
                pstate <= P_WR;
            end

            P_WR: begin
                if (!pf_line_ok || purge) begin
                    pf_mask <= 8'h00;
                    pf_alive <= 1'b0;
                    pf_cancel <= 1'b1;
                    pstate <= P_IDLE;
                end else if (cpu_vram_we && (vram_line == pf_line)) begin
                    // CPU just updated the line; keep waiting with the
                    // updated shadow mask.
                    pstate <= P_WR;
                end else if (ram_cpu_block) begin
                    pstate <= P_WR;
                end else if (pf_vmask[pf_lineoff]) begin
                    // Byte was already filled by CPU; don't overwrite it.
                    pf_mask <= pf_mask & ~pf_bit;
                    pf_scan <= pf_cur_off + 3'd1;
                    pstate <= P_IDLE;
                end else begin
                    pf_vmask <= pf_vmask | pf_onehot;
                    pf_mask <= pf_mask & ~pf_bit;
                    pf_scan <= pf_cur_off + 3'd1;
                    pstate <= P_IDLE;
                end
            end

            default: pstate <= P_IDLE;
            endcase

        end
    end

endmodule
