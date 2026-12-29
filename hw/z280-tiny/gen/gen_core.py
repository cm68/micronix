#!/usr/bin/env python3
"""Microcode and decoder generator for the space-efficient z280-tiny core.

The CPU is a two-part machine:
  * a sequential front end fetches/decodes an instruction into a bundle
    (prefix, opcode, up to three operand bytes, pc start/next);
  * a microcoded engine executes the bundle from a control-store ROM.

This script writes rtl/z280_ucode.hex (40-bit microinstructions),
rtl/z280_decode.hex (1024 x 16-bit decoder table) and rtl/z280_defs.vh.
"""

import os

HERE = os.path.dirname(os.path.abspath(__file__))
RTL = os.path.join(HERE, "..", "rtl")

# ----------------------------------------------------------------------
# microinstruction format (40 bits)
#   bits  0.. 4  op
#   bits  5..10  a
#   bits 11..16  b
#   bits 17..23  opt
#   bits 24..28  cond
#   bits 29..39  target (11 bits, 2048 words)
# ----------------------------------------------------------------------
OPS = [
    "NOP", "MOV", "MAR_SET", "MAR_INC", "MAR_DEC", "MAR_ADD8",
    "MAR_TRAP", "MEM_RD", "MEM_WR", "IO_RD", "IO_WR",
    "ALU", "ALU_IR", "ALU_CB", "EVAL_CC", "CTL_RD", "CTL_WR",
    "SET_TRAP", "PC_SET", "SWAP_SP", "UCALL", "URET", "RETIRE",
    "HALT", "FORCE_SYS"
]
OP = {name: i for i, name in enumerate(OPS)}

CONDS = [
    "NEVER", "ALWAYS", "Z", "NZ", "C", "NC", "PE", "PO", "P", "M",
    "USER", "SYS", "FAULT", "NOFAULT", "PFX_NZ", "PFX_Z",
    "CCT", "CCF", "HASR", "HASR_N", "CB_BIT", "CB_REG", "IR_MEM",
    "NEVER2", "NEVER3", "NEVER4", "NEVER5", "NEVER6", "NEVER7",
    "NEVER8", "NEVER9", "NEVER10"
]
COND = {name: i for i, name in enumerate(CONDS)}
SEQ = COND["NEVER"]
ALW = COND["ALWAYS"]

# ALU function codes (opt[4:0]); opt[5]=1 means no flags
F_ADD, F_ADC, F_SUB, F_SBC, F_AND, F_XOR, F_OR, F_CP = range(8)
F_INC, F_DEC, F_NEG, F_CPL = 8, 9, 10, 11
F_RLC, F_RRC, F_RL, F_RR, F_SLA, F_SRA, F_SRL, F_SLL = range(12, 20)
F_RLCA, F_RRCA, F_RLA, F_RRA = 20, 21, 22, 23
F_SCF, F_CCF, F_DAA = 24, 25, 26

# register-file byte addresses (pairs are even base, low then high)
C, B, E, D, L, H, F, A = 0, 1, 2, 3, 4, 5, 6, 7
Cp, Bp, Ep, Dp, Lp, Hp, Fp, Ap = 8, 9, 10, 11, 12, 13, 14, 15
IXL, IXH, IYL, IYH = 16, 17, 18, 19
SPL, SPH = 20, 21
SP2L, SP2H = 22, 23
T0, T1, T2, T3, T4, T5, T6, T7 = range(24, 32)

# virtual sources (6-bit source index)
OP0, OP1, OP2, OP3 = 32, 33, 34, 35
V_IR, V_PFX = 36, 37
PC_NEXT_L, PC_NEXT_H = 38, 39
V_ZERO, V_ONE, V_FF = 40, 41, 42
MAR_L, MAR_H = 43, 44
IDXL, IDXH = 45, 46
IRSRC, CBREG, TRAPVEC = 47, 48, 49
CUR_PC_L, CUR_PC_H = 50, 51
V_TWO, V_THREE, V_7F, V_80, V_BF = 52, 53, 54, 55, 56

# Z80 r field -> register, with H/L as protocol-dependent IDX virtuals
R8 = [B, C, D, E, IDXH, IDXL, -1, A]
# memory-form r field uses fixed H/L (not IXH/IXL)
R8M = [B, C, D, E, H, L, -1, A]

# condition codes from an opcode field
# standard cc: 0 NZ, 1 Z, 2 NC, 3 C, 4 PO, 5 PE, 6 P, 7 M
# JR layouts: 0 NZ, 1 Z, 2 NC, 3 C

