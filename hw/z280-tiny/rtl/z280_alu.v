// z280_alu.v - compact 8/16-bit ALU with Z80 flag generation.
// Flags: S Z - H - PV N C  (bit positions 7,6,4,2,1,0).
// is16 selects the 16-bit datapath; the 8-bit path preserves the
// original byte ALU flag behavior exactly.

`default_nettype none

module z280_alu (
    input  wire [15:0] a,
    input  wire [15:0] b,
    input  wire [7:0]  f,
    input  wire [4:0]  func,
    input  wire        noflags,
    input  wire        is16,
    output reg  [15:0] res,
    output reg  [7:0]  fout,
    output reg         wr
);

    localparam [4:0]
        F_ADD = 5'd0, F_ADC = 5'd1, F_SUB = 5'd2, F_SBC = 5'd3,
        F_AND = 5'd4, F_XOR = 5'd5, F_OR  = 5'd6, F_CP  = 5'd7,
        F_INC = 5'd8, F_DEC = 5'd9, F_NEG = 5'd10, F_CPL = 5'd11,
        F_RLC = 5'd12, F_RRC = 5'd13, F_RL = 5'd14, F_RR = 5'd15,
        F_SLA = 5'd16, F_SRA = 5'd17, F_SRL = 5'd18, F_SLL = 5'd19,
        F_RLCA = 5'd20, F_RRCA = 5'd21, F_RLA = 5'd22, F_RRA = 5'd23,
        F_SCF = 5'd24, F_CCF = 5'd25, F_DAA = 5'd26,
        F_ADD16P = 5'd27;

    reg [8:0]  t9;
    reg [16:0] t17;
    reg [12:0] t13;
    reg [4:0]  t5;
    reg        cin, cout, hout, pv, nout, sout, zout;
    reg [7:0]  corr;
    reg        daa_c;
    wire [7:0] a8 = a[7:0];
    wire [7:0] b8 = b[7:0];

    always @* begin
        res = 16'h0000;
        fout = f;
        wr = 1'b1;
        sout = 1'b0;
        zout = 1'b0;
        hout = 1'b0;
        pv = 1'b0;
        nout = 1'b0;
        cout = 1'b0;
        cin = f[0];
        t9 = 9'd0;
        t17 = 17'd0;
        t13 = 13'd0;
        t5 = 5'd0;
        corr = 8'd0;
        daa_c = 1'b0;

        if (!is16) begin
            res = {8'h00, a8};
            case (func)
            F_ADD, F_ADC: begin
                cin = (func == F_ADC) ? f[0] : 1'b0;
                t9 = {1'b0, a8} + {1'b0, b8} + {8'b0, cin};
                res = {8'h00, t9[7:0]};
                cout = t9[8];
                t5 = {1'b0, a8[3:0]} + {1'b0, b8[3:0]} + {4'b0, cin};
                hout = t5[4];
                pv = ~(a8[7] ^ b8[7]) & (a8[7] ^ t9[7]);
                nout = 1'b0;
                sout = t9[7];
                zout = (t9[7:0] == 8'h00);
            end
            F_SUB, F_SBC, F_CP: begin
                cin = (func == F_SBC) ? f[0] : 1'b0;
                t9 = {1'b0, a8} - {1'b0, b8} - {8'b0, cin};
                res = {8'h00, t9[7:0]};
                cout = t9[8];
                t5 = {1'b0, a8[3:0]} - {1'b0, b8[3:0]} - {4'b0, cin};
                hout = t5[4];
                pv = (a8[7] ^ b8[7]) & (a8[7] ^ t9[7]);
                nout = 1'b1;
                sout = t9[7];
                zout = (t9[7:0] == 8'h00);
                if (func == F_CP)
                    wr = 1'b0;
            end
            F_AND, F_XOR, F_OR: begin
                if (func == F_AND) res = {8'h00, a8 & b8};
                else if (func == F_XOR) res = {8'h00, a8 ^ b8};
                else res = {8'h00, a8 | b8};
                sout = res[7];
                zout = (res[7:0] == 8'h00);
                hout = 1'b0;
                pv = ~^res[7:0];
                nout = 1'b0;
                cout = 1'b0;
            end
            F_INC, F_DEC: begin
                if (func == F_INC) begin
                    res = {8'h00, a8 + 8'd1};
                    pv = (a8 == 8'h7f);
                    hout = (a8[3:0] == 4'hf);
                    nout = 1'b0;
                end else begin
                    res = {8'h00, a8 - 8'd1};
                    pv = (a8 == 8'h80);
                    hout = (a8[3:0] == 4'h0);
                    nout = 1'b1;
                end
                sout = res[7];
                zout = (res[7:0] == 8'h00);
                cout = f[0];
            end
            F_NEG: begin
                t9 = 9'h000 - {1'b0, a8};
                res = {8'h00, t9[7:0]};
                cout = (a8 != 8'h00);
                hout = (a8[3:0] != 4'h0);
                pv = (a8 == 8'h80);
                nout = 1'b1;
                sout = res[7];
                zout = (res[7:0] == 8'h00);
            end
            F_CPL: begin
                res = {8'h00, ~a8};
                fout = f;
                fout[4] = 1'b1;
                fout[1] = 1'b1;
            end
            F_RLC, F_RRC, F_RL, F_RR,
            F_SLA, F_SRA, F_SRL, F_SLL: begin
                case (func)
                F_RLC: begin cout = a8[7]; res[7:0] = {a8[6:0], a8[7]}; end
                F_RRC: begin cout = a8[0]; res[7:0] = {a8[0], a8[7:1]}; end
                F_RL:  begin cout = a8[7]; res[7:0] = {a8[6:0], f[0]}; end
                F_RR:  begin cout = a8[0]; res[7:0] = {f[0], a8[7:1]}; end
                F_SLA: begin cout = a8[7]; res[7:0] = {a8[6:0], 1'b0}; end
                F_SRA: begin cout = a8[0]; res[7:0] = {a8[7], a8[7:1]}; end
                F_SRL: begin cout = a8[0]; res[7:0] = {1'b0, a8[7:1]}; end
                default: begin cout = a8[7]; res[7:0] = {a8[6:0], 1'b1}; end
                endcase
                sout = res[7];
                zout = (res[7:0] == 8'h00);
                hout = 1'b0;
                pv = ~^res[7:0];
                nout = 1'b0;
            end
            F_RLCA: begin
                cout = a8[7];
                res[7:0] = {a8[6:0], a8[7]};
                fout = f; fout[4] = 1'b0; fout[1] = 1'b0; fout[0] = cout;
            end
            F_RRCA: begin
                cout = a8[0];
                res[7:0] = {a8[0], a8[7:1]};
                fout = f; fout[4] = 1'b0; fout[1] = 1'b0; fout[0] = cout;
            end
            F_RLA: begin
                cout = a8[7];
                res[7:0] = {a8[6:0], f[0]};
                fout = f; fout[4] = 1'b0; fout[1] = 1'b0; fout[0] = cout;
            end
            F_RRA: begin
                cout = a8[0];
                res[7:0] = {f[0], a8[7:1]};
                fout = f; fout[4] = 1'b0; fout[1] = 1'b0; fout[0] = cout;
            end
            F_SCF: begin
                res = {8'h00, a8};
                fout = f; fout[4] = 1'b0; fout[1] = 1'b0; fout[0] = 1'b1;
            end
            F_CCF: begin
                res = {8'h00, a8};
                fout = f; fout[4] = f[0]; fout[1] = 1'b0; fout[0] = ~f[0];
            end
            F_DAA: begin
                corr = 8'h00;
                daa_c = f[0];
                if (f[4] || (a8[3:0] > 4'd9))
                    corr = corr | 8'h06;
                if (f[0] || (a8 > 8'h99)) begin
                    corr = corr | 8'h60;
                    daa_c = 1'b1;
                end
                if (f[1])
                    res[7:0] = a8 - corr;
                else
                    res[7:0] = a8 + corr;
                hout = ((a8 ^ res[7:0] ^ corr) & 8'h10) != 0;
                cout = daa_c;
                nout = f[1];
                sout = res[7];
                zout = (res[7:0] == 8'h00);
                pv = ~^res[7:0];
            end
            default: begin
                res = {8'h00, a8};
                wr = 1'b1;
            end
            endcase
        end else begin
            res = a;
            case (func)
            F_ADD, F_ADC: begin
                cin = (func == F_ADC) ? f[0] : 1'b0;
                t17 = {1'b0, a} + {1'b0, b} + {16'b0, cin};
                res = t17[15:0];
                cout = t17[16];
                t13 = {1'b0, a[11:0]} + {1'b0, b[11:0]} + {12'b0, cin};
                hout = t13[12];
                pv = ~(a[15] ^ b[15]) & (a[15] ^ res[15]);
                nout = 1'b0;
                sout = res[15];
                zout = (res == 16'h0000);
            end
            F_ADD16P: begin
                t17 = {1'b0, a} + {1'b0, b};
                res = t17[15:0];
                cout = t17[16];
                t13 = {1'b0, a[11:0]} + {1'b0, b[11:0]};
                hout = t13[12];
            end
            F_SUB, F_SBC, F_CP: begin
                cin = (func == F_SBC) ? f[0] : 1'b0;
                t17 = {1'b0, a} - {1'b0, b} - {16'b0, cin};
                res = t17[15:0];
                cout = t17[16];
                t13 = {1'b0, a[11:0]} - {1'b0, b[11:0]} - {12'b0, cin};
                hout = t13[12];
                pv = (a[15] ^ b[15]) & (a[15] ^ res[15]);
                nout = 1'b1;
                sout = res[15];
                zout = (res == 16'h0000);
                if (func == F_CP)
                    wr = 1'b0;
            end
            F_AND, F_XOR, F_OR: begin
                if (func == F_AND) res = a & b;
                else if (func == F_XOR) res = a ^ b;
                else res = a | b;
                sout = res[15];
                zout = (res == 16'h0000);
                hout = 1'b0;
                pv = ~^res;
                nout = 1'b0;
                cout = 1'b0;
            end
            F_INC, F_DEC: begin
                if (func == F_INC) begin
                    res = a + 16'd1;
                    pv = (a == 16'h7fff);
                    hout = (a[11:0] == 12'hfff);
                    nout = 1'b0;
                end else begin
                    res = a - 16'd1;
                    pv = (a == 16'h8000);
                    hout = (a[11:0] == 12'h000);
                    nout = 1'b1;
                end
                sout = res[15];
                zout = (res == 16'h0000);
                cout = f[0];
            end
            F_NEG: begin
                t17 = 17'h00000 - {1'b0, a};
                res = t17[15:0];
                cout = (a != 16'h0000);
                hout = (a[11:0] != 12'h000);
                pv = (a == 16'h8000);
                nout = 1'b1;
                sout = res[15];
                zout = (res == 16'h0000);
            end
            F_CPL: begin
                res = ~a;
                fout = f;
                fout[4] = 1'b1;
                fout[1] = 1'b1;
            end
            F_RLC, F_RRC, F_RL, F_RR,
            F_SLA, F_SRA, F_SRL, F_SLL: begin
                case (func)
                F_RLC: begin cout = a[15]; res = {a[14:0], a[15]}; end
                F_RRC: begin cout = a[0];  res = {a[0], a[15:1]}; end
                F_RL:  begin cout = a[15]; res = {a[14:0], f[0]}; end
                F_RR:  begin cout = a[0];  res = {f[0], a[15:1]}; end
                F_SLA: begin cout = a[15]; res = {a[14:0], 1'b0}; end
                F_SRA: begin cout = a[0];  res = {a[15], a[15:1]}; end
                F_SRL: begin cout = a[0];  res = {1'b0, a[15:1]}; end
                default: begin cout = a[15]; res = {a[14:0], 1'b1}; end
                endcase
                sout = res[15];
                zout = (res == 16'h0000);
                hout = 1'b0;
                pv = ~^res;
                nout = 1'b0;
            end
            F_RLCA: begin
                cout = a[15];
                res = {a[14:0], a[15]};
                fout = f; fout[4] = 1'b0; fout[1] = 1'b0; fout[0] = cout;
            end
            F_RRCA: begin
                cout = a[0];
                res = {a[0], a[15:1]};
                fout = f; fout[4] = 1'b0; fout[1] = 1'b0; fout[0] = cout;
            end
            F_RLA: begin
                cout = a[15];
                res = {a[14:0], f[0]};
                fout = f; fout[4] = 1'b0; fout[1] = 1'b0; fout[0] = cout;
            end
            F_RRA: begin
                cout = a[0];
                res = {f[0], a[15:1]};
                fout = f; fout[4] = 1'b0; fout[1] = 1'b0; fout[0] = cout;
            end
            F_SCF: begin
                res = a;
                fout = f; fout[4] = 1'b0; fout[1] = 1'b0; fout[0] = 1'b1;
            end
            F_CCF: begin
                res = a;
                fout = f; fout[4] = f[0]; fout[1] = 1'b0; fout[0] = ~f[0];
            end
            default: begin
                res = a;
                wr = 1'b1;
            end
            endcase
        end

        if (noflags) begin
            fout = f;
        end else if (is16 && (func == F_ADD16P)) begin
            fout = (f & 8'hc4) | {3'b000, hout, 4'b0000} | {7'b0000000, cout};
        end else if (func != F_CPL && func != F_RLCA && func != F_RRCA &&
                     func != F_RLA && func != F_RRA && func != F_SCF &&
                     func != F_CCF) begin
            fout = {sout, zout, 1'b0, hout, 1'b0, pv, nout, cout};
        end
    end

endmodule
