// z280_alu.v - compact 8-bit ALU with Z80 flag generation.
// Flags: S Z - H - PV N C  (bit positions 7,6,4,2,1,0).

`default_nettype none

module z280_alu (
    input  wire [7:0] a,
    input  wire [7:0] b,
    input  wire [7:0] f,
    input  wire [4:0] func,
    input  wire       noflags,
    output reg  [7:0] res,
    output reg  [7:0] fout,
    output reg        wr
);

    localparam [4:0]
        F_ADD = 5'd0, F_ADC = 5'd1, F_SUB = 5'd2, F_SBC = 5'd3,
        F_AND = 5'd4, F_XOR = 5'd5, F_OR  = 5'd6, F_CP  = 5'd7,
        F_INC = 5'd8, F_DEC = 5'd9, F_NEG = 5'd10, F_CPL = 5'd11,
        F_RLC = 5'd12, F_RRC = 5'd13, F_RL = 5'd14, F_RR = 5'd15,
        F_SLA = 5'd16, F_SRA = 5'd17, F_SRL = 5'd18, F_SLL = 5'd19,
        F_RLCA = 5'd20, F_RRCA = 5'd21, F_RLA = 5'd22, F_RRA = 5'd23,
        F_SCF = 5'd24, F_CCF = 5'd25, F_DAA = 5'd26;

    reg [8:0] t9;
    reg [4:0] t5;
    reg       cin, cout, hout, pv, nout, sout, zout;
    reg [7:0] corr;
    reg       daa_c;

    always @* begin
        res = a;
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
        t5 = 5'd0;
        corr = 8'd0;
        daa_c = 1'b0;

        case (func)
        F_ADD, F_ADC: begin
            cin = (func == F_ADC) ? f[0] : 1'b0;
            t9 = {1'b0, a} + {1'b0, b} + {8'b0, cin};
            res = t9[7:0];
            cout = t9[8];
            t5 = {1'b0, a[3:0]} + {1'b0, b[3:0]} + {4'b0, cin};
            hout = t5[4];
            pv = ~(a[7] ^ b[7]) & (a[7] ^ res[7]);
            nout = 1'b0;
            sout = res[7];
            zout = (res == 8'h00);
        end
        F_SUB, F_SBC, F_CP: begin
            cin = (func == F_SBC) ? f[0] : 1'b0;
            t9 = {1'b0, a} - {1'b0, b} - {8'b0, cin};
            res = t9[7:0];
            cout = t9[8];
            t5 = {1'b0, a[3:0]} - {1'b0, b[3:0]} - {4'b0, cin};
            hout = t5[4];
            pv = (a[7] ^ b[7]) & (a[7] ^ res[7]);
            nout = 1'b1;
            sout = res[7];
            zout = (res == 8'h00);
            if (func == F_CP)
                wr = 1'b0;
        end
        F_AND, F_XOR, F_OR: begin
            if (func == F_AND) res = a & b;
            else if (func == F_XOR) res = a ^ b;
            else res = a | b;
            sout = res[7];
            zout = (res == 8'h00);
            hout = 1'b0;
            pv = ~^res;
            nout = 1'b0;
            cout = 1'b0;
        end
        F_INC, F_DEC: begin
            if (func == F_INC) begin
                res = a + 8'd1;
                pv = (a == 8'h7f);
                hout = (a[3:0] == 4'hf);
                nout = 1'b0;
            end else begin
                res = a - 8'd1;
                pv = (a == 8'h80);
                hout = (a[3:0] == 4'h0);
                nout = 1'b1;
            end
            sout = res[7];
            zout = (res == 8'h00);
            cout = f[0];              // INC/DEC preserve carry
        end
        F_NEG: begin
            t9 = 9'h000 - {1'b0, a};
            res = t9[7:0];
            cout = (a != 8'h00);
            hout = (a[3:0] != 4'h0);
            pv = (a == 8'h80);
            nout = 1'b1;
            sout = res[7];
            zout = (res == 8'h00);
        end
        F_CPL: begin
            res = ~a;
            fout = f;
            fout[4] = 1'b1;
            fout[1] = 1'b1;
            wr = 1'b1;
        end
        F_RLC, F_RRC, F_RL, F_RR,
        F_SLA, F_SRA, F_SRL, F_SLL: begin
            case (func)
            F_RLC: begin cout = a[7]; res = {a[6:0], a[7]}; end
            F_RRC: begin cout = a[0]; res = {a[0], a[7:1]}; end
            F_RL:  begin cout = a[7]; res = {a[6:0], f[0]}; end
            F_RR:  begin cout = a[0]; res = {f[0], a[7:1]}; end
            F_SLA: begin cout = a[7]; res = {a[6:0], 1'b0}; end
            F_SRA: begin cout = a[0]; res = {a[7], a[7:1]}; end
            F_SRL: begin cout = a[0]; res = {1'b0, a[7:1]}; end
            default: begin cout = a[7]; res = {a[6:0], 1'b1}; end
            endcase
            sout = res[7];
            zout = (res == 8'h00);
            hout = 1'b0;
            pv = ~^res;
            nout = 1'b0;
        end
        F_RLCA: begin
            cout = a[7];
            res = {a[6:0], a[7]};
            fout = f;
            fout[4] = 1'b0;
            fout[1] = 1'b0;
            fout[0] = cout;
            wr = 1'b1;
        end
        F_RRCA: begin
            cout = a[0];
            res = {a[0], a[7:1]};
            fout = f;
            fout[4] = 1'b0;
            fout[1] = 1'b0;
            fout[0] = cout;
            wr = 1'b1;
        end
        F_RLA: begin
            cout = a[7];
            res = {a[6:0], f[0]};
            fout = f;
            fout[4] = 1'b0;
            fout[1] = 1'b0;
            fout[0] = cout;
            wr = 1'b1;
        end
        F_RRA: begin
            cout = a[0];
            res = {f[0], a[7:1]};
            fout = f;
            fout[4] = 1'b0;
            fout[1] = 1'b0;
            fout[0] = cout;
            wr = 1'b1;
        end
        F_SCF: begin
            res = a;
            fout = f;
            fout[4] = 1'b0;
            fout[1] = 1'b0;
            fout[0] = 1'b1;
            wr = 1'b1;
        end
        F_CCF: begin
            res = a;
            fout = f;
            fout[4] = f[0];
            fout[1] = 1'b0;
            fout[0] = ~f[0];
            wr = 1'b1;
        end
        F_DAA: begin
            corr = 8'h00;
            daa_c = f[0];
            if (f[4] || (a[3:0] > 4'd9))
                corr = corr | 8'h06;
            if (f[0] || (a > 8'h99)) begin
                corr = corr | 8'h60;
                daa_c = 1'b1;
            end
            if (f[1])
                res = a - corr;
            else
                res = a + corr;
            hout = ((a ^ res ^ corr) & 8'h10) != 0;
            cout = daa_c;
            nout = f[1];
            sout = res[7];
            zout = (res == 8'h00);
            pv = ~^res;
            wr = 1'b1;
        end
        default: begin
            res = a;
            fout = f;
            wr = 1'b1;
        end
        endcase

        if (noflags) begin
            fout = f;
        end else if (func != F_CPL && func != F_RLCA && func != F_RRCA &&
                     func != F_RLA && func != F_RRA && func != F_SCF &&
                     func != F_CCF) begin
            fout = {sout, zout, 1'b0, hout, 1'b0, pv, nout, cout};
        end
    end

endmodule