class Asm:
    def __init__(self):
        self.code = []
        self.labels = {}
        self.fix = []  # (index, label)

    def label(self, name):
        if name in self.labels:
            raise RuntimeError("duplicate label " + name)
        self.labels[name] = len(self.code)

    def emit(self, op, a=0, b=0, opt=0, cond=SEQ, tgt=0):
        if isinstance(op, str):
            op = OP[op]
        if isinstance(cond, str):
            cond = COND[cond]
        idx = len(self.code)
        if isinstance(tgt, str):
            self.fix.append((idx, tgt))
            tgt = 0
        self.code.append([op, a & 63, b & 63, opt & 127, cond & 31, tgt & 2047])
        return idx

    def jmp(self, label):
        return self.emit("NOP", cond=ALW, tgt=label)

    def jif(self, cond, label):
        return self.emit("NOP", cond=cond, tgt=label)

    def call(self, label):
        return self.emit("UCALL", tgt=label)

    def uret(self):
        return self.emit("URET")

    def resolve(self):
        for idx, label in self.fix:
            if label not in self.labels:
                raise RuntimeError("undefined label " + label)
            self.code[idx][5] = self.labels[label]
        if len(self.code) > 1024:
            raise RuntimeError("microcode too big: %d" % len(self.code))
        return self.code

P = Asm()

# ----------------------------------------------------------------------
# small micro-op emitters
# ----------------------------------------------------------------------
def mov(dst, src):
    P.emit("MOV", a=dst, b=src)

def mov_pair(dst_lo, src_lo):
    mov(dst_lo, src_lo)
    mov(dst_lo + 1, src_lo + 1)

def alu(dst, src, func, noflags=False):
    opt = (func & 31) | (32 if noflags else 0)
    P.emit("ALU", a=dst, b=src, opt=opt)

def mar_set(lo, hi):
    P.emit("MAR_SET", a=lo, b=hi)

def mem_rd(dst, phys=False, on_fault="TRAP_ACCESS_CUR"):
    P.emit("MEM_RD", a=dst, opt=1 if phys else 0)
    P.jif("FAULT", on_fault)

def mem_wr(src, phys=False, on_fault="TRAP_ACCESS_CUR"):
    P.emit("MEM_WR", a=src, opt=1 if phys else 0)
    P.jif("FAULT", on_fault)

# preserve flags around helpers that use the ALU for control/carry
def save_f_to(tmp=T7):
    mov(tmp, F)

def restore_f_from(tmp=T7):
    mov(F, tmp)

def inc16(lo, hi, tag):
    """16-bit increment of a pair of bytes, preserving F."""
    save_f_to(T7)
    alu(lo, V_ONE, F_ADD)
    P.jif("NZ", "INC16_DONE_" + tag)
    alu(hi, V_ONE, F_ADD, noflags=True)
    P.label("INC16_DONE_" + tag)
    restore_f_from(T7)

def dec16(lo, hi, tag):
    """16-bit decrement of a pair of bytes, preserving F."""
    save_f_to(T7)
    alu(lo, V_ONE, F_SUB)
    P.jif("NC", "DEC16_DONE_" + tag)
    alu(hi, V_ONE, F_SUB, noflags=True)
    P.label("DEC16_DONE_" + tag)
    restore_f_from(T7)

def push_temps():
    """Push T6(low), T7(high) via system/data stack, preserving F."""
    P.call("SUB_PUSH16")

def pop_temps():
    P.call("SUB_POP16")

def push_pair(lo, hi, tag):
    mov(T6, lo)
    mov(T7, hi)
    P.call("SUB_PUSH16")

def pop_pair(lo, hi, tag):
    P.call("SUB_POP16")
    mov(lo, T6)
    mov(hi, T7)

# ----------------------------------------------------------------------
# shared microcode subroutines
# ----------------------------------------------------------------------
P.label("UNIMPL")
P.emit("RETIRE")

P.label("FAULT_FATAL")
P.emit("HALT")
P.emit("RETIRE")

P.label("SUB_PUSH16")
mar_set(SPL, SPH)
P.emit("MAR_DEC")
mem_wr(T7, on_fault="FAULT_FATAL")
P.emit("MAR_DEC")
mem_wr(T6, on_fault="FAULT_FATAL")
mov(SPL, MAR_L)
mov(SPH, MAR_H)
P.uret()

P.label("SUB_POP16")
mar_set(SPL, SPH)
mem_rd(T6, on_fault="TRAP_ACCESS_CUR")
P.emit("MAR_INC")
mem_rd(T7, on_fault="TRAP_ACCESS_CUR")
P.emit("MAR_INC")
mov(SPL, MAR_L)
mov(SPH, MAR_H)
P.uret()

