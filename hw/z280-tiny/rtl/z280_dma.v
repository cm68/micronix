// z280_dma.v - on-chip four-channel DMA controller (Z280 compatible)
//
// The CPU-visible DMA register file lives in a small dual-port block RAM
// (256 x 16, only ports 00h..1Fh used) in I/O page FFh.  One port serves
// CPU word I/O and reset initialization; the other serves the DMA engine.
// The engine keeps a single active-channel working copy (dst/src/count/
// descriptor) in flip-flops while it owns the bus, writing it back after
// each transfer so the register file stays coherent.
//
// Actual external bus cycles are issued through the core's asynchronous
// master bridge.  Flowthrough transfers perform a source read followed
// by a destination write; flyby channels 0/1 perform one memory cycle
// with DMASTB asserted during an automatic wait state.

`default_nettype none

module z280_dma (
    input  wire        clk,
    input  wire        reset_n,
    output reg         init_done,

    // External DMA ready pins, active low (RDY0..RDY3)
    input  wire [3:0]  rdy_n,
    // Interrupt A / EOP shared input, active low
    input  wire        eop_n,
    // Interrupt request enable bits E6..E0 from MSR
    input  wire [6:0]  msr_en,

    // Internal word-I/O register access (I/O page FFh, low port 00..1F)
    input  wire        cpu_we,
    input  wire [4:0]  cpu_addr,
    input  wire [15:0] cpu_wdata,
    output reg  [15:0] cpu_rdata,

    // Internal interrupt request (always interrupt mode 3)
    output reg         irq_req,
    output reg  [7:0]  irq_vec,

    // Bus master request interface through the core async bridge
    output reg         dm_req,
    output reg         dm_we,
    output reg         dm_io,
    output reg         dm_flyby,
    output reg  [23:0] dm_pa,
    output reg  [7:0]  dm_wdata,
    output reg         dm_lock,
    output wire        eop_claim,
    input  wire        dm_done,
    input  wire [7:0]  dm_rdata
);

    // ------------------------------------------------------------------
    // Register file in dual-port block RAM.  Channels occupy addresses
    // ch*8 + {0:dst[11:0], 1:dst[23:12], 2:src[11:0], 3:src[23:12],
    // 4:count, 5:desc}.  Master control (port 1Fh) is kept in flops.
    // ------------------------------------------------------------------
    (* ramstyle = "M9K" *) reg [15:0] ram [0:255];
    integer init_i;
    initial begin
        for (init_i = 0; init_i < 256; init_i = init_i + 1)
            ram[init_i] = 16'h0000;
    end
    reg [15:0] q_a, q_b;
    reg        we_a, we_b;
    reg [7:0]  addr_a, addr_b;
    reg [15:0] wdata_a, wdata_b;

    always @(posedge clk) begin
        if (we_a) ram[addr_a] <= wdata_a;
        q_a <= ram[addr_a];
    end
    always @(posedge clk) begin
        if (we_b) ram[addr_b] <= wdata_b;
        q_b <= ram[addr_b];
    end

    // Master control bits: D0R/D1T stored only; D2L/D3L link, EOP,
    // SR0(DMA0 bit5), SR1(DMA1 bit6).
    reg [6:0] mc_r;

    // Small shadow of each descriptor's control/status bits, needed for
    // request arbitration and interrupt generation without reading RAM.
    reg [3:0] en_r, ie_r, tc_r, eps_r;

    // Synchronize external ready / EOP pins into the core clock
    reg [3:0] rdy_s1, rdy_s2;
    reg       eop_s1, eop_s2;
    always @(posedge clk) begin
        if (!reset_n) begin
            rdy_s1 <= 4'hf;
            rdy_s2 <= 4'hf;
            eop_s1 <= 1'b1;
            eop_s2 <= 1'b1;
        end else begin
            rdy_s1 <= rdy_n;
            rdy_s2 <= rdy_s1;
            eop_s1 <= eop_n;
            eop_s2 <= eop_s1;
        end
    end

    wire [3:0] rdy_pin = ~rdy_s2;
    wire [3:0] rdy_eff;
    assign rdy_eff[0] = rdy_pin[0] | mc_r[5];  // SR0: software ready DMA0
    assign rdy_eff[1] = rdy_pin[1] | mc_r[6];  // SR1: software ready DMA1
    assign rdy_eff[2] = mc_r[2] ? tc_r[0] : rdy_pin[2]; // D2L -> DMA0 TC
    assign rdy_eff[3] = mc_r[3] ? tc_r[1] : rdy_pin[3]; // D3L -> DMA1 TC

    wire [3:0] ch_req;
    assign ch_req[0] = en_r[0] & rdy_eff[0];
    assign ch_req[1] = en_r[1] & rdy_eff[1];
    assign ch_req[2] = en_r[2] & rdy_eff[2];
    assign ch_req[3] = en_r[3] & rdy_eff[3];
    wire any_req = |ch_req;

    reg [1:0] sel_ch;
    always @* begin
        if (ch_req[0]) sel_ch = 2'd0;
        else if (ch_req[1]) sel_ch = 2'd1;
        else if (ch_req[2]) sel_ch = 2'd2;
        else sel_ch = 2'd3;
    end

    // Interrupts: on-chip peripherals always use vector table offsets
    // and interrupt mode 3.  DMA0..3 map to enable bits E1/E3/E5/E6.
    wire [3:0] ch_irq;
    assign ch_irq[0] = ie_r[0] & (tc_r[0] | eps_r[0]);
    assign ch_irq[1] = ie_r[1] & (tc_r[1] | eps_r[1]);
    assign ch_irq[2] = ie_r[2] & (tc_r[2] | eps_r[2]);
    assign ch_irq[3] = ie_r[3] & (tc_r[3] | eps_r[3]);
    always @* begin
        irq_req = 1'b0;
        irq_vec = 8'h00;
        if (ch_irq[0] && msr_en[1]) begin
            irq_req = 1'b1; irq_vec = 8'h24;
        end else if (ch_irq[1] && msr_en[3]) begin
            irq_req = 1'b1; irq_vec = 8'h28;
        end else if (ch_irq[2] && msr_en[5]) begin
            irq_req = 1'b1; irq_vec = 8'h2c;
        end else if (ch_irq[3] && msr_en[6]) begin
            irq_req = 1'b1; irq_vec = 8'h30;
        end
    end

    // ------------------------------------------------------------------
    // Reset RAM initialization (32 word slots) using port A while the
    // CPU is held in reset by init_done in the top level.
    // ------------------------------------------------------------------
    reg [1:0] init_cnt;

    // Port A write/read address and masked CPU write data
    wire [2:0] cpu_off = cpu_addr[2:0];
    wire       cpu_is_master = (cpu_addr == 5'h1f);
    reg [15:0] cpu_wmask;
    always @* begin
        case (cpu_off)
        3'd0, 3'd2: cpu_wmask = {4'b0000, cpu_wdata[11:0]};
        3'd1, 3'd3: cpu_wmask = {4'b0000, cpu_wdata[15:4]};
        default:    cpu_wmask = cpu_wdata;
        endcase
    end
    always @* begin
        we_a = 1'b0;
        addr_a = 8'h00;
        wdata_a = 16'h0000;
        if (!init_done) begin
            we_a = 1'b1;
            case (init_cnt)
            2'd0: begin addr_a = 8'h00; wdata_a = 16'h0000; end
            2'd1: begin addr_a = 8'h01; wdata_a = 16'h0000; end
            2'd2: begin addr_a = 8'h04; wdata_a = 16'h0100; end
            default: begin addr_a = 8'h05; wdata_a = 16'h0100; end
            endcase
        end else begin
            addr_a = {3'b000, cpu_addr};
            if (cpu_we && !cpu_is_master) begin
                we_a = 1'b1;
                wdata_a = cpu_wmask;
            end
        end
    end

    // CPU read formatting from registered port-A data
    always @* begin
        if (cpu_is_master) begin
            cpu_rdata = 16'hf080 | {9'b0, mc_r};
        end else begin
            case (cpu_off)
            3'd0, 3'd2: cpu_rdata = {4'hf, q_a[11:0]};
            3'd1, 3'd3: cpu_rdata = {q_a[11:0], 4'hf};
            3'd4:       cpu_rdata = q_a;
            3'd5:       cpu_rdata = {en_r[cpu_addr[4:3]], q_a[14:12],
                                     ie_r[cpu_addr[4:3]], q_a[10:5],
                                     tc_r[cpu_addr[4:3]], q_a[3:1],
                                     eps_r[cpu_addr[4:3]]};
            default:    cpu_rdata = 16'h0000;
            endcase
        end
    end

    // ------------------------------------------------------------------
    // Active-channel working copy and FSM
    // ------------------------------------------------------------------
    reg [1:0]  act_ch;
    reg [23:0] w_dst, w_src;
    reg [15:0] w_cnt, w_desc;
    reg [2:0]  ld_idx, wb_idx;
    reg [3:0]  link_idx;
    reg [7:0]  link_lo;
    reg [7:0]  dma_byte;

    wire [23:0] act_dst = w_dst;
    wire [23:0] act_src = w_src;
    wire [15:0] act_cnt = w_cnt;
    wire [15:0] act_desc = w_desc;
    wire [1:0]  act_st = act_desc[10:9];

    function [23:0] addr_step;
        input [23:0] cur;
        input [2:0]  cfg;
        input [1:0]  st;
        reg   [23:0] inc;
        begin
            inc = 24'd1;
            if (st == 2'b01) inc = 24'd2;
            else if (st == 2'b10) inc = 24'd4;
            if (cfg[2]) begin
                if (cfg[1:0] == 2'b00) addr_step = cur + 24'd1;
                else if (cfg[1:0] == 2'b01) addr_step = cur - 24'd1;
                else addr_step = cur;
            end else begin
                if (cfg[1:0] == 2'b00) addr_step = cur + inc;
                else if (cfg[1:0] == 2'b01) addr_step = cur - inc;
                else addr_step = cur;
            end
        end
    endfunction

    wire [23:0] act_src_next = addr_step(act_src, act_desc[14:12], act_st);
    wire [23:0] act_dst_next = addr_step(act_dst, act_desc[3:1],   act_st);

    wire eop_active = mc_r[4] & ~eop_s2;

    reg [15:0] desc_after;
    always @* begin
        desc_after = act_desc;
        if (act_cnt <= 16'd1) begin
            desc_after[4] = 1'b1;
            desc_after[15] = 1'b0;
        end
        if (eop_active) begin
            desc_after[0] = 1'b1;
            desc_after[15] = 1'b0;
        end
    end

    wire act_linked = ((act_ch == 2'd2) && mc_r[2]) ||
                      ((act_ch == 2'd3) && mc_r[3]);
    wire [1:0] master_ch = (act_ch == 2'd2) ? 2'd0 : 2'd1;
    wire [15:0] link_word = {dma_byte, link_lo};

    // FSM states
    localparam [3:0]
        S_IDLE      = 4'd0,
        S_LOAD      = 4'd1,
        S_LOAD_LAST = 4'd2,
        S_START     = 4'd3,
        S_RD_WAIT   = 4'd4,
        S_WR_START  = 4'd5,
        S_WR_WAIT   = 4'd6,
        S_FLY_WAIT  = 4'd7,
        S_UPDATE    = 4'd8,
        S_WB        = 4'd9,
        S_DECIDE    = 4'd10,
        S_WAIT_RDY  = 4'd11,
        S_LINK_WAIT = 4'd12,
        S_LINK_WR   = 4'd13;

    reg [3:0] state;
    assign eop_claim = mc_r[4] &
                       ((state != S_IDLE) | dm_lock | dm_req | any_req);

    // Port B access scheduling for the DMA engine / linked register load
    always @* begin
        we_b = 1'b0;
        addr_b = 8'h00;
        wdata_b = 16'h0000;
        case (state)
        S_LOAD: begin
            addr_b = {3'b000, act_ch, ld_idx};
        end
        S_LINK_WR: begin
            we_b = 1'b1;
            addr_b = {3'b000, master_ch, link_idx[3:1]};
            case (link_idx[3:1])
            3'd0, 3'd2: wdata_b = {4'b0000, link_word[11:0]};
            3'd1, 3'd3: wdata_b = {4'b0000, link_word[15:4]};
            default:    wdata_b = link_word;
            endcase
        end
        S_WB: begin
            we_b = 1'b1;
            addr_b = {3'b000, act_ch, wb_idx};
            case (wb_idx)
            3'd0: wdata_b = {4'b0000, w_dst[11:0]};
            3'd1: wdata_b = {4'b0000, w_dst[23:12]};
            3'd2: wdata_b = {4'b0000, w_src[11:0]};
            3'd3: wdata_b = {4'b0000, w_src[23:12]};
            3'd4: wdata_b = w_cnt;
            default: wdata_b = w_desc;
            endcase
        end
        default: ;
        endcase
    end

    integer i;
    always @(posedge clk) begin
        if (!reset_n) begin
            init_done <= 1'b0;
            init_cnt <= 2'd0;
            state <= S_IDLE;
            dm_req <= 1'b0;
            dm_we <= 1'b0;
            dm_io <= 1'b0;
            dm_flyby <= 1'b0;
            dm_pa <= 24'd0;
            dm_wdata <= 8'h00;
            dm_lock <= 1'b0;
            act_ch <= 2'd0;
            w_dst <= 24'd0;
            w_src <= 24'd0;
            w_cnt <= 16'h0000;
            w_desc <= 16'h0000;
            ld_idx <= 3'd0;
            wb_idx <= 3'd0;
            link_idx <= 4'd0;
            link_lo <= 8'h00;
            dma_byte <= 8'h00;
            mc_r <= 7'h00;
            en_r <= 4'h0;
            ie_r <= 4'h0;
            tc_r <= 4'h0;
            eps_r <= 4'h0;
        end else if (!init_done) begin
            // Install reset values for DMA0 destination/count/descriptor.
            if (init_cnt == 2'd3) begin
                init_done <= 1'b1;
                init_cnt <= 2'd0;
            end else begin
                init_cnt <= init_cnt + 2'd1;
            end
            dm_req <= 1'b0;
            dm_lock <= 1'b0;
            state <= S_IDLE;
        end else begin
            case (state)
            S_IDLE: begin
                dm_req <= 1'b0;
                dm_lock <= 1'b0;
                wb_idx <= 3'd0;
                if (any_req) begin
                    act_ch <= sel_ch;
                    dm_lock <= 1'b1;
                    ld_idx <= 3'd0;
                    state <= S_LOAD;
                end
            end

            S_LOAD: begin
                if (ld_idx != 3'd0) begin
                    case (ld_idx - 3'd1)
                    3'd0: w_dst[11:0]  <= q_b[11:0];
                    3'd1: w_dst[23:12] <= q_b[11:0];
                    3'd2: w_src[11:0]  <= q_b[11:0];
                    3'd3: w_src[23:12] <= q_b[11:0];
                    3'd4: w_cnt        <= q_b;
                    default: ;
                    endcase
                end
                if (ld_idx == 3'd5)
                    state <= S_LOAD_LAST;
                else
                    ld_idx <= ld_idx + 3'd1;
            end

            S_LOAD_LAST: begin
                w_desc <= q_b;
                state <= S_START;
            end

            S_START: begin
                if (!act_desc[15]) begin
                    dm_lock <= 1'b0;
                    state <= S_IDLE;
                end else if (eop_active) begin
                    w_desc <= (act_desc | 16'h0001) & 16'h7fff;
                    en_r[act_ch]  <= 1'b0;
                    eps_r[act_ch] <= 1'b1;
                    state <= S_WB;
                end else if (act_cnt == 16'd0) begin
                    w_desc <= (act_desc | 16'h0010) & 16'h7fff;
                    en_r[act_ch] <= 1'b0;
                    tc_r[act_ch] <= 1'b1;
                    state <= S_WB;
                end else if (act_linked) begin
                    dm_req <= 1'b1;
                    dm_we <= 1'b0;
                    dm_io <= 1'b0;
                    dm_flyby <= 1'b0;
                    dm_pa <= act_src;
                    dm_wdata <= 8'h00;
                    state <= S_LINK_WAIT;
                end else if (act_desc[6] && (act_ch < 2'd2)) begin
                    // Flyby channels 0/1: TYPE 10 write (periph->mem),
                    // TYPE 11 read (mem->periph).
                    dm_req <= 1'b1;
                    dm_flyby <= 1'b1;
                    dm_io <= 1'b0;
                    dm_wdata <= 8'h00;
                    if (act_desc[5]) begin
                        dm_we <= 1'b0;
                        dm_pa <= act_src;
                    end else begin
                        dm_we <= 1'b1;
                        dm_pa <= act_dst;
                    end
                    state <= S_FLY_WAIT;
                end else begin
                    dm_req <= 1'b1;
                    dm_we <= 1'b0;
                    dm_io <= act_desc[14];
                    dm_flyby <= 1'b0;
                    dm_pa <= act_src;
                    dm_wdata <= 8'h00;
                    state <= S_RD_WAIT;
                end
            end

            S_RD_WAIT: begin
                if (dm_done) begin
                    dm_req <= 1'b0;
                    if (eop_active) begin
                        w_desc <= (act_desc | 16'h0001) & 16'h7fff;
                        en_r[act_ch]  <= 1'b0;
                        eps_r[act_ch] <= 1'b1;
                        state <= S_WB;
                    end else begin
                        dma_byte <= dm_rdata;
                        state <= S_WR_START;
                    end
                end
            end

            S_LINK_WAIT: begin
                if (dm_done) begin
                    dm_req <= 1'b0;
                    if (eop_active) begin
                        w_desc <= (act_desc | 16'h0001) & 16'h7fff;
                        en_r[act_ch]  <= 1'b0;
                        eps_r[act_ch] <= 1'b1;
                        state <= S_WB;
                    end else if (!link_idx[0]) begin
                        link_lo <= dm_rdata;
                        link_idx <= link_idx + 4'd1;
                        state <= S_UPDATE;
                    end else begin
                        dma_byte <= dm_rdata;
                        state <= S_LINK_WR;
                    end
                end
            end

            S_LINK_WR: begin
                // Master register word written on port B this cycle.
                if (link_idx[3:1] == 3'd5) begin
                    en_r[master_ch]  <= link_word[15];
                    ie_r[master_ch]  <= link_word[11];
                    tc_r[master_ch]  <= link_word[4];
                    eps_r[master_ch] <= link_word[0];
                end
                if (link_idx == 4'd11)
                    link_idx <= 4'd0;
                else
                    link_idx <= link_idx + 4'd1;
                state <= S_UPDATE;
            end

            S_WR_START: begin
                dm_req <= 1'b1;
                dm_we <= 1'b1;
                dm_io <= act_desc[3];
                dm_flyby <= 1'b0;
                dm_pa <= act_dst;
                dm_wdata <= dma_byte;
                state <= S_WR_WAIT;
            end

            S_WR_WAIT: begin
                if (dm_done) begin
                    dm_req <= 1'b0;
                    state <= S_UPDATE;
                end
            end

            S_FLY_WAIT: begin
                if (dm_done) begin
                    dm_req <= 1'b0;
                    state <= S_UPDATE;
                end
            end

            S_UPDATE: begin
                w_src <= act_src_next;
                w_dst <= act_dst_next;
                if (act_cnt != 16'd0)
                    w_cnt <= act_cnt - 16'd1;
                w_desc <= desc_after;
                en_r[act_ch]  <= desc_after[15];
                ie_r[act_ch]  <= desc_after[11];
                tc_r[act_ch]  <= desc_after[4];
                eps_r[act_ch] <= desc_after[0];
                state <= S_WB;
            end

            S_WB: begin
                if (wb_idx == 3'd5)
                    state <= S_DECIDE;
                else
                    wb_idx <= wb_idx + 3'd1;
            end

            S_DECIDE: begin
                wb_idx <= 3'd0;
                if (!act_desc[15]) begin
                    dm_lock <= 1'b0;
                    state <= S_IDLE;
                end else if (eop_active) begin
                    w_desc <= (act_desc | 16'h0001) & 16'h7fff;
                    en_r[act_ch]  <= 1'b0;
                    eps_r[act_ch] <= 1'b1;
                    state <= S_WB;
                end else begin
                    case (act_desc[8:7])
                    2'b01: begin
                        if (rdy_eff[act_ch])
                            state <= S_START;
                        else begin
                            dm_lock <= 1'b0;
                            state <= S_IDLE;
                        end
                    end
                    2'b10: begin
                        if (rdy_eff[act_ch])
                            state <= S_START;
                        else
                            state <= S_WAIT_RDY;
                    end
                    default: begin
                        dm_lock <= 1'b0;
                        state <= S_IDLE;
                    end
                    endcase
                end
            end

            S_WAIT_RDY: begin
                if (!act_desc[15]) begin
                    dm_lock <= 1'b0;
                    state <= S_IDLE;
                end else if (eop_active) begin
                    w_desc <= (act_desc | 16'h0001) & 16'h7fff;
                    en_r[act_ch]  <= 1'b0;
                    eps_r[act_ch] <= 1'b1;
                    state <= S_WB;
                end else if (rdy_eff[act_ch]) begin
                    state <= S_START;
                end
            end

            default: state <= S_IDLE;
            endcase

            // CPU register writes.  Placed after DMA updates so software
            // has priority on simultaneous access.
            if (cpu_we) begin
                if (cpu_is_master) begin
                    mc_r <= cpu_wdata[6:0];
                end else if (cpu_off == 3'd5) begin
                    en_r[cpu_addr[4:3]]  <= cpu_wdata[15];
                    ie_r[cpu_addr[4:3]]  <= cpu_wdata[11];
                    tc_r[cpu_addr[4:3]]  <= cpu_wdata[4];
                    eps_r[cpu_addr[4:3]] <= cpu_wdata[0];
                end
            end
        end
    end

endmodule