P.label("SUB_EA_IDX")
mar_set(IDXL, IDXH)
P.jif("PFX_Z", "EA_IDX_DONE")
P.emit("MAR_ADD8", a=OP0)
P.label("EA_IDX_DONE")
P.uret()

P.label("SUB_MEM8_WR_T")
# write T0 at MAR; helper for memory RMW routines
mem_wr(T0, on_fault="TRAP_ACCESS_CUR")
P.uret()

# ----------------------------------------------------------------------
# trap entry
# ----------------------------------------------------------------------
P.label("TRAP_PRIV")
mov(T2, CUR_PC_L)
mov(T3, CUR_PC_H)
P.emit("SET_TRAP", opt=0x54, b=0, cond=ALW, tgt="TRAP_COMMON")

P.label("TRAP_ACCESS_CUR")
mov(T2, CUR_PC_L)
mov(T3, CUR_PC_H)
P.emit("SET_TRAP", opt=0x4c, b=0, cond=ALW, tgt="TRAP_COMMON")

P.label("TRAP_SC")
mov(T2, PC_NEXT_L)
mov(T3, PC_NEXT_H)
mov(T0, OP0)
mov(T1, OP1)
P.emit("SET_TRAP", opt=0x50, b=1, cond=ALW, tgt="TRAP_COMMON")

P.label("TRAP_COMMON")
# stack saves during trap entry are system-mode data and use the system
# stack even if the old MSR still says user mode
P.emit("FORCE_SYS")
# old MSR into T4/T5
P.emit("CTL_RD", a=T4, opt=1)          # MSR low
P.emit("CTL_RD", a=T5, opt=1 | 8)      # MSR high
# push saved PC
mov(T6, T2)
mov(T7, T3)
P.call("SUB_PUSH16")
# push old MSR
mov(T6, T4)
mov(T7, T5)
P.call("SUB_PUSH16")
# push reason if present
P.jif("HASR_N", "TRAP_NO_REASON")
mov(T6, T0)
mov(T7, T1)
P.call("SUB_PUSH16")
P.label("TRAP_NO_REASON")
# physical trap-vector table read
P.emit("MAR_TRAP")
mem_rd(T4, phys=True, on_fault="FAULT_FATAL")   # new MSR low
P.emit("MAR_INC")
mem_rd(T5, phys=True, on_fault="FAULT_FATAL")   # new MSR high
P.emit("MAR_INC")
mem_rd(T2, phys=True, on_fault="FAULT_FATAL")   # new PC low
P.emit("MAR_INC")
mem_rd(T3, phys=True, on_fault="FAULT_FATAL")   # new PC high
P.emit("CTL_WR", a=T4, opt=1 | 8)      # new MSR raw
P.emit("PC_SET", a=T2, b=T3, opt=0)
P.emit("RETIRE")

# ----------------------------------------------------------------------
# simple routines
# ----------------------------------------------------------------------
P.label("OP_NOP")
P.emit("RETIRE")

P.label("OP_HALT")
P.emit("HALT")
P.emit("RETIRE")

P.label("LD_BC_NN")
mov(C, OP0); mov(B, OP1); P.emit("RETIRE")
P.label("LD_DE_NN")
mov(E, OP0); mov(D, OP1); P.emit("RETIRE")
P.label("LD_HL_NN")
mov(IDXL, OP0); mov(IDXH, OP1); P.emit("RETIRE")
P.label("LD_SP_NN")
mov(SPL, OP0); mov(SPH, OP1); P.emit("RETIRE")

P.label("LD_BC_A")
mar_set(C, B); mem_wr(A); P.emit("RETIRE")
P.label("LD_DE_A")
mar_set(E, D); mem_wr(A); P.emit("RETIRE")
P.label("LD_A_BC")
mar_set(C, B); mem_rd(A); P.emit("RETIRE")
P.label("LD_A_DE")
mar_set(E, D); mem_rd(A); P.emit("RETIRE")

P.label("LD_NN_HL")
mar_set(OP0, OP1)
mov(T0, IDXL); mem_wr(T0)
P.emit("MAR_INC")
mov(T0, IDXH); mem_wr(T0)
P.emit("RETIRE")

P.label("LD_HL_NN_MEM")
mar_set(OP0, OP1)
mem_rd(T0)
P.emit("MAR_INC")
mem_rd(T1)
mov(IDXL, T0); mov(IDXH, T1)
P.emit("RETIRE")

P.label("LD_NN_A")
mar_set(OP0, OP1); mem_wr(A); P.emit("RETIRE")
P.label("LD_A_NN")
mar_set(OP0, OP1); mem_rd(A); P.emit("RETIRE")

# 16-bit inc/dec pairs
def pair_incdec_label(name, lo, hi, inc):
    P.label(name)
    if inc:
        inc16(lo, hi, name)
    else:
        dec16(lo, hi, name)
    P.emit("RETIRE")

pair_incdec_label("INC_BC", C, B, True)
pair_incdec_label("DEC_BC", C, B, False)
pair_incdec_label("INC_DE", E, D, True)
pair_incdec_label("DEC_DE", E, D, False)
pair_incdec_label("INC_HLIDX", IDXL, IDXH, True)
pair_incdec_label("DEC_HLIDX", IDXL, IDXH, False)
pair_incdec_label("INC_SP", SPL, SPH, True)
pair_incdec_label("DEC_SP", SPL, SPH, False)

# 8-bit inc/dec registers and memory
for r in range(8):
    if r == 6:
        continue
    for inc in (True, False):
        P.label(("INC_" if inc else "DEC_") + "R%d" % r)
        alu(R8[r], V_ZERO, F_INC if inc else F_DEC)
        P.emit("RETIRE")
for inc in (True, False):
    P.label("INC_M" if inc else "DEC_M")
    P.call("SUB_EA_IDX")
    mem_rd(T0)
    alu(T0, V_ZERO, F_INC if inc else F_DEC)
    mem_wr(T0)
    P.emit("RETIRE")

# LD r,n
for r in range(8):
    if r == 6:
        continue
    P.label("LD_R%d_N" % r)
    mov(R8[r], OP0)
    P.emit("RETIRE")
P.label("LD_MEM_N")
P.call("SUB_EA_IDX")
mov(T0, OP0)
mem_wr(T0)
P.emit("RETIRE")
P.label("LD_MEM_N_IDX")
mar_set(IDXL, IDXH)
P.emit("MAR_ADD8", a=OP0)
mov(T0, OP1)
mem_wr(T0)
P.emit("RETIRE")

# LD r,r' base register combinations
for op in range(0x40, 0x80):
    if op == 0x76:
        continue
    dst = (op >> 3) & 7
    src = op & 7
    if dst == 6 or src == 6:
        continue
    P.label("LD_%02X" % op)
    mov(R8[dst], R8[src])
    P.emit("RETIRE")

# LD r,(HL) and LD (HL),r: shared base/indexed via SUB_EA_IDX
for r in range(8):
    if r == 6:
        continue
    P.label("LD_R%d_MEM" % r)
    P.call("SUB_EA_IDX")
    mem_rd(R8M[r])
    P.emit("RETIRE")
    P.label("LD_MEM_R%d" % r)
    P.call("SUB_EA_IDX")
    mem_wr(R8M[r])
    P.emit("RETIRE")

# immediate ALU A,n: operation selected from IR[5:3] by ALU_IR
P.label("ALU_IMM")
P.emit("ALU_IR", a=A, b=OP0)
P.emit("RETIRE")

# main ALU A,r / A,(HL)
P.label("ALU_MAIN")
P.jif("IR_MEM", "ALU_MAIN_MEM")
P.emit("ALU_IR", a=A, b=IRSRC)
P.emit("RETIRE")
P.label("ALU_MAIN_MEM")
P.call("SUB_EA_IDX")
mem_rd(T0)
P.emit("ALU_IR", a=A, b=T0)
P.emit("RETIRE")

# base accumulator rotates / misc
def alu_a_label(name, func):
    P.label(name)
    alu(A, V_ZERO, func)
    P.emit("RETIRE")

alu_a_label("OP_RLCA", F_RLCA)
alu_a_label("OP_RRCA", F_RRCA)
alu_a_label("OP_RLA", F_RLA)
alu_a_label("OP_RRA", F_RRA)
alu_a_label("OP_DAA", F_DAA)
alu_a_label("OP_CPL", F_CPL)
alu_a_label("OP_SCF", F_SCF)
alu_a_label("OP_CCF", F_CCF)

P.label("EX_AF")
mov(T6, A); mov(T7, F)
mov(A, Ap); mov(F, Fp)
mov(Ap, T6); mov(Fp, T7)
P.emit("RETIRE")

P.label("OP_EXX")
for lo, hi, lp, hp in ((C, B, Cp, Bp), (E, D, Ep, Dp), (L, H, Lp, Hp)):
    mov(T6, lo); mov(T7, hi)
    mov(lo, lp); mov(hi, hp)
    mov(lp, T6); mov(hp, T7)
P.emit("RETIRE")

P.label("EX_DE_HL")
mov(T6, E); mov(T7, D)
mov(E, IDXL); mov(D, IDXH)
mov(IDXL, T6); mov(IDXH, T7)
P.emit("RETIRE")

P.label("LD_SP_HL")
mov(SPL, IDXL); mov(SPH, IDXH); P.emit("RETIRE")

P.label("JP_HL")
mar_set(IDXL, IDXH)
P.emit("PC_SET", opt=2)
P.emit("RETIRE")

# branches / calls / returns
P.label("JP_NN")
P.emit("PC_SET", a=OP0, b=OP1, opt=0)
P.emit("RETIRE")

P.label("JP_CC")
P.emit("EVAL_CC", opt=0)
P.jif("CCF", "JP_CC_SKIP")
P.emit("PC_SET", a=OP0, b=OP1, opt=0)
P.emit("RETIRE")
P.label("JP_CC_SKIP")
P.emit("RETIRE")

P.label("JR_E")
P.emit("PC_SET", a=OP0, opt=1)
P.emit("RETIRE")

P.label("JR_CC")
P.emit("EVAL_CC", opt=1)
P.jif("CCF", "JR_CC_SKIP")
P.emit("PC_SET", a=OP0, opt=1)
P.emit("RETIRE")
P.label("JR_CC_SKIP")
P.emit("RETIRE")

P.label("DJNZ")
save_f_to(T7)
alu(B, V_ONE, F_SUB)
P.jif("NZ", "DJNZ_TAKEN")
restore_f_from(T7)
P.emit("RETIRE")
P.label("DJNZ_TAKEN")
restore_f_from(T7)
P.emit("PC_SET", a=OP0, opt=1)
P.emit("RETIRE")

P.label("CALL_NN")
mov(T6, PC_NEXT_L); mov(T7, PC_NEXT_H)
P.call("SUB_PUSH16")
P.emit("PC_SET", a=OP0, b=OP1, opt=0)
P.emit("RETIRE")

P.label("CALL_CC")
P.emit("EVAL_CC", opt=0)
P.jif("CCF", "CALL_CC_SKIP")
mov(T6, PC_NEXT_L); mov(T7, PC_NEXT_H)
P.call("SUB_PUSH16")
P.emit("PC_SET", a=OP0, b=OP1, opt=0)
P.emit("RETIRE")
P.label("CALL_CC_SKIP")
P.emit("RETIRE")

P.label("RET")
pop_temps()
P.emit("PC_SET", a=T6, b=T7, opt=0)
P.emit("RETIRE")

P.label("RET_CC")
P.emit("EVAL_CC", opt=0)
P.jif("CCF", "RET_CC_SKIP")
pop_temps()
P.emit("PC_SET", a=T6, b=T7, opt=0)
P.emit("RETIRE")
P.label("RET_CC_SKIP")
P.emit("RETIRE")

P.label("RST")
mov(T6, PC_NEXT_L); mov(T7, PC_NEXT_H)
P.call("SUB_PUSH16")
P.emit("PC_SET", opt=3)
P.emit("RETIRE")

# PUSH/POP
P.label("PUSH_BC")
push_pair(C, B, "BC"); P.emit("RETIRE")
P.label("POP_BC")
pop_pair(C, B, "BC"); P.emit("RETIRE")
P.label("PUSH_DE")
push_pair(E, D, "DE"); P.emit("RETIRE")
P.label("POP_DE")
pop_pair(E, D, "DE"); P.emit("RETIRE")
P.label("PUSH_HLIDX")
push_pair(IDXL, IDXH, "HLIDX"); P.emit("RETIRE")
P.label("POP_HLIDX")
pop_pair(IDXL, IDXH, "HLIDX"); P.emit("RETIRE")
P.label("PUSH_AF")
push_pair(F, A, "AF"); P.emit("RETIRE")
P.label("POP_AF")
pop_pair(F, A, "AF"); P.emit("RETIRE")

# IN/OUT
P.label("OUT_N_A")
P.emit("IO_WR", a=A, b=OP0, opt=0)
P.emit("RETIRE")
P.label("IN_A_N")
P.emit("IO_RD", a=A, b=OP0, opt=0)
P.emit("RETIRE")

# DI/EI (privileged on Z280)
P.label("DI")
P.jif("USER", "TRAP_PRIV")
P.emit("CTL_RD", a=T0, opt=1)
P.emit("CTL_RD", a=T1, opt=1 | 8)
alu(T0, V_80, F_AND, noflags=True)
P.emit("CTL_WR", a=T0, opt=1)
P.emit("RETIRE")

P.label("EI")
P.jif("USER", "TRAP_PRIV")
P.emit("CTL_RD", a=T0, opt=1)
P.emit("CTL_RD", a=T1, opt=1 | 8)
alu(T0, V_7F, F_OR, noflags=True)
P.emit("CTL_WR", a=T0, opt=1)
P.emit("RETIRE")

# CB prefix: one microcoded routine for all CB entries
P.label("CB_EXEC")
P.jif("PFX_Z", "CB_PLAIN")
# indexed DD/FD CB: effective address from IDX + OP0 (disp)
mar_set(IDXL, IDXH)
P.emit("MAR_ADD8", a=OP0)
mem_rd(T0)
P.emit("ALU_CB", a=T0)
P.jif("CB_BIT", "CB_IDX_RET")
mem_wr(T0)
P.label("CB_IDX_RET")
P.emit("RETIRE")
P.label("CB_PLAIN")
P.jif("CB_REG", "CB_REG_PATH")
# plain CB memory (HL)
mar_set(IDXL, IDXH)
mem_rd(T0)
P.emit("ALU_CB", a=T0)
P.jif("CB_BIT", "CB_MEM_RET")
mem_wr(T0)
P.label("CB_MEM_RET")
P.emit("RETIRE")
P.label("CB_REG_PATH")
P.emit("ALU_CB", a=CBREG)
P.emit("RETIRE")

# ED prefix
P.label("ED_NEG_A")
alu(A, V_ZERO, F_NEG)
P.emit("RETIRE")

P.label("ED_RETN")
P.call("SUB_POP16")
P.emit("PC_SET", a=T6, b=T7, opt=0)
P.emit("RETIRE")

P.label("ED_LDCTL_RD")
P.jif("USER", "TRAP_PRIV")
P.emit("CTL_RD", a=L, opt=0)
P.emit("CTL_RD", a=H, opt=8)
P.emit("RETIRE")

P.label("ED_LDCTL_WR")
P.jif("USER", "TRAP_PRIV")
P.emit("CTL_WR", a=4, opt=0)            # HL pair base = L=4
P.emit("RETIRE")

P.label("ED_LDCTL_RD_USP")
P.jif("USER", "TRAP_PRIV")
mov(L, SP2L); mov(H, SP2H)
P.emit("RETIRE")
P.label("ED_LDCTL_WR_USP")
P.jif("USER", "TRAP_PRIV")
mov(SP2L, L); mov(SP2H, H)
P.emit("RETIRE")

P.label("ED_SC")
P.jmp("TRAP_SC")

P.label("ED_RETIL")
P.jif("USER", "TRAP_PRIV")
# pop 4 bytes: MSR (T0/T1), PC (T2/T3)
mar_set(SPL, SPH)
mem_rd(T0)
P.emit("MAR_INC")
mem_rd(T1)
P.emit("MAR_INC")
mem_rd(T2)
P.emit("MAR_INC")
mem_rd(T3)
P.emit("MAR_INC")
mov(SPL, MAR_L); mov(SPH, MAR_H)
P.emit("CTL_WR", a=T0, opt=1)          # MSR, auto stack swap
P.emit("PC_SET", a=T2, b=T3, opt=0)
P.emit("RETIRE")

P.label("ED_OUTW")
P.emit("IO_WR", a=4, b=C, opt=3)       # word, port C, data HL
P.emit("RETIRE")
P.label("ED_INW")
P.emit("IO_RD", a=4, b=C, opt=3)
P.emit("RETIRE")

P.label("ED_OTIRW")
# save flags, then write B words from HL to port C, incrementing HL and
# decrementing B until zero (monitor uses this to load PDRs).
mov(T6, F)
P.label("OTIRW_LOOP")
P.emit("IO_WR", a=4, b=C, opt=3)
# HL++
inc16(L, H, "OTIRW_HL")
# B--
alu(B, V_ONE, F_SUB)
P.jif("NZ", "OTIRW_LOOP")
mov(F, T6)
P.emit("RETIRE")

P.label("ED_IM0")
mov(T0, V_ZERO); P.emit("CTL_WR", a=T0, opt=7); P.emit("RETIRE")
P.label("ED_IM1")
mov(T0, V_ONE); P.emit("CTL_WR", a=T0, opt=7); P.emit("RETIRE")
P.label("ED_IM2")
mov(T0, V_TWO); P.emit("CTL_WR", a=T0, opt=7); P.emit("RETIRE")
P.label("ED_IM3")
mov(T0, V_THREE); P.emit("CTL_WR", a=T0, opt=7); P.emit("RETIRE")

# ----------------------------------------------------------------------
# decoder tables
# ----------------------------------------------------------------------
base = {}
extra = {}

def B(op, label, n=0):
    base[op] = label
    extra[(0, op)] = n

# fixed opcodes
B(0x00, "OP_NOP")
B(0x01, "LD_BC_NN", 2)
B(0x11, "LD_DE_NN", 2)
B(0x21, "LD_HL_NN", 2)
B(0x31, "LD_SP_NN", 2)
B(0x02, "LD_BC_A")
B(0x12, "LD_DE_A")
B(0x0A, "LD_A_BC")
B(0x1A, "LD_A_DE")
B(0x22, "LD_NN_HL", 2)
B(0x2A, "LD_HL_NN_MEM", 2)
B(0x32, "LD_NN_A", 2)
B(0x3A, "LD_A_NN", 2)

B(0x03, "INC_BC"); B(0x13, "INC_DE"); B(0x23, "INC_HLIDX"); B(0x33, "INC_SP")
B(0x0B, "DEC_BC"); B(0x1B, "DEC_DE"); B(0x2B, "DEC_HLIDX"); B(0x3B, "DEC_SP")

for r in range(8):
    if r == 6:
        continue
    B((r << 3) | 0x04, "INC_R%d" % r)
    B((r << 3) | 0x05, "DEC_R%d" % r)
    B((r << 3) | 0x06, "LD_R%d_N" % r, 1)
B(0x34, "INC_M")
B(0x35, "DEC_M")
B(0x36, "LD_MEM_N", 1)
# r=6 does not have LD r,n other than memory form

B(0x07, "OP_RLCA"); B(0x0F, "OP_RRCA")
B(0x17, "OP_RLA"); B(0x1F, "OP_RRA")
B(0x27, "OP_DAA"); B(0x2F, "OP_CPL")
B(0x37, "OP_SCF"); B(0x3F, "OP_CCF")
B(0x08, "EX_AF")
B(0x10, "DJNZ", 1)
B(0x18, "JR_E", 1)
for op in (0x20, 0x28, 0x30, 0x38):
    B(op, "JR_CC", 1)

# 0x40..0x7f
for op in range(0x40, 0x80):
    if op == 0x76:
        B(op, "OP_HALT")
        continue
    dst = (op >> 3) & 7
    src = op & 7
    if dst == 6:
        B(op, "LD_MEM_R%d" % src)
    elif src == 6:
        B(op, "LD_R%d_MEM" % dst)
    else:
        B(op, "LD_%02X" % op)

# ALU block: one shared entry, dynamic op from IR
for op in range(0x80, 0xC0):
    B(op, "ALU_MAIN")

# 0xc0..0xff
for op in (0xC0, 0xC8, 0xD0, 0xD8, 0xE0, 0xE8, 0xF0, 0xF8):
    B(op, "RET_CC")
for op, lab in ((0xC1, "POP_BC"), (0xD1, "POP_DE"),
                (0xE1, "POP_HLIDX"), (0xF1, "POP_AF")):
    B(op, lab)
for op, lab in ((0xC5, "PUSH_BC"), (0xD5, "PUSH_DE"),
                (0xE5, "PUSH_HLIDX"), (0xF5, "PUSH_AF")):
    B(op, lab)
for op in (0xC2, 0xCA, 0xD2, 0xDA, 0xE2, 0xEA, 0xF2, 0xFA):
    B(op, "JP_CC", 2)
B(0xC3, "JP_NN", 2)
for op in (0xC4, 0xCC, 0xD4, 0xDC, 0xE4, 0xEC, 0xF4, 0xFC):
    B(op, "CALL_CC", 2)
B(0xCD, "CALL_NN", 2)
for op in (0xC6, 0xCE, 0xD6, 0xDE, 0xE6, 0xEE, 0xF6, 0xFE):
    B(op, "ALU_IMM", 1)
for op in (0xC7, 0xCF, 0xD7, 0xDF, 0xE7, 0xEF, 0xF7, 0xFF):
    B(op, "RST")
B(0xC9, "RET")
B(0xD3, "OUT_N_A", 1)
B(0xD9, "OP_EXX")
B(0xDB, "IN_A_N", 1)
B(0xE9, "JP_HL")
B(0xEB, "EX_DE_HL")
B(0xF9, "LD_SP_HL")
B(0xF3, "DI")
B(0xFB, "EI")

# ----------------------------------------------------------------------
# indexed (DD/FD) table
# ----------------------------------------------------------------------
indexed = {}
idx_extra = {}
MEM_HL_OPS = set()
for op in (0x34, 0x35, 0x36):
    MEM_HL_OPS.add(op)
for op in range(0x40, 0x80):
    if op == 0x76:
        continue
    dst = (op >> 3) & 7
    src = op & 7
    if dst == 6 or src == 6:
        MEM_HL_OPS.add(op)
for op in range(0x86, 0xC0, 8):
    MEM_HL_OPS.add(op)

for op in range(256):
    lab = base.get(op, "UNIMPL")
    n = extra.get((0, op), 0)
    if op in MEM_HL_OPS:
        n += 1
        if op == 0x36:
            lab = "LD_MEM_N_IDX"
    indexed[op] = lab
    idx_extra[op] = n

# ED table
ed = {}
ed_extra = {}
def E(op, label, n=0):
    ed[op] = label
    ed_extra[op] = n

for op in (0x44, 0x54, 0x5C, 0x74, 0x7C):
    E(op, "ED_NEG_A")
for op in (0x45, 0x4D, 0x5D, 0x75, 0x7D):
    E(op, "ED_RETN")
E(0x46, "ED_IM0"); E(0x4E, "ED_IM3"); E(0x56, "ED_IM1"); E(0x5E, "ED_IM2")
E(0x55, "ED_RETIL")
E(0x66, "ED_LDCTL_RD")
E(0x6E, "ED_LDCTL_WR")
E(0x71, "ED_SC", 2)
E(0x87, "ED_LDCTL_RD_USP")
E(0x8F, "ED_LDCTL_WR_USP")
E(0xB7, "ED_INW")
E(0xBF, "ED_OUTW")
E(0x93, "ED_OTIRW")

# CB table: every opcode goes to CB_EXEC
cb = {op: "CB_EXEC" for op in range(256)}
cb_extra = {op: 0 for op in range(256)}

code = P.resolve()

# ----------------------------------------------------------------------
# emit microcode hex
# ----------------------------------------------------------------------
def pack(op, a, b, opt, cond, tgt):
    return (op | (a << 5) | (b << 11) | (opt << 17) |
            (cond << 24) | (tgt << 29))

# full 40-bit image for inspection, plus 20-bit halves used by the
# two M9K-friendly ROM arrays in z280_tiny.v
nop = pack(OP["NOP"], 0, 0, 0, 0, 0)
words = [pack(*row) for row in code] + [nop] * (1024 - len(code))
with open(os.path.join(RTL, "z280_ucode.hex"), "w") as f:
    for v in words:
        f.write("%010x\n" % v)
with open(os.path.join(RTL, "z280_ucode_lo.hex"), "w") as f:
    for v in words:
        f.write("%05x\n" % (v & 0xfffff))
with open(os.path.join(RTL, "z280_ucode_hi.hex"), "w") as f:
    for v in words:
        f.write("%05x\n" % ((v >> 20) & 0xfffff))

# ----------------------------------------------------------------------
# emit decoder hex 1024 x 16-bit: {2'b0, extra[2:0], entry[10:0]}
# ----------------------------------------------------------------------
def resolve_map(m, labels):
    return {k: labels[v] if isinstance(v, str) else v for k, v in m.items()}

tables = [
    (resolve_map(base, P.labels), extra),
    (resolve_map(indexed, P.labels), {(1, k): v for k, v in idx_extra.items()}),
    (resolve_map(ed, P.labels), {(2, k): v for k, v in ed_extra.items()}),
    (resolve_map(cb, P.labels), {(3, k): v for k, v in cb_extra.items()}),
]

with open(os.path.join(RTL, "z280_decode.hex"), "w") as f:
    for t in range(4):
        m, ex = tables[t]
        for op in range(256):
            lab = m.get(op, P.labels["UNIMPL"])
            n = ex.get((t, op), 0)
            f.write("%04x\n" % ((lab & 0x7ff) | ((n & 7) << 11)))

# ----------------------------------------------------------------------
# emit small Verilog include with trap entry addresses
# ----------------------------------------------------------------------
with open(os.path.join(RTL, "z280_defs.vh"), "w") as f:
    f.write("// generated by gen/gen_core.py\n")
    f.write("localparam [10:0] UADDR_TRAP_PRIV = %d;\n" %
            P.labels["TRAP_PRIV"])
    f.write("localparam [10:0] UADDR_TRAP_ACCESS = %d;\n" %
            P.labels["TRAP_ACCESS_CUR"])
    f.write("localparam [10:0] UADDR_UNIMPL = %d;\n" %
            P.labels["UNIMPL"])

print("microcode words:", len(code), "max address:", len(code) - 1)
print("trap entries: priv=%d access=%d" %
      (P.labels["TRAP_PRIV"], P.labels["TRAP_ACCESS_CUR"]))
