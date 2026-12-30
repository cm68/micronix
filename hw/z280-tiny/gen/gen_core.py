#!/usr/bin/env python3
"""Microcode and decoder generator for the space-efficient z280-tiny core.

The CPU is a two-part machine:
  * a sequential front end fetches/decodes an instruction into a bundle
    (prefix, opcode, up to three operand bytes, pc start/next);
  * a microcoded engine executes the bundle from a control-store ROM.

This script writes rtl/z280_ucode.hex (48-bit microinstructions),
rtl/z280_decode.hex (2048 x 16-bit decoder table) and rtl/z280_defs.vh.
"""

import os

HERE = os.path.dirname(os.path.abspath(__file__))
RTL = os.path.join(HERE, "..", "rtl")

# ----------------------------------------------------------------------
# microinstruction format (48 bits)
#   bits  0.. 4  op
#   bits  5..10  a
#   bits 11..16  b
#   bits 17..23  opt
#   bits 24..29  cond (6 bits, up to 64 conditions)
#   bits 30..41  target / branch or call target (12 bits, 4096 words)
#   bits 42..43  useq: 0 none, 1 call, 2 uret, 3 retire
#   bits 44..47  hctl: bit0 result->MAR, bit1 result->PC
# ----------------------------------------------------------------------
OPS = [
    "NOP", "MOV", "MAR_SET", "MAR_INC", "MAR_DEC", "MAR_ADD8",
    "MAR_TRAP", "MEM_RD", "MEM_WR", "IO_RD", "IO_WR",
    "ALU", "ALU_IR", "ALU_CB", "EVAL_CC", "CTL_RD", "CTL_WR",
    "SET_TRAP", "PC_SET", "SWAP_SP", "UCALL", "URET", "RETIRE",
    "HALT", "FORCE_SYS", "INTA", "SET_TRAP_PC", "MAR_TRAP_PC",
    "FORCE_USER", "FORCE_UPROG", "RD_DYN", "WB_ABORT"
]
OP = {name: i for i, name in enumerate(OPS)}

CONDS = [
    "NEVER", "ALWAYS", "Z", "NZ", "C", "NC", "IM0", "IM1", "P", "M",
    "USER", "SYS", "FAULT", "IO_PRIV", "IM2", "PFX_Z",
    "CCT", "CCF", "HASR", "HASR_N", "CB_BIT", "CB_REG", "IR_MEM",
    "ISRVEC", "IM3", "IFF", "NOCLRSSP", "BLK_DEC", "BLK_REP",
    "BLK_OUT", "BLK_WORD", "MUL_MEM", "CB_NZ", "CB_TSET"
]
COND = {name: i for i, name in enumerate(CONDS)}
# same encodings as the raw IR bit conditions, named for ISA decode
COND["IR_BIT3"] = COND["BLK_DEC"]
COND["IR_BIT4"] = COND["BLK_REP"]
COND["IR_BIT0"] = COND["BLK_OUT"]
COND["IR_BIT5N"] = COND["BLK_WORD"]
SEQ = COND["NEVER"]
ALW = COND["ALWAYS"]

# ALU function codes (opt[4:0]); opt[5]=1 means no flags
F_ADD, F_ADC, F_SUB, F_SBC, F_AND, F_XOR, F_OR, F_CP = range(8)
F_INC, F_DEC, F_NEG, F_CPL = 8, 9, 10, 11
F_RLC, F_RRC, F_RL, F_RR, F_SLA, F_SRA, F_SRL, F_SLL = range(12, 20)
F_RLCA, F_RRCA, F_RLA, F_RRA = 20, 21, 22, 23
F_SCF, F_CCF, F_DAA = 24, 25, 26
F_ADD16P = 27

# register-file byte addresses (pairs are even base, low then high)
C, B, E, D, L, H, F, A = 0, 1, 2, 3, 4, 5, 6, 7
Cp, Bp, Ep, Dp, Lp, Hp, Fp, Ap = 8, 9, 10, 11, 12, 13, 14, 15
IXL, IXH, IYL, IYH = 16, 17, 18, 19
SPL, SPH = 20, 21
SP2L, SP2H = 22, 23
T0, T1, T2, T3, T4, T5, T6, T7 = range(24, 32)


# virtual sources (6-bit source index)
OP0, OP1, V_I, V_R = 32, 33, 34, 35
V_D0, V_40 = 36, 37
PC_NEXT_L, V_66 = 38, 39
V_ZERO, V_ONE, V_04 = 40, 41, 42
V_EDREG, V_10 = 43, 44
IDXL, IDXH = 45, 46
IRSRC, CBREG, V_E9 = 47, 48, 49
CUR_PC_L, V_DYNRR = 50, 51
V_TWO, V_THREE, V_7F, V_80, V_BF = 52, 53, 54, 55, 56
V_FE, V_70, V_FD = 57, 58, 59
V_11, OP2, V_0F, V_F0 = 60, 61, 62, 63
# 16-bit pair register bases (same low-byte code selects the pair)
P_BC, P_DE, P_HL, P_AF = C, E, L, F
P_BCp, P_DEp, P_HLp, P_AFp = Cp, Ep, Lp, Fp
P_IX, P_IY = IXL, IYL
P_SSP, P_USP = SPL, SP2L
P_T01, P_T23, P_T45, P_T67 = T0, T2, T4, T6
P_HLIDX = IDXL          # dynamic HL/IX/IY pair (virtual source)

# Z80 r field -> register, with H/L as protocol-dependent IDX virtuals
R8 = [B, C, D, E, IDXH, IDXL, -1, A]
# memory-form r field uses fixed H/L (not IXH/IXL)
R8M = [B, C, D, E, H, L, -1, A]

# condition codes from an opcode field
# standard cc: 0 NZ, 1 Z, 2 NC, 3 C, 4 PO, 5 PE, 6 P, 7 M
# JR layouts: 0 NZ, 1 Z, 2 NC, 3 C

SEQ_NONE, SEQ_CALL, SEQ_URET, SEQ_RETIRE = 0, 1, 2, 3
H_MAR, H_PC = 1, 2

class Asm:
    def __init__(self):
        self.code = []
        self.labels = {}
        self.fix = []  # (index, label)
        self.label_at = set()
        self.last_res_pair = None

    def label(self, name):
        if name in self.labels:
            raise RuntimeError("duplicate label " + name)
        self.labels[name] = len(self.code)
        self.label_at.add(len(self.code))
        self.last_res_pair = None

    def _attach_ok(self):
        return (bool(self.code) and len(self.code) not in self.label_at and
                self.code[-1][6] == SEQ_NONE and
                self.code[-1][0] not in (OP["UCALL"], OP["URET"],
                                         OP["RETIRE"]))

    def _set_target(self, idx, tgt):
        if isinstance(tgt, str):
            self.fix.append((idx, tgt))
            self.code[idx][5] = 0
        else:
            self.code[idx][5] = tgt & 4095

    def emit(self, op, a=0, b=0, opt=0, cond=SEQ, tgt=0,
             useq=SEQ_NONE, hctl=0):
        if isinstance(op, str):
            op = OP[op]
        if isinstance(cond, str):
            cond = COND[cond]
        if op == OP["RETIRE"] and useq == SEQ_NONE:
            if (self._attach_ok() and self.code[-1][4] in
                    (SEQ, COND["FAULT"])):
                # Retire rides on the final operation.  If the same word
                # also branches (e.g. a memory fault), the branch wins and
                # the instruction retires only on the fall-through path.
                self.code[-1][6] = SEQ_RETIRE
                self.last_res_pair = None
                return len(self.code) - 1
        idx = len(self.code)
        if isinstance(tgt, str):
            self.fix.append((idx, tgt))
            tgt = 0
        self.code.append([op, a & 63, b & 63, opt & 127, cond & 63,
                          tgt & 4095, useq & 3, hctl & 15])
        self.last_res_pair = None
        return idx

    def jmp(self, label):
        if self._attach_ok() and self.code[-1][4] == SEQ:
            self._set_target(len(self.code) - 1, label)
            self.code[-1][4] = ALW
            self.last_res_pair = None
            return len(self.code) - 1
        return self.emit("NOP", cond=ALW, tgt=label)

    def jif(self, cond, label):
        if isinstance(cond, str):
            cond = COND[cond]
        if self._attach_ok() and self.code[-1][4] == SEQ:
            self._set_target(len(self.code) - 1, label)
            self.code[-1][4] = cond
            self.last_res_pair = None
            return len(self.code) - 1
        return self.emit("NOP", cond=cond, tgt=label)

    def call(self, label):
        if self._attach_ok() and self.code[-1][4] == SEQ and self.code[-1][5] == 0:
            self.code[-1][6] = SEQ_CALL
            self._set_target(len(self.code) - 1, label)
            self.last_res_pair = None
            return len(self.code) - 1
        return self.emit("UCALL", tgt=label)

    def uret(self):
        if self._attach_ok():
            self.code[-1][6] = SEQ_URET
            self.last_res_pair = None
            return len(self.code) - 1
        return self.emit("URET")

    def resolve(self):
        for idx, label in self.fix:
            if label not in self.labels:
                raise RuntimeError("undefined label " + label)
            self.code[idx][5] = self.labels[label]
        if len(self.code) > 4096:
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

W16 = 0x40

# Embedded effective-address modes for MEM_RD/MEM_WR (encoded in opt[6:3];
# the base register/source index is passed in the microinstruction's b field).
EA_MAR, EA_BASE, EA_D8, EA_D16, EA_IMM16, EA_IDX, EA_HOLD = range(7)

def mov16(dst, src):
    P.emit("MOV", a=dst, b=src, opt=W16)
    P.last_res_pair = dst

def alu16(dst, src, func, noflags=False):
    opt = (func & 31) | W16 | (32 if noflags else 0)
    P.emit("ALU", a=dst, b=src, opt=opt)
    P.last_res_pair = dst

def mar_set16(src):
    if (P._attach_ok() and P.last_res_pair == src and
            P.code[-1][4] == SEQ and (P.code[-1][7] & H_MAR) == 0):
        P.code[-1][7] |= H_MAR
        P.last_res_pair = None
        return
    P.emit("MAR_SET", a=src, opt=W16)

def mar_add16(src):
    P.emit("MAR_ADD8", a=src, opt=W16)

def rd_dyn16(dst):
    P.emit("RD_DYN", a=dst, opt=W16 | 1)
    P.last_res_pair = dst

def ctl_rd16(dst, sel=0):
    P.emit("CTL_RD", a=dst, opt=W16 | (sel & 7))
    P.last_res_pair = dst

def pc_set16(src):
    if (P._attach_ok() and P.last_res_pair == src and
            P.code[-1][4] == SEQ and (P.code[-1][7] & H_PC) == 0):
        P.code[-1][7] |= H_PC
        P.last_res_pair = None
        return
    P.emit("PC_SET", a=src, opt=W16)

def inc16_pair(pair):
    alu16(pair, V_ZERO, F_INC, noflags=True)

def dec16_pair(pair):
    alu16(pair, V_ZERO, F_DEC, noflags=True)

def mar_set(lo, hi):
    P.emit("MAR_SET", a=lo, b=hi)

def mem_rd(dst, phys=False, on_fault="TRAP_ACCESS_CUR", nocache=False,
           inc=False, ea=EA_MAR, base=0):
    # Fault branch, MAR update and optional embedded effective-address
    # calculation are carried by the memory micro-op itself; no separate
    # condition, address-setup or MAR-increment word is spent.
    opt = ((1 if phys else 0) | (2 if nocache else 0) |
           (4 if inc else 0) | ((ea & 15) << 3))
    P.emit("MEM_RD", a=dst, b=base, opt=opt, cond="FAULT", tgt=on_fault)

def mem_wr(src, phys=False, on_fault="TRAP_ACCESS_CUR", inc=False,
           ea=EA_MAR, base=0):
    opt = ((1 if phys else 0) | (4 if inc else 0) | ((ea & 15) << 3))
    P.emit("MEM_WR", a=src, b=base, opt=opt, cond="FAULT", tgt=on_fault)

def ea_pair_mar(base, index):
    """Compute MAR = base + index using the main ALU and horizontal MAR load."""
    mov16(P_T23, base)
    alu16(P_T23, index, F_ADD, noflags=True)
    mar_set16(P_T23)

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

def push_pair(pair, tag):
    mov16(P_T67, pair)
    P.call("SUB_PUSH16")

def pop_pair(pair, tag):
    P.call("SUB_POP16")
    mov16(pair, P_T67)

# ----------------------------------------------------------------------
# shared microcode subroutines
# ----------------------------------------------------------------------
P.label("UNIMPL")
P.emit("RETIRE")

P.label("FAULT_FATAL")
P.emit("HALT")
P.emit("RETIRE")

P.label("SUB_PUSH16")
alu16(SPL, V_TWO, F_SUB, noflags=True)
mem_wr(T6, on_fault="FAULT_FATAL", inc=True, ea=EA_BASE, base=SPL)
mem_wr(T7, on_fault="FAULT_FATAL")
P.uret()

P.label("SUB_POP16")
mem_rd(T6, on_fault="TRAP_ACCESS_CUR", inc=True, ea=EA_BASE, base=SPL)
mem_rd(T7, on_fault="TRAP_ACCESS_CUR")
alu16(SPL, V_TWO, F_ADD, noflags=True)
P.uret()

P.label("SUB_EA_IDX")
# The prefix check rides on the MAR_SET word: no separate condition word.
P.emit("MAR_SET", a=P_HLIDX, opt=W16, cond="PFX_Z", tgt="EA_IDX_DONE")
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
def set_trap(vec, has_reason=0, clear_ssp=0):
    P.emit("SET_TRAP", opt=vec, b=(1 if has_reason else 0) | (2 if clear_ssp else 0))

P.label("TRAP_BREAK")
P.emit("WB_ABORT", opt=0)
mov16(P_T23, CUR_PC_L)
set_trap(0x40, clear_ssp=1)
P.jmp("TRAP_COMMON")

P.label("TRAP_PRIV")
P.emit("WB_ABORT", opt=0)               # inhibit faulting instruction writeback
mov16(P_T23, CUR_PC_L)
set_trap(0x54)
P.jmp("TRAP_COMMON")

P.label("TRAP_ACCESS_CUR")
P.emit("WB_ABORT", opt=0)               # inhibit faulting instruction writeback
mov16(P_T23, CUR_PC_L)
set_trap(0x4c)
P.jmp("TRAP_COMMON")

P.label("TRAP_SINGLE")
mov16(P_T23, CUR_PC_L)
set_trap(0x3c, clear_ssp=1)
P.jmp("TRAP_COMMON")

P.label("TRAP_DIV")
# divide exceptions keep the reason flags in F but inhibit register writes
P.emit("WB_ABORT", opt=1)
mov16(P_T23, CUR_PC_L)
set_trap(0x44)
P.jmp("TRAP_COMMON")

P.label("TRAP_SC")
mov16(P_T23, PC_NEXT_L)
mov16(P_T01, OP0)
set_trap(0x50, has_reason=1)
P.jmp("TRAP_COMMON")

P.label("TRAP_NMI")
mov16(P_T23, CUR_PC_L)
set_trap(0x04)
P.jmp("TRAP_COMMON")

P.label("TRAP_INT")
P.jif("IM3", "TRAP_INT_IM3")
# IM 0/1/2: save only PC on the system stack, switch to system mode
# with interrupts disabled, and vector without an MSR/reason frame.
P.emit("FORCE_SYS")
mov16(P_T67, CUR_PC_L)
P.call("SUB_PUSH16")
ctl_rd16(P_T45, 1)
mov(T4, V_ZERO)                        # clear MSR E (interrupt mask)
alu(T5, V_FE, F_AND, noflags=True)     # clear SS (bit 8)
alu(T5, V_BF, F_AND, noflags=True)     # clear US (bit 14)
P.emit("CTL_WR", a=T4, opt=1)
P.jif("IM0", "TRAP_INT_IM0")
P.jif("IM2", "TRAP_INT_IM2")
# IM 1: fixed RST 38 vector
mov(T1, V_70)
alu(T1, V_ZERO, F_SRL, noflags=True)   # 0x38
mov(T2, T1)
mov(T3, V_ZERO)
pc_set16(P_T23)
P.emit("RETIRE")
P.label("TRAP_INT_IM0")
P.emit("INTA", a=T0)
mov(T2, V_70)
alu(T2, V_ZERO, F_SRL, noflags=True)   # 0x38
mov(T3, T2)
alu(T3, V_ZERO, F_CPL, noflags=True)   # 0xC7
mov(T1, T0)
alu(T1, T3, F_AND)
alu(T1, T3, F_CP)
P.jif("Z", "TRAP_INT_IM0_RST")
mov16(P_T23, V_66)
pc_set16(P_T23)
P.emit("RETIRE")
P.label("TRAP_INT_IM0_RST")
mov(T1, V_70)
alu(T1, V_ZERO, F_SRL, noflags=True)   # 0x38
mov(T2, T0)
alu(T2, T1, F_AND, noflags=True)
mov(T3, V_ZERO)
pc_set16(P_T23)
P.emit("RETIRE")
P.label("TRAP_INT_IM2")
P.emit("INTA", a=T0)
mov(T2, T0)
mov(T3, V_I)
mar_set16(P_T23)
mem_rd(T0, inc=True)
mem_rd(T1)
mov16(P_T23, P_T01)
pc_set16(P_T23)
P.emit("RETIRE")

P.label("TRAP_INT_IM3")
P.emit("INTA", a=T0)
mov(T1, V_ZERO)
mov16(P_T23, CUR_PC_L)
P.jif("ISRVEC", "TRAP_INT_VEC")
set_trap(0x08, has_reason=1)
P.jmp("TRAP_COMMON")
P.label("TRAP_INT_VEC")
mov(T6, T0)
alu(T6, V_FE, F_AND, noflags=True)
alu(T6, V_70, F_ADD, noflags=True)
set_trap(0x08, has_reason=1)
P.emit("SET_TRAP_PC", a=T6)
P.jmp("TRAP_COMMON")

P.label("TRAP_INT_DMA")
# On-chip DMA interrupt: always interrupt mode 3, no INTA cycle.  The
# front end supplies the vector table offset in bundle op0.
mov(T0, OP0)
mov(T1, V_ZERO)
mov16(P_T23, CUR_PC_L)
P.emit("SET_TRAP", a=T0, opt=0, b=5)   # dynamic vector, has_reason
P.jmp("TRAP_COMMON")

P.label("TRAP_COMMON")
# stack saves during trap entry are system-mode data and use the system
# stack even if the old MSR still says user mode
P.emit("FORCE_SYS")
# old MSR into T4/T5
ctl_rd16(P_T45, 1)
P.jif("NOCLRSSP", "TRAP_NO_CLRSSP")
alu(T5, V_FD, F_AND, noflags=True)     # clear SSP (MSR bit 9 = high byte bit 1)
P.label("TRAP_NO_CLRSSP")
# push saved PC
mov16(P_T67, P_T23)
P.call("SUB_PUSH16")
# push old MSR
mov16(P_T67, P_T45)
P.call("SUB_PUSH16")
# push reason if present
P.jif("HASR_N", "TRAP_NO_REASON")
mov16(P_T67, P_T01)
P.call("SUB_PUSH16")
P.label("TRAP_NO_REASON")
# physical trap-vector table read (MSR at trap_vec, PC at trap_vec_pc)
P.emit("MAR_TRAP")
mem_rd(T4, phys=True, on_fault="FAULT_FATAL", inc=True)   # new MSR low
mem_rd(T5, phys=True, on_fault="FAULT_FATAL")   # new MSR high
P.emit("MAR_TRAP_PC")
mem_rd(T2, phys=True, on_fault="FAULT_FATAL", inc=True)   # new PC low
mem_rd(T3, phys=True, on_fault="FAULT_FATAL")   # new PC high
P.emit("CTL_WR", a=T4, opt=1 | 8)      # new MSR raw
pc_set16(P_T23)
P.emit("RETIRE")

# ----------------------------------------------------------------------
# simple routines
# ----------------------------------------------------------------------
P.label("OP_NOP")
P.emit("RETIRE")

P.label("OP_PCACHE")
P.emit("NOP", opt=1)
P.emit("RETIRE")

P.label("OP_HALT")
mov(T7, F)                             # preserve flags for normal HALT
ctl_rd16(P_T01, 1)                     # current MSR
mov(T2, T1)
alu(T2, V_10, F_AND)                   # high byte bit 4 = MSR_BH
P.jif("NZ", "TRAP_BREAK")
P.jif("USER", "TRAP_PRIV")
mov(F, T7)
P.emit("HALT")
P.emit("RETIRE")

P.label("LD_BC_NN")
mov16(P_BC, OP0); P.emit("RETIRE")
P.label("LD_DE_NN")
mov16(P_DE, OP0); P.emit("RETIRE")
P.label("LD_HL_NN")
mov16(P_HLIDX, OP0); P.emit("RETIRE")
P.label("LD_SP_NN")
mov16(SPL, OP0); P.emit("RETIRE")

P.label("LD_BC_A")
mem_wr(A, ea=EA_BASE, base=P_BC); P.emit("RETIRE")
P.label("LD_DE_A")
mem_wr(A, ea=EA_BASE, base=P_DE); P.emit("RETIRE")
P.label("LD_A_BC")
mem_rd(A, ea=EA_BASE, base=P_BC); P.emit("RETIRE")
P.label("LD_A_DE")
mem_rd(A, ea=EA_BASE, base=P_DE); P.emit("RETIRE")

P.label("LD_NN_HL")
mov16(P_T01, P_HLIDX)
mem_wr(T0, inc=True, ea=EA_IMM16)
mem_wr(T1)
P.emit("RETIRE")

P.label("LD_HL_NN_MEM")
mem_rd(T0, inc=True, ea=EA_IMM16)
mem_rd(T1)
mov16(P_HLIDX, P_T01)
P.emit("RETIRE")

P.label("LD_NN_A")
mem_wr(A, ea=EA_IMM16); P.emit("RETIRE")
P.label("LD_A_NN")
mem_rd(A, ea=EA_IMM16); P.emit("RETIRE")

# 16-bit inc/dec pairs (no flags)
def pair_incdec_label(name, pair, inc):
    P.label(name)
    if inc:
        inc16_pair(pair)
    else:
        dec16_pair(pair)
    P.emit("RETIRE")

pair_incdec_label("INC_BC", P_BC, True)
pair_incdec_label("DEC_BC", P_BC, False)
pair_incdec_label("INC_DE", P_DE, True)
pair_incdec_label("DEC_DE", P_DE, False)
pair_incdec_label("INC_HLIDX", P_HLIDX, True)
pair_incdec_label("DEC_HLIDX", P_HLIDX, False)
pair_incdec_label("INC_SP", SPL, True)
pair_incdec_label("DEC_SP", SPL, False)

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
    mem_rd(T0, ea=EA_IDX, base=P_HLIDX)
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
mem_wr(OP0, ea=EA_IDX, base=P_HLIDX)
P.emit("RETIRE")
P.label("LD_MEM_N_IDX")
mem_wr(OP1, ea=EA_D8, base=P_HLIDX)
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

# LD r,(HL) and LD (HL),r: shared base/indexed via embedded EA
for r in range(8):
    if r == 6:
        continue
    P.label("LD_R%d_MEM" % r)
    mem_rd(R8M[r], ea=EA_IDX, base=P_HLIDX)
    P.emit("RETIRE")
    P.label("LD_MEM_R%d" % r)
    mem_wr(R8M[r], ea=EA_IDX, base=P_HLIDX)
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
mem_rd(T0, ea=EA_IDX, base=P_HLIDX)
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
mov16(P_T67, P_AF)
mov16(P_AF, P_AFp)
mov16(P_AFp, P_T67)
P.emit("RETIRE")

P.label("OP_EXX")
for p, pp in ((P_BC, P_BCp), (P_DE, P_DEp), (P_HL, P_HLp)):
    mov16(P_T67, p)
    mov16(p, pp)
    mov16(pp, P_T67)
P.emit("RETIRE")

P.label("EX_DE_HL")
mov16(P_T67, P_DE)
mov16(P_DE, P_HLIDX)
mov16(P_HLIDX, P_T67)
P.emit("RETIRE")

P.label("LD_SP_HL")
mov16(SPL, P_HLIDX); P.emit("RETIRE")

P.label("JP_HL")
mar_set16(P_HLIDX)
P.emit("PC_SET", opt=2)
P.emit("RETIRE")

# branches / calls / returns
P.label("JP_NN")
pc_set16(OP0)
P.emit("RETIRE")

P.label("JP_CC")
P.emit("EVAL_CC", opt=0)
P.jif("CCF", "JP_CC_SKIP")
pc_set16(OP0)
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
mov16(P_T67, PC_NEXT_L)
P.call("SUB_PUSH16")
pc_set16(OP0)
P.emit("RETIRE")

P.label("CALL_CC")
P.emit("EVAL_CC", opt=0)
P.jif("CCF", "CALL_CC_SKIP")
mov16(P_T67, PC_NEXT_L)
P.call("SUB_PUSH16")
pc_set16(OP0)
P.emit("RETIRE")
P.label("CALL_CC_SKIP")
P.emit("RETIRE")

P.label("RET")
pop_temps()
pc_set16(P_T67)
P.emit("RETIRE")

P.label("RET_CC")
P.emit("EVAL_CC", opt=0)
P.jif("CCF", "RET_CC_SKIP")
pop_temps()
pc_set16(P_T67)
P.emit("RETIRE")
P.label("RET_CC_SKIP")
P.emit("RETIRE")

P.label("RST")
mov16(P_T67, PC_NEXT_L)
P.call("SUB_PUSH16")
P.emit("PC_SET", opt=3)
P.emit("RETIRE")

# PUSH/POP
P.label("PUSH_BC")
push_pair(P_BC, "BC"); P.emit("RETIRE")
P.label("POP_BC")
pop_pair(P_BC, "BC"); P.emit("RETIRE")
P.label("PUSH_DE")
push_pair(P_DE, "DE"); P.emit("RETIRE")
P.label("POP_DE")
pop_pair(P_DE, "DE"); P.emit("RETIRE")
P.label("PUSH_HLIDX")
push_pair(P_HLIDX, "HLIDX"); P.emit("RETIRE")
P.label("POP_HLIDX")
pop_pair(P_HLIDX, "HLIDX"); P.emit("RETIRE")
P.label("PUSH_AF")
push_pair(P_AF, "AF"); P.emit("RETIRE")
P.label("POP_AF")
pop_pair(P_AF, "AF"); P.emit("RETIRE")

# IN/OUT
P.label("OUT_N_A")
P.jif("IO_PRIV", "TRAP_PRIV")
P.emit("IO_WR", a=A, b=OP0, opt=0)
P.emit("RETIRE")
P.label("IN_A_N")
P.jif("IO_PRIV", "TRAP_PRIV")
P.emit("IO_RD", a=A, b=OP0, opt=0)
P.emit("RETIRE")

# DI/EI (privileged on Z280)
P.label("DI")
P.jif("USER", "TRAP_PRIV")
ctl_rd16(P_T01, 1)
alu(T0, V_80, F_AND, noflags=True)
P.emit("CTL_WR", a=T0, opt=1)
P.emit("RETIRE")

P.label("EI")
P.jif("USER", "TRAP_PRIV")
ctl_rd16(P_T01, 1)
alu(T0, V_7F, F_OR, noflags=True)
P.emit("CTL_WR", a=T0, opt=1)
P.emit("RETIRE")

# CB prefix: one microcoded routine for all CB entries
P.label("CB_EXEC")
P.jif("PFX_Z", "CB_PLAIN")
# indexed DD/FD CB: effective address from IDX + OP0 (disp)
P.jif("CB_TSET", "CB_IDX_TSET_RD")
mem_rd(T0, ea=EA_D8, base=P_HLIDX)
P.jmp("CB_IDX_AFTER_RD")
P.label("CB_IDX_TSET_RD")
mem_rd(T0, nocache=True, ea=EA_D8, base=P_HLIDX)
P.label("CB_IDX_AFTER_RD")
P.emit("ALU_CB", a=T0)
P.jif("CB_BIT", "CB_IDX_RET")
mem_wr(T0)
P.jif("CB_NZ", "CB_IDX_REG")
P.emit("RETIRE")
P.label("CB_IDX_REG")
mov(CBREG, T0)
P.label("CB_IDX_RET")
P.emit("RETIRE")
P.label("CB_PLAIN")
P.jif("CB_REG", "CB_REG_PATH")
# plain CB memory (HL)
P.jif("CB_TSET", "CB_MEM_TSET_RD")
mem_rd(T0, ea=EA_BASE, base=P_HLIDX)
P.jmp("CB_MEM_AFTER_RD")
P.label("CB_MEM_TSET_RD")
mem_rd(T0, nocache=True, ea=EA_BASE, base=P_HLIDX)
P.label("CB_MEM_AFTER_RD")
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
P.jif("USER", "TRAP_PRIV")
P.call("SUB_POP16")
pc_set16(P_T67)
P.emit("RETIRE")

P.label("ED_LDCTL_RD")
P.jif("USER", "TRAP_PRIV")
ctl_rd16(P_HLIDX, 0)
P.emit("RETIRE")

P.label("ED_LDCTL_WR")
P.jif("USER", "TRAP_PRIV")
P.emit("CTL_WR", a=P_HLIDX, opt=0)
P.emit("RETIRE")

P.label("ED_LDCTL_RD_USP")
P.jif("USER", "TRAP_PRIV")
mov16(P_HLIDX, P_USP)
P.emit("RETIRE")
P.label("ED_LDCTL_WR_USP")
P.jif("USER", "TRAP_PRIV")
mov16(P_USP, P_HLIDX)
P.emit("RETIRE")

P.label("ED_SC")
P.jmp("TRAP_SC")

P.label("ED_RETIL")
P.jif("USER", "TRAP_PRIV")
# pop 4 bytes: MSR (T0/T1), PC (T2/T3)
mem_rd(T0, inc=True, ea=EA_BASE, base=SPL)
mem_rd(T1, inc=True)
mem_rd(T2, inc=True)
mem_rd(T3)
alu16(SPL, V_04, F_ADD, noflags=True)
P.emit("CTL_WR", a=T0, opt=1)          # MSR, auto stack swap
pc_set16(P_T23)
P.emit("RETIRE")

P.label("ED_OUTW")
P.jif("IO_PRIV", "TRAP_PRIV")
P.emit("IO_WR", a=4, b=C, opt=3)       # word, port C, data HL
P.emit("RETIRE")
P.label("ED_INW")
P.jif("IO_PRIV", "TRAP_PRIV")
P.emit("IO_RD", a=4, b=C, opt=3)
P.emit("RETIRE")

P.label("ED_DI_MASK")
P.jif("USER", "TRAP_PRIV")
ctl_rd16(P_T01, 1)
mov(T2, OP0)
alu(T2, V_7F, F_AND, noflags=True)
alu(T2, V_7F, F_XOR, noflags=True)
alu(T0, T2, F_AND, noflags=True)
P.emit("CTL_WR", a=T0, opt=1)
P.emit("RETIRE")

P.label("ED_EI_MASK")
P.jif("USER", "TRAP_PRIV")
ctl_rd16(P_T01, 1)
mov(T2, OP0)
alu(T2, V_7F, F_AND, noflags=True)
alu(T0, T2, F_OR, noflags=True)
P.emit("CTL_WR", a=T0, opt=1)
P.emit("RETIRE")

P.label("ED_IM0")
P.jif("USER", "TRAP_PRIV")
mov(T0, V_ZERO); P.emit("CTL_WR", a=T0, opt=7); P.emit("RETIRE")
P.label("ED_IM1")
P.jif("USER", "TRAP_PRIV")
mov(T0, V_ONE); P.emit("CTL_WR", a=T0, opt=7); P.emit("RETIRE")
P.label("ED_IM2")
P.jif("USER", "TRAP_PRIV")
mov(T0, V_TWO); P.emit("CTL_WR", a=T0, opt=7); P.emit("RETIRE")
P.label("ED_IM3")
P.jif("USER", "TRAP_PRIV")
mov(T0, V_THREE); P.emit("CTL_WR", a=T0, opt=7); P.emit("RETIRE")

# ----------------------------------------------------------------------
# 16-bit add/adc/sbc helper sequences
# ----------------------------------------------------------------------
def add16_std_entry(name, pair, src):
    P.label(name)
    alu16(pair, src, F_ADD16P)
    P.emit("RETIRE")

def add16_full_entry(name, pair, src, func):
    P.label(name)
    alu16(pair, src, func)
    P.emit("RETIRE")

add16_std_entry("ADD16_BC", P_HLIDX, P_BC)
add16_std_entry("ADD16_DE", P_HLIDX, P_DE)
add16_std_entry("ADD16_HL", P_HLIDX, P_HLIDX)
add16_std_entry("ADD16_SP", P_HLIDX, SPL)

# Z280 / Z80 extended 16-bit arithmetic (full flags where applicable)
add16_full_entry("ADC16_BC", P_HLIDX, P_BC, F_ADC)
add16_full_entry("ADC16_DE", P_HLIDX, P_DE, F_ADC)
add16_full_entry("ADC16_HL", P_HLIDX, P_HLIDX, F_ADC)
add16_full_entry("ADC16_SP", P_HLIDX, SPL, F_ADC)
add16_full_entry("SBC16_BC", P_HLIDX, P_BC, F_SBC)
add16_full_entry("SBC16_DE", P_HLIDX, P_DE, F_SBC)
add16_full_entry("SBC16_HL", P_HLIDX, P_HLIDX, F_SBC)
add16_full_entry("SBC16_SP", P_HLIDX, SPL, F_SBC)

P.label("EX_SP_HL")
mem_rd(T0, inc=True, ea=EA_BASE, base=SPL)
mem_rd(T1)
mov16(P_T23, P_HLIDX)
mem_wr(T2, inc=True, ea=EA_HOLD)
mem_wr(T3)
mov16(P_HLIDX, P_T01)
P.emit("RETIRE")

# ----------------------------------------------------------------------
# block memory copy/compare instructions
# ----------------------------------------------------------------------
P.label("BLK_LD")
mov(T6, F)
mem_rd(T0, ea=EA_BASE, base=P_HL)
mem_wr(T0, ea=EA_BASE, base=P_DE)
P.jif("BLK_DEC", "BLK_LD_DEC")
inc16_pair(P_HL)
inc16_pair(P_DE)
dec16_pair(P_BC)
P.jmp("BLK_LD_PTRDONE")
P.label("BLK_LD_DEC")
dec16_pair(P_HL)
dec16_pair(P_DE)
dec16_pair(P_BC)
P.label("BLK_LD_PTRDONE")
# f = old_f & 0xE9; PV if BC != 0
mov(T1, T6)
alu(T1, V_E9, F_AND, noflags=True)
mov(T2, C)
alu(T2, B, F_OR)                  # Z = (BC == 0)
P.jif("Z", "BLK_LD_FIN")
alu(T1, V_04, F_OR, noflags=True)
P.jif("BLK_REP", "BLK_LD_REPEAT")
P.jmp("BLK_LD_FIN")
P.label("BLK_LD_REPEAT")
# One iteration per instruction: leave PC at this instruction so an
# interrupt can be taken at the next instruction boundary.
mov(F, T1)
pc_set16(CUR_PC_L)
P.emit("RETIRE")
P.label("BLK_LD_FIN")
mov(F, T1)
P.emit("RETIRE")

P.label("BLK_CP")
mov(T6, F)
mem_rd(T0, ea=EA_BASE, base=P_HL)
P.jif("BLK_DEC", "BLK_CP_DEC")
inc16_pair(P_HL)
P.jmp("BLK_CP_HLDONE")
P.label("BLK_CP_DEC")
dec16_pair(P_HL)
P.label("BLK_CP_HLDONE")
# build flags: ((old C) | N) + (S,Z,H from A-v)
mov(T3, T6)
alu(T3, V_ONE, F_AND, noflags=True)
alu(T3, V_TWO, F_OR, noflags=True)
mov(T2, A)
alu(T2, T0, F_SUB)                # F has S,Z,H from subtraction
mov(T4, F)
alu(T4, V_D0, F_AND, noflags=True)
alu(T3, T4, F_OR, noflags=True)
mov(T5, V_ZERO)
P.jif("NZ", "BLK_CP_NE")
mov(T5, V_ONE)
P.label("BLK_CP_NE")
# decrement BC (flags not needed; Z recomputed from BC)
dec16_pair(P_BC)
mov(T2, C)
alu(T2, B, F_OR)                  # Z = (BC == 0)
P.jif("Z", "BLK_CP_FIN")
alu(T3, V_04, F_OR, noflags=True)
P.jif("BLK_REP", "BLK_CP_REPEAT")
P.jmp("BLK_CP_FIN")
P.label("BLK_CP_REPEAT")
alu(T5, V_ZERO, F_ADD)            # Z = (A == v)
P.jif("NZ", "BLK_CP_FIN")
# One iteration per instruction when repeat is still needed: leave PC
# at this instruction so interrupts can be taken between iterations.
mov(F, T3)
pc_set16(CUR_PC_L)
P.emit("RETIRE")
P.label("BLK_CP_FIN")
mov(F, T3)
P.emit("RETIRE")

# ----------------------------------------------------------------------
# block I/O instructions (byte/word, in/out, inc/dec, repeated)
# ----------------------------------------------------------------------
P.label("SUB_HL_ADV")
P.jif("BLK_DEC", "HLADV_DEC")
P.jif("BLK_WORD", "HLADV_INC2")
alu16(P_HL, V_ONE, F_ADD, noflags=True)
P.uret()
P.label("HLADV_INC2")
alu16(P_HL, V_TWO, F_ADD, noflags=True)
P.uret()
P.label("HLADV_DEC")
P.jif("BLK_WORD", "HLADV_DEC2")
alu16(P_HL, V_ONE, F_SUB, noflags=True)
P.uret()
P.label("HLADV_DEC2")
alu16(P_HL, V_TWO, F_SUB, noflags=True)
P.uret()

P.label("BLK_IO")
P.jif("IO_PRIV", "TRAP_PRIV")
mov(T6, F)
P.jif("BLK_OUT", "BLK_IO_OUT")
P.jif("BLK_WORD", "BLK_IO_INW")
P.emit("IO_RD", a=T0, b=C, opt=2)
mem_wr(T0, ea=EA_BASE, base=P_HL)
P.jmp("BLK_IO_ADV")
P.label("BLK_IO_INW")
P.emit("IO_RD", a=T0, b=C, opt=3)
mem_wr(T0, inc=True, ea=EA_BASE, base=P_HL)
mem_wr(T1)
P.jmp("BLK_IO_ADV")
P.label("BLK_IO_OUT")
P.jif("BLK_WORD", "BLK_IO_OUTW")
mem_rd(T0, ea=EA_BASE, base=P_HL)
P.emit("IO_WR", a=T0, b=C, opt=2)
P.jmp("BLK_IO_ADV")
P.label("BLK_IO_OUTW")
mem_rd(T0, inc=True, ea=EA_BASE, base=P_HL)
mem_rd(T1)
P.emit("IO_WR", a=T0, b=C, opt=3)
P.label("BLK_IO_ADV")
P.call("SUB_HL_ADV")
alu(B, V_ONE, F_SUB)
# T7 = T6 with N=1, Z from B==0
mov(T7, T6)
alu(T7, V_BF, F_AND, noflags=True)
alu(T7, V_FD, F_AND, noflags=True)
alu(T7, V_TWO, F_OR, noflags=True)
P.jif("NZ", "BLK_IO_NOZ")
alu(T7, V_40, F_OR, noflags=True)
P.label("BLK_IO_NOZ")
mov(F, T7)
P.jif("BLK_REP", "BLK_IO_REP")
P.emit("RETIRE")
P.label("BLK_IO_REP")
P.jif("Z", "BLK_IO_RET")
pc_set16(CUR_PC_L)
P.label("BLK_IO_RET")
P.emit("RETIRE")

# ----------------------------------------------------------------------
# Z280 LDUD/LDUP (user data/program access from system mode)
# ----------------------------------------------------------------------
P.label("ED_LDUD")
P.jif("USER", "TRAP_PRIV")
P.jif("BLK_REP", "ED_LDUP_PATH")
P.emit("FORCE_USER")
P.jmp("ED_LDUD_GO")
P.label("ED_LDUP_PATH")
P.emit("FORCE_UPROG")
P.label("ED_LDUD_GO")
P.jif("BLK_DEC", "ED_LDUD_STORE")
mem_rd(A, ea=EA_BASE, base=P_HL)
P.jmp("ED_LDUD_FIN")
P.label("ED_LDUD_STORE")
mem_wr(A, ea=EA_BASE, base=P_HL)
P.label("ED_LDUD_FIN")
mov(T0, F)
alu(T0, V_FE, F_AND, noflags=True)
mov(F, T0)
P.emit("RETIRE")

# ----------------------------------------------------------------------
# Z280 extended arithmetic: NEG HL, EXTS, ADD HL,A, ADDW/SUBW/CPW
# ----------------------------------------------------------------------
P.label("ED_NEG_HL")
alu16(P_HLIDX, V_ZERO, F_NEG)
P.emit("RETIRE")

P.label("ED_EXTS_A")
mov(T0, A)
alu(T0, V_80, F_AND)
P.jif("Z", "EXTSA_POS")
mov(T0, V_ZERO)
alu(T0, V_ZERO, F_CPL)
mov(T1, T0)
mov16(P_HLIDX, P_T01)
P.emit("RETIRE")
P.label("EXTSA_POS")
mov16(P_HLIDX, V_ZERO)
P.emit("RETIRE")

P.label("ED_EXTS_HL")
mov(T0, H)
alu(T0, V_80, F_AND)
P.jif("Z", "EXTSHL_POS")
mov(T0, V_ZERO)
alu(T0, V_ZERO, F_CPL)
mov(T1, T0)
mov16(P_DE, P_T01)
P.emit("RETIRE")
P.label("EXTSHL_POS")
mov16(P_DE, V_ZERO)
P.emit("RETIRE")

P.label("ED_ADD_HL_A")
mov(T0, A)
mov(T1, V_ZERO)
alu(T0, V_ZERO, F_ADD)
P.jif("P", "ADDHLAPOS")
alu(T1, V_ZERO, F_CPL)
P.label("ADDHLAPOS")
alu16(P_HLIDX, P_T01, F_ADD)
P.emit("RETIRE")

P.label("ED_ADDW")
rd_dyn16(P_T01)
P.label("ED_ADDW_VAL")
alu16(P_HL, P_T01, F_ADD)
P.emit("RETIRE")

P.label("ED_SUBW")
rd_dyn16(P_T01)
P.label("ED_SUBW_VAL")
alu16(P_HL, P_T01, F_SUB)
P.emit("RETIRE")

P.label("ED_CPW")
rd_dyn16(P_T01)
P.label("ED_CPW_VAL")
alu16(P_HL, P_T01, F_CP)
P.emit("RETIRE")

# ----------------------------------------------------------------------
# Z280 multiply / divide (byte forms first)
# ----------------------------------------------------------------------
P.label("SUB_MUL8")
mov(T3, V_ZERO)
mov(L, V_ZERO)
mov(H, V_ZERO)
P.label("MUL8_LOOP")
mov(T2, T0)
alu(T2, V_ZERO, F_OR)
P.jif("Z", "MUL8_DONE")
alu(T0, V_ZERO, F_SRL)
P.jif("NC", "MUL8_NOADD")
alu(L, T4, F_ADD)
alu(H, T3, F_ADC)
P.label("MUL8_NOADD")
alu(T4, V_ZERO, F_SLA)
alu(T3, V_ZERO, F_RL)
P.jmp("MUL8_LOOP")
P.label("MUL8_DONE")
P.uret()

P.label("ED_MUL8")
mov(T7, F)
P.jif("MUL_MEM", "MUL8_MEM")
P.emit("RD_DYN", a=T0, opt=0)
P.jmp("MUL8_LOADED")
P.label("MUL8_MEM")
mar_set(IDXL, IDXH)
mem_rd(T0)
P.label("MUL8_LOADED")
P.jif("BLK_OUT", "MUL8_UNS")
# signed: compute abs(A)->T4, abs(src)->T0, sign->T5
mov(T5, A)
alu(T5, T0, F_XOR)
alu(T5, V_80, F_AND, noflags=True)
mov(T4, A)
alu(T4, V_ZERO, F_ADD)
P.jif("P", "MULS_APOS")
alu(T4, V_ZERO, F_NEG)
P.label("MULS_APOS")
alu(T0, V_ZERO, F_ADD)
P.jif("P", "MULS_BPOS")
alu(T0, V_ZERO, F_NEG)
P.label("MULS_BPOS")
P.call("SUB_MUL8")
alu(T5, V_ZERO, F_ADD)
P.jif("P", "MULS_NONEG")
mov(T2, V_ZERO)
alu(T2, L, F_SUB)
mov(T4, V_ZERO)
alu(T4, H, F_SBC)
mov(L, T2)
mov(H, T4)
P.label("MULS_NONEG")
# flags: preserve H,N from old F
mov(T6, T7)
alu(T6, V_11, F_AND, noflags=True)
alu(T6, V_FE, F_AND, noflags=True)
alu(T6, V_TWO, F_OR, noflags=True)
# C if product outside signed 8-bit range: H != signext(L)
mov(T2, V_ZERO)
mov(T3, L)
alu(T3, V_ZERO, F_ADD)
P.jif("P", "MULS_SGNZERO")
alu(T2, V_ZERO, F_CPL)
P.jmp("MULS_SGNDONE")
P.label("MULS_SGNZERO")
# T2 stays 0
P.label("MULS_SGNDONE")
mov(T3, H)
alu(T3, T2, F_SUB)
P.jif("Z", "MULS_NOC")
alu(T6, V_ONE, F_OR, noflags=True)
P.label("MULS_NOC")
# Z if product == 0; S if bit15 (H bit 7)
mov(T2, H)
alu(T2, L, F_OR)
P.jif("NZ", "MULS_NZ")
alu(T6, V_40, F_OR, noflags=True)
P.label("MULS_NZ")
P.jif("P", "MULS_NOS")
alu(T6, V_80, F_OR, noflags=True)
P.label("MULS_NOS")
mov(F, T6)
P.emit("RETIRE")
# unsigned
P.label("MUL8_UNS")
mov(T4, A)
P.call("SUB_MUL8")
mov(T6, T7)
alu(T6, V_11, F_AND, noflags=True)
alu(T6, V_FE, F_AND, noflags=True)
alu(T6, V_TWO, F_OR, noflags=True)
mov(T2, H)
alu(T2, V_ZERO, F_OR)
P.jif("Z", "MULU_NOC")
alu(T6, V_ONE, F_OR, noflags=True)
P.label("MULU_NOC")
mov(T2, H)
alu(T2, L, F_OR)
P.jif("NZ", "MULU_NZ")
alu(T6, V_40, F_OR, noflags=True)
P.label("MULU_NZ")
mov(F, T6)
P.emit("RETIRE")

# ---- byte divide: SUB_DIV16_8 divides T2:T1 by T0 -> A quotient, T1 rem
#      precondition: T0 != 0 and T2 < T0 (quotient fits in 8 bits)
P.label("SUB_DIV16_8")
mov(A, V_ZERO)
P.label("DIV16_LOOP")
mov(T3, T2)
alu(T3, V_ZERO, F_OR)
P.jif("Z", "DIV16_HI0")
P.jmp("DIV16_SUB")
P.label("DIV16_HI0")
mov(T3, T1)
alu(T3, T0, F_SUB)
P.jif("C", "DIV16_DONE")
P.label("DIV16_SUB")
alu(T1, T0, F_SUB)
alu(T2, V_ZERO, F_SBC)
alu(A, V_ONE, F_ADD)
P.jmp("DIV16_LOOP")
P.label("DIV16_DONE")
P.uret()

# Build flags for divide: T6 = T7 & (H|N|C)
def div_base_flags():
    mov(T6, T7)
    alu(T6, V_11, F_AND, noflags=True)
    mov(T3, T7)
    alu(T3, V_TWO, F_AND, noflags=True)
    alu(T6, T3, F_OR, noflags=True)

P.label("ED_DIV8")
mov(T7, F)
P.jif("MUL_MEM", "DIV8_MEM")
P.emit("RD_DYN", a=T0, opt=0)
P.jmp("DIV8_LOADED")
P.label("DIV8_MEM")
mar_set(IDXL, IDXH)
mem_rd(T0)
P.label("DIV8_LOADED")
mov(T3, T0)
alu(T3, V_ZERO, F_OR)
P.jif("Z", "DIV8_ZERO")
P.jif("BLK_OUT", "DIV8_UNS")
# signed divide
# dividend sign -> T5, divisor sign -> T4
mov(T5, V_ZERO)
mov(T3, H)
alu(T3, V_ZERO, F_ADD)
P.jif("P", "DIVS_HD_POS")
alu(T5, V_ZERO, F_CPL)
alu(T5, V_80, F_AND, noflags=True)
P.label("DIVS_HD_POS")
mov(T1, L)
mov(T2, H)
# negate dividend magnitude if negative
mov(T3, T5)
alu(T3, V_ZERO, F_ADD)
P.jif("P", "DIVS_HD_ABS")
mov(T3, V_ZERO)
alu(T3, T1, F_SUB)
mov(T4, V_ZERO)
alu(T4, T2, F_SBC)
mov(T1, T3)
mov(T2, T4)
P.label("DIVS_HD_ABS")
# divisor sign -> T4, negate T0 if negative
mov(T4, V_ZERO)
mov(T3, T0)
alu(T3, V_ZERO, F_ADD)
P.jif("P", "DIVS_BD_POS")
alu(T4, V_ZERO, F_CPL)
alu(T4, V_80, F_AND, noflags=True)
alu(T0, V_ZERO, F_NEG)
P.label("DIVS_BD_POS")
# quotient sign in T2 (free after this? T2 holds dividend high!)
mov(T3, T2)                       # save high byte? not needed yet; use? Actually need check overflow
mov(T3, T2)
alu(T3, T0, F_SUB)
P.jif("NC", "DIVS_OVF")           # magnitude quotient >= 256
P.call("SUB_DIV16_8")
# T2 is now free
mov(T2, T5)
alu(T2, T4, F_XOR)                # quotient sign (0 / 0x80)
# signed range check on magnitude A
mov(T3, T2)
alu(T3, V_ZERO, F_ADD)
P.jif("P", "DIVS_QPOS")
# negative quotient valid if A <= 128
mov(T3, A)
alu(T3, V_80, F_SUB)
P.jif("C", "DIVS_QOK")
P.jif("Z", "DIVS_QOK")
P.jmp("DIVS_OVF")
P.label("DIVS_QPOS")
# positive quotient valid if A < 128
mov(T3, A)
alu(T3, V_80, F_SUB)
P.jif("C", "DIVS_QOK")
P.jmp("DIVS_OVF")
P.label("DIVS_QOK")
# negate quotient if T2 negative
mov(T3, T2)
alu(T3, V_ZERO, F_ADD)
P.jif("P", "DIVS_QDONE")
alu(A, V_ZERO, F_NEG)
P.label("DIVS_QDONE")
# negate remainder if T5 (dividend sign) negative
mov(T3, T5)
alu(T3, V_ZERO, F_ADD)
P.jif("P", "DIVS_RDONE")
alu(T1, V_ZERO, F_NEG)
P.label("DIVS_RDONE")
mov(L, T1)
# flags
div_base_flags()
mov(T3, A)
alu(T3, V_ZERO, F_OR)             # Z if q==0, S if q<0
P.jif("NZ", "DIVS_NZ")
alu(T6, V_40, F_OR, noflags=True)
P.label("DIVS_NZ")
P.jif("P", "DIVS_NOS")
alu(T6, V_80, F_OR, noflags=True)
P.label("DIVS_NOS")
mov(F, T6)
P.emit("RETIRE")

# unsigned divide
P.label("DIV8_UNS")
mov(T1, L)
mov(T2, H)
mov(T3, T2)
alu(T3, T0, F_SUB)
P.jif("NC", "DIVU_OVF")
P.call("SUB_DIV16_8")
mov(L, T1)
div_base_flags()
mov(T3, A)
alu(T3, V_ZERO, F_OR)
P.jif("NZ", "DIVU_NZ")
alu(T6, V_40, F_OR, noflags=True)
P.label("DIVU_NZ")
mov(F, T6)
P.emit("RETIRE")

P.label("DIV8_ZERO")
div_base_flags()
alu(T6, V_04, F_OR, noflags=True)
alu(T6, V_40, F_OR, noflags=True)
mov(F, T6)
P.jmp("TRAP_DIV")

P.label("DIVU_OVF")
div_base_flags()
alu(T6, V_04, F_OR, noflags=True)
mov(F, T6)
P.jmp("TRAP_DIV")

P.label("DIVS_OVF")
div_base_flags()
alu(T6, V_04, F_OR, noflags=True)
mov(F, T6)
P.jmp("TRAP_DIV")

# ----------------------------------------------------------------------
# Z280 word multiply / divide
# ----------------------------------------------------------------------
# SUB_MULW: T0/T1 multiplier, T2/T3 multiplicand -> DE:HL product
P.label("SUB_MULW")
mov16(P_DE, V_ZERO)
mov16(P_HL, P_T01)                # multiplier in low half
mov(T4, V_ONE)
alu(T4, V_ZERO, F_SLA)
alu(T4, V_ZERO, F_SLA)
alu(T4, V_ZERO, F_SLA)
alu(T4, V_ZERO, F_SLA)            # count = 16
P.label("MULW_LOOP")
mov(T5, L)
alu(T5, V_ONE, F_AND)             # test multiplier bit 0, clears C
P.jif("Z", "MULW_NOSET")
alu16(P_DE, P_T23, F_ADD)         # high += multiplicand, C = carry out
P.label("MULW_NOSET")
# shift 33-bit add result DE:HL right one bit; C (0 or add carry)
# shifts into DE bit 15, then DE bit 0 into HL bit 15
alu16(P_DE, V_ZERO, F_RR)
alu16(P_HL, V_ZERO, F_RR)
alu(T4, V_ONE, F_SUB)
P.jif("NZ", "MULW_LOOP")
P.uret()

P.label("ED_MULTW")
mov(T7, F)
rd_dyn16(P_T01)
P.label("ED_MULTW_VAL")
mov16(P_T23, P_HL)
P.jif("BLK_OUT", "MULTW_UNS")
# signed: abs operands, track sign in T6 bit 7
mov(T6, V_ZERO)
mov(T5, T3)
alu(T5, V_80, F_AND)
P.jif("Z", "MULTWS_MPOS")
alu(T6, V_80, F_OR, noflags=True)
alu16(P_T23, V_ZERO, F_NEG, noflags=True)
P.label("MULTWS_MPOS")
mov(T5, T1)
alu(T5, V_80, F_AND)
P.jif("Z", "MULTWS_SPOS")
alu(T6, V_80, F_XOR, noflags=True)
alu16(P_T01, V_ZERO, F_NEG, noflags=True)
P.label("MULTWS_SPOS")
P.call("SUB_MULW")
# negate 32-bit product if sign bit set
mov(T5, T6)
alu(T5, V_ZERO, F_ADD)
P.jif("P", "MULTWS_POSRES")
alu16(P_HL, V_ZERO, F_CPL, noflags=True)
alu16(P_DE, V_ZERO, F_CPL, noflags=True)
alu16(P_HL, V_ONE, F_ADD)
alu16(P_DE, V_ZERO, F_ADC)
P.label("MULTWS_POSRES")
# flags: preserve old H,N; C if DE != signext16(HL)
mov(T6, T7)
alu(T6, V_11, F_AND, noflags=True)
alu(T6, V_FE, F_AND, noflags=True)
mov(T3, T7)
alu(T3, V_TWO, F_AND, noflags=True)
alu(T6, T3, F_OR, noflags=True)
mov(T2, V_ZERO)
mov(T3, H)
alu(T3, V_ZERO, F_ADD)
P.jif("P", "MULTWS_SGNZ")
alu(T2, V_ZERO, F_CPL)
P.label("MULTWS_SGNZ")
mov(T3, D)
alu(T3, T2, F_SUB)
P.jif("NZ", "MULTWS_SETC")
mov(T3, E)
alu(T3, T2, F_SUB)
P.jif("Z", "MULTWS_NOC")
P.label("MULTWS_SETC")
alu(T6, V_ONE, F_OR, noflags=True)
P.label("MULTWS_NOC")
# Z if 32-bit zero
mov(T2, D)
alu(T2, E, F_OR)
alu(T2, H, F_OR)
alu(T2, L, F_OR)
P.jif("NZ", "MULTWS_NZ")
alu(T6, V_40, F_OR, noflags=True)
P.label("MULTWS_NZ")
# S if bit 31
mov(T2, D)
alu(T2, V_ZERO, F_ADD)
P.jif("P", "MULTWS_NOS")
alu(T6, V_80, F_OR, noflags=True)
P.label("MULTWS_NOS")
mov(F, T6)
P.emit("RETIRE")

# unsigned multiply
P.label("MULTW_UNS")
P.call("SUB_MULW")
mov(T6, T7)
alu(T6, V_11, F_AND, noflags=True)
alu(T6, V_FE, F_AND, noflags=True)
mov(T3, T7)
alu(T3, V_TWO, F_AND, noflags=True)
alu(T6, T3, F_OR, noflags=True)
mov(T2, D)
alu(T2, E, F_OR)
P.jif("Z", "MULTWU_NOC")
alu(T6, V_ONE, F_OR, noflags=True)
P.label("MULTWU_NOC")
mov(T2, D)
alu(T2, E, F_OR)
alu(T2, H, F_OR)
alu(T2, L, F_OR)
P.jif("NZ", "MULTWU_NZ")
alu(T6, V_40, F_OR, noflags=True)
P.label("MULTWU_NZ")
mov(F, T6)
P.emit("RETIRE")

# SUB_DIV32_16: DE:HL / T0:T1 -> HL quotient, DE remainder
# precondition DE < T0:T1 and divisor != 0; clobbers T2/T3, T4
P.label("SUB_DIV32_16")
mov(T4, V_ONE)
alu(T4, V_ZERO, F_SLA)
alu(T4, V_ZERO, F_SLA)
alu(T4, V_ZERO, F_SLA)
alu(T4, V_ZERO, F_SLA)
P.label("DIVW_LOOP")
# shift 32-bit DE:HL left 1: old HL bit15 -> DE bit0, old DE bit15 -> C
alu16(P_HL, V_ZERO, F_SLA)
alu16(P_DE, V_ZERO, F_RL)
P.jif("C", "DIVW_SUB")
mov16(P_T23, P_DE)
alu16(P_T23, P_T01, F_SUB)
P.jif("C", "DIVW_NOSUB")
mov16(P_DE, P_T23)
P.jmp("DIVW_SETBIT")
P.label("DIVW_SUB")
alu16(P_DE, P_T01, F_SUB)
P.label("DIVW_SETBIT")
alu16(P_HL, V_ONE, F_OR, noflags=True)
P.label("DIVW_NOSUB")
alu(T4, V_ONE, F_SUB)
P.jif("NZ", "DIVW_LOOP")
P.uret()

P.label("ED_DIVW")
mov(T7, F)
rd_dyn16(P_T01)                    # divisor pair
P.label("ED_DIVW_VAL")
mov(T3, T0)
alu(T3, T1, F_OR)
P.jif("Z", "DIVW_ZERO")
P.jif("BLK_OUT", "DIVW_UNS")
# signed divide: dividend sign in T5, divisor sign in T6
mov(T5, V_ZERO)
mov(T3, D)
alu(T3, V_ZERO, F_ADD)
P.jif("P", "DIVWS_DD_POS")
mov(T5, V_80)
alu16(P_HL, V_ZERO, F_CPL, noflags=True)
alu16(P_DE, V_ZERO, F_CPL, noflags=True)
alu16(P_HL, V_ONE, F_ADD)
alu16(P_DE, V_ZERO, F_ADC)
P.label("DIVWS_DD_POS")
mov(T6, V_ZERO)
mov(T3, T1)
alu(T3, V_ZERO, F_ADD)
P.jif("P", "DIVWS_BD_POS")
mov(T6, V_80)
alu16(P_T01, V_ZERO, F_NEG, noflags=True)
P.label("DIVWS_BD_POS")
# overflow check: DE >= divisor
mov16(P_T23, P_DE)
alu16(P_T23, P_T01, F_SUB)
P.jif("NC", "DIVWS_OVF")
P.call("SUB_DIV32_16")
# quotient sign = T6 xor T5; keep dividend sign in T5 for remainder
alu(T6, T5, F_XOR, noflags=True)
# signed range check on magnitude quotient HL
mov(T2, T6)
alu(T2, V_ZERO, F_ADD)
P.jif("P", "DIVWS_QP")
mov(T2, H)
alu(T2, V_ZERO, F_ADD)
P.jif("P", "DIVWS_QOK")
P.jmp("DIVWS_CHKNEG")
P.label("DIVWS_QP")
mov(T2, H)
alu(T2, V_ZERO, F_ADD)
P.jif("M", "DIVWS_OVF")
P.jmp("DIVWS_QOK")
P.label("DIVWS_CHKNEG")
mov(T2, H)
alu(T2, V_80, F_SUB)
P.jif("NZ", "DIVWS_OVF")
mov(T2, L)
alu(T2, V_ZERO, F_OR)
P.jif("NZ", "DIVWS_OVF")
P.label("DIVWS_QOK")
# negate quotient if T6 negative
mov(T2, T6)
alu(T2, V_ZERO, F_ADD)
P.jif("P", "DIVWS_QDONE")
alu16(P_HL, V_ZERO, F_NEG, noflags=True)
P.label("DIVWS_QDONE")
# negate remainder DE if dividend sign T5 negative
mov(T2, T5)
alu(T2, V_ZERO, F_ADD)
P.jif("P", "DIVWS_RDONE")
alu16(P_DE, V_ZERO, F_NEG, noflags=True)
P.label("DIVWS_RDONE")
# flags signed: preserve H,N,C; set S/Z from quotient
div_base_flags()
mov(T2, H)
alu(T2, V_ZERO, F_ADD)
P.jif("P", "DIVWS_NOS")
alu(T6, V_80, F_OR, noflags=True)
P.label("DIVWS_NOS")
mov(T2, H)
alu(T2, L, F_OR)
P.jif("NZ", "DIVWS_NZ")
alu(T6, V_40, F_OR, noflags=True)
P.label("DIVWS_NZ")
mov(F, T6)
P.emit("RETIRE")

P.label("DIVW_UNS")
# overflow check: DE >= divisor
mov16(P_T23, P_DE)
alu16(P_T23, P_T01, F_SUB)
P.jif("NC", "DIVWU_OVF")
P.call("SUB_DIV32_16")
div_base_flags()
mov(T2, H)
alu(T2, L, F_OR)
P.jif("NZ", "DIVWU_NZ")
alu(T6, V_40, F_OR, noflags=True)
P.label("DIVWU_NZ")
mov(F, T6)
P.emit("RETIRE")

P.label("DIVW_ZERO")
div_base_flags()
alu(T6, V_04, F_OR, noflags=True)
alu(T6, V_40, F_OR, noflags=True)
mov(F, T6)
P.jmp("TRAP_DIV")
P.label("DIVWU_OVF")
div_base_flags()
alu(T6, V_04, F_OR, noflags=True)
mov(F, T6)
P.jmp("TRAP_DIV")
P.label("DIVWS_OVF")
div_base_flags()
alu(T6, V_04, F_OR, noflags=True)
mov(F, T6)
P.jmp("TRAP_DIV")

# ----------------------------------------------------------------------
# Z280 feature backfill: ED extended address forms, RLD/RRD, IN/OUT r,(C),
# I/R registers, TSTI, EX H,L
# ----------------------------------------------------------------------
# ED extended address modes:
#   0 SP+d16, 1 HL+IX, 2 HL+IY, 3 IX+IY,
#   4 PC+d16, 5 IX+d16, 6 IY+d16, 7 HL+d16
ED_EXT_MODES = {
    0: ("mem", EA_D16, SPL),
    1: ("pair", P_HL, P_IX),
    2: ("pair", P_HL, P_IY),
    3: ("pair", P_IX, P_IY),
    4: ("mem", EA_D16, PC_NEXT_L),
    5: ("mem", EA_D16, P_IX),
    6: ("mem", EA_D16, P_IY),
    7: ("mem", EA_D16, P_HL),
}

def emit_ea_mode_addr(desc):
    """Emit address setup into MAR for pair modes; return (ea,base)."""
    if desc[0] == "pair":
        ea_pair_mar(desc[1], desc[2])
        return EA_MAR, 0
    return desc[1], desc[2]

# lo=2: LDA HL/IX/IY,(src) -> load effective address
for m, desc in ED_EXT_MODES.items():
    P.label("ED_EXT_LDA_M%d" % m)
    if desc[0] == "pair":
        mov16(P_HLIDX, desc[1])
        alu16(P_HLIDX, desc[2], F_ADD, noflags=True)
    else:
        mov16(P_HLIDX, desc[2])
        alu16(P_HLIDX, OP0, F_ADD, noflags=True)
    P.emit("RETIRE")

# lo=3: LD (src),A
for m, desc in ED_EXT_MODES.items():
    P.label("ED_EXT_ST_A_M%d" % m)
    ea, base = emit_ea_mode_addr(desc)
    mem_wr(A, ea=ea, base=base)
    P.emit("RETIRE")

# lo=4: LD HL/IX/IY,(src)
for m, desc in ED_EXT_MODES.items():
    P.label("ED_EXT_LD_HL_M%d" % m)
    ea, base = emit_ea_mode_addr(desc)
    mem_rd(T0, inc=True, ea=ea, base=base)
    mem_rd(T1)
    mov16(P_HLIDX, P_T01)
    P.emit("RETIRE")

# lo=5: LD (src),HL/IX/IY
for m, desc in ED_EXT_MODES.items():
    P.label("ED_EXT_ST_HL_M%d" % m)
    mov16(P_T01, P_HLIDX)
    ea, base = emit_ea_mode_addr(desc)
    mem_wr(T0, inc=True, ea=ea, base=base)
    mem_wr(T1)
    P.emit("RETIRE")

# lo=6: LD rr,(HL) / LD (HL),rr
P.label("ED_WORD_LD_RR")
mem_rd(T0, inc=True, ea=EA_BASE, base=P_HL)
mem_rd(T1)
mov16(V_DYNRR, P_T01)
P.emit("RETIRE")
P.label("ED_WORD_ST_RR")
rd_dyn16(P_T01)
mem_wr(T0, inc=True, ea=EA_BASE, base=P_HL)
mem_wr(T1)
P.emit("RETIRE")

# lo=7: EX A,src (register form is dynamic; field 6 is (HL))
P.label("ED_EX_A")
P.jif("MUL_MEM", "ED_EX_A_MEM")
mov(T0, A)
mov(A, V_EDREG)
mov(V_EDREG, T0)
P.emit("RETIRE")
P.label("ED_EX_A_MEM")
mem_rd(T0, ea=EA_BASE, base=P_HL)
mem_wr(A)
mov(A, T0)
P.emit("RETIRE")

# ED 43/53/63/73: LD (nn),rr
P.label("ED_EXT_ST_NN_RR")
rd_dyn16(P_T01)
mem_wr(T0, inc=True, ea=EA_IMM16)
mem_wr(T1)
P.emit("RETIRE")
# ED 4B/5B/6B/7B: LD rr,(nn)
P.label("ED_EXT_LD_RR_NN")
mem_rd(T0, inc=True, ea=EA_IMM16)
mem_rd(T1)
mov16(V_DYNRR, P_T01)
P.emit("RETIRE")

# ED 47/4F/57/5F: I/R register transfers
P.label("ED_LD_I_A")
P.jif("USER", "TRAP_PRIV")
mov(V_I, A)
P.emit("RETIRE")
P.label("ED_LD_R_A")
P.jif("USER", "TRAP_PRIV")
mov(V_R, A)
P.emit("RETIRE")

def emit_ld_a_ir(src, tag):
    mov(A, src)
    mov(T7, F)
    mov(T1, V_ZERO)
    mov(T2, A)
    alu(T2, V_80, F_AND, noflags=True)
    alu(T1, T2, F_OR, noflags=True)
    mov(T2, A)
    alu(T2, V_ZERO, F_OR)
    P.jif("NZ", "LDAIR_NZ_" + tag)
    alu(T1, V_40, F_OR, noflags=True)
    P.label("LDAIR_NZ_" + tag)
    P.jif("IFF", "LDAIR_PV_" + tag)
    P.jmp("LDAIR_NOPV_" + tag)
    P.label("LDAIR_PV_" + tag)
    alu(T1, V_04, F_OR, noflags=True)
    P.label("LDAIR_NOPV_" + tag)
    mov(T2, T7)
    alu(T2, V_ONE, F_AND, noflags=True)
    alu(T1, T2, F_OR, noflags=True)
    mov(F, T1)
    P.emit("RETIRE")

P.label("ED_LD_A_I")
emit_ld_a_ir(V_I, "I")
P.label("ED_LD_A_R")
emit_ld_a_ir(V_R, "R")

# ED 67/6F: RRD / RLD
P.label("ED_RLD")
mem_rd(T0, ea=EA_BASE, base=P_HL)
mov(T2, A)
alu(T2, V_F0, F_AND, noflags=True)
mov(T3, T0)
alu(T3, V_ZERO, F_SRL, noflags=True)
alu(T3, V_ZERO, F_SRL, noflags=True)
alu(T3, V_ZERO, F_SRL, noflags=True)
alu(T3, V_ZERO, F_SRL, noflags=True)
alu(T2, T3, F_OR, noflags=True)
alu(T0, V_ZERO, F_SLA, noflags=True)
alu(T0, V_ZERO, F_SLA, noflags=True)
alu(T0, V_ZERO, F_SLA, noflags=True)
alu(T0, V_ZERO, F_SLA, noflags=True)
mov(T3, A)
alu(T3, V_0F, F_AND, noflags=True)
alu(T0, T3, F_OR, noflags=True)
mem_wr(T0)
mov(A, T2)
alu(A, V_ZERO, F_OR)
P.emit("RETIRE")

P.label("ED_RRD")
mem_rd(T0, ea=EA_BASE, base=P_HL)
mov(T2, A)
alu(T2, V_F0, F_AND, noflags=True)
mov(T3, T0)
alu(T3, V_0F, F_AND, noflags=True)
alu(T2, T3, F_OR, noflags=True)
alu(T0, V_ZERO, F_SRL, noflags=True)
alu(T0, V_ZERO, F_SRL, noflags=True)
alu(T0, V_ZERO, F_SRL, noflags=True)
alu(T0, V_ZERO, F_SRL, noflags=True)
mov(T3, A)
alu(T3, V_0F, F_AND, noflags=True)
alu(T3, V_ZERO, F_SLA, noflags=True)
alu(T3, V_ZERO, F_SLA, noflags=True)
alu(T3, V_ZERO, F_SLA, noflags=True)
alu(T3, V_ZERO, F_SLA, noflags=True)
alu(T0, T3, F_OR, noflags=True)
mem_wr(T0)
mov(A, T2)
alu(A, V_ZERO, F_OR)
P.emit("RETIRE")

# ED 70 TSTI(C), ED 40/48/... IN r,(C), ED 41/49/... OUT (C),r
P.label("SUB_IN_FLAGS")
mov(T7, F)
alu(T0, V_ZERO, F_OR)                 # S,Z,PV parity; H/N/C cleared
mov(T2, T7)
alu(T2, V_ONE, F_AND, noflags=True)
alu(F, T2, F_OR, noflags=True)        # preserve old C only
P.uret()

P.label("ED_TSTI")
P.jif("IO_PRIV", "TRAP_PRIV")
P.emit("IO_RD", a=T0, b=C, opt=2)
P.call("SUB_IN_FLAGS")
P.emit("RETIRE")

P.label("ED_IN_C")
P.jif("IO_PRIV", "TRAP_PRIV")
P.emit("IO_RD", a=T0, b=C, opt=2)
mov(V_EDREG, T0)
P.call("SUB_IN_FLAGS")
P.emit("RETIRE")

P.label("ED_OUT_C")
P.jif("IO_PRIV", "TRAP_PRIV")
P.emit("IO_WR", a=V_EDREG, b=C, opt=2)
P.emit("RETIRE")

# ED EF: EX H,L
P.label("ED_EX_HL")
mov(T0, H)
mov(H, L)
mov(L, T0)
P.emit("RETIRE")

# ----------------------------------------------------------------------
# Z280 super-extended DD/FD operand helpers and base-prefixed routines
# ----------------------------------------------------------------------
def op8_disp_extra(pf, fld, fd7_imm=0):
    if fld in (4, 5):
        return 0
    if fld == 6:
        return 1
    if fld == 7:
        return 1 if (fd7_imm and pf == 2) else 2
    if pf == 1:
        return 2 if fld == 0 else 0
    return 2

def pb_reg(pf, fld):
    if fld == 4:
        return IXH if pf == 1 else IYH
    if fld == 5:
        return IXL if pf == 1 else IYL
    return None

def pb_ea_desc(pf, fld):
    if fld in (4, 5):
        return None
    if pf == 1:
        return {
            0: ("mem", EA_D16, SPL),
            1: ("pair", P_HL, P_IX),
            2: ("pair", P_HL, P_IY),
            3: ("pair", P_IX, P_IY),
            6: ("mem", EA_D8, P_IX),
            7: ("mem", EA_IMM16, 0),
        }[fld]
    return {
        0: ("mem", EA_D16, PC_NEXT_L),
        1: ("mem", EA_D16, P_IX),
        2: ("mem", EA_D16, P_IY),
        3: ("mem", EA_D16, P_HL),
        6: ("mem", EA_D8, P_IY),
        7: ("mem", EA_IMM16, 0),
    }[fld]

for pf in (1, 2):
    for fld in range(8):
        reg = pb_reg(pf, fld)
        desc = pb_ea_desc(pf, fld)
        P.label("SUB_PRD_%d_%d" % (pf, fld))
        if reg is not None:
            mov(T0, reg)
        else:
            ea, base = emit_ea_mode_addr(desc)
            mem_rd(T0, ea=ea, base=base)
        P.uret()
        P.label("SUB_PWR_%d_%d" % (pf, fld))
        if reg is not None:
            mov(reg, T0)
        else:
            ea, base = emit_ea_mode_addr(desc)
            mem_wr(T0, ea=ea, base=base)
        P.uret()

# direct immediate operand helper (FD ED mul/div field 7)
P.label("SUB_PRD_IMM7")
mov(T0, OP0)
P.uret()

# prefixed byte INC/DEC, LD operand,n, LD A,operand, ALU A,operand
for pf in (1, 2):
    for fld in range(8):
        reg = pb_reg(pf, fld)
        desc = pb_ea_desc(pf, fld)
        for inc in (True, False):
            P.label("PB_%s_%d_%d" % ("INC" if inc else "DEC", pf, fld))
            if reg is not None:
                alu(reg, V_ZERO, F_INC if inc else F_DEC)
            else:
                ea, base = emit_ea_mode_addr(desc)
                mem_rd(T0, ea=ea, base=base)
                alu(T0, V_ZERO, F_INC if inc else F_DEC)
                mem_wr(T0)
            P.emit("RETIRE")
        P.label("PB_LDN_%d_%d" % (pf, fld))
        disp = op8_disp_extra(pf, fld)
        imm_src = [OP0, OP1, OP2][disp]
        if reg is not None:
            mov(reg, imm_src)
        else:
            ea, base = emit_ea_mode_addr(desc)
            mem_wr(imm_src, ea=ea, base=base)
        P.emit("RETIRE")
        P.label("PB_LDA_%d_%d" % (pf, fld))
        if reg is not None:
            mov(A, reg)
        else:
            ea, base = emit_ea_mode_addr(desc)
            mem_rd(A, ea=ea, base=base)
        P.emit("RETIRE")
        P.label("PB_ALU_%d_%d" % (pf, fld))
        if reg is not None:
            P.emit("ALU_IR", a=A, b=reg)
        else:
            ea, base = emit_ea_mode_addr(desc)
            mem_rd(T0, ea=ea, base=base)
            P.emit("ALU_IR", a=A, b=T0)
        P.emit("RETIRE")

# prefixed word memory INCW/DECW forms
def emit_pb_word_incdec(lab, pf, addr_mode, inc):
    P.label(lab)
    if addr_mode == "hl":
        ea, base = EA_BASE, P_HL
    elif addr_mode == "abs":
        ea, base = EA_IMM16, 0
    elif addr_mode == "pc":
        ea, base = EA_D16, PC_NEXT_L
    elif addr_mode == "ix":
        ea, base = EA_D16, P_IX
    else:
        ea, base = EA_D16, P_IY
    mem_rd(T0, inc=True, ea=ea, base=base)
    mem_rd(T1)
    alu16(P_T01, P_T01, F_INC if inc else F_DEC, noflags=True)
    mem_wr(T0, inc=True, ea=EA_HOLD)
    mem_wr(T1)
    P.emit("RETIRE")

emit_pb_word_incdec("PB_DD_ID03", 1, "hl", True)
emit_pb_word_incdec("PB_DD_ID0B", 1, "hl", False)
emit_pb_word_incdec("PB_DD_ID13", 1, "abs", True)
emit_pb_word_incdec("PB_DD_ID1B", 1, "abs", False)
emit_pb_word_incdec("PB_DD_ID33", 1, "pc", True)
emit_pb_word_incdec("PB_DD_ID3B", 1, "pc", False)
emit_pb_word_incdec("PB_FD_ID03", 2, "ix", True)
emit_pb_word_incdec("PB_FD_ID0B", 2, "ix", False)
emit_pb_word_incdec("PB_FD_ID13", 2, "iy", True)
emit_pb_word_incdec("PB_FD_ID1B", 2, "iy", False)

# prefixed control stack/return/etc
P.label("PB_POP_HL_MEM")
P.call("SUB_POP16")
mem_wr(T6, inc=True, ea=EA_BASE, base=P_HL)
mem_wr(T7)
P.emit("RETIRE")

P.label("PB_PUSH_HL_MEM")
mem_rd(T6, inc=True, ea=EA_BASE, base=P_HL)
mem_rd(T7)
P.call("SUB_PUSH16")
P.emit("RETIRE")

P.label("PB_DD_D1")
P.call("SUB_POP16")
mem_wr(T6, inc=True, ea=EA_IMM16)
mem_wr(T7)
P.emit("RETIRE")

P.label("PB_DD_D5")
mem_rd(T6, inc=True, ea=EA_IMM16)
mem_rd(T7)
P.call("SUB_PUSH16")
P.emit("RETIRE")

P.label("PB_DD_F1")
P.call("SUB_POP16")
mem_wr(T6, inc=True, ea=EA_D16, base=PC_NEXT_L)
mem_wr(T7)
P.emit("RETIRE")

P.label("PB_DD_F5")
mem_rd(T6, inc=True, ea=EA_D16, base=PC_NEXT_L)
mem_rd(T7)
P.call("SUB_PUSH16")
P.emit("RETIRE")

P.label("PB_FD_F5")
# Set up SP-2 before reading the immediate so the address setup can run
# while the front end is still streaming the operand bytes.
alu16(SPL, V_TWO, F_SUB, noflags=True)
mem_wr(OP0, ea=EA_BASE, base=SPL, inc=True)
mem_wr(OP1)
P.emit("RETIRE")

P.label("PB_EX_IDX_HL")
mov16(P_T67, P_HL)
mov16(P_HL, P_HLIDX)
mov16(P_HLIDX, P_T67)
P.emit("RETIRE")

P.label("PB_DD_JP_HL")
pc_set16(P_HL)
P.emit("RETIRE")

P.label("PB_FD_JP_REL")
mov16(P_T23, PC_NEXT_L)
alu16(P_T23, OP0, F_ADD, noflags=True)
pc_set16(P_T23)
P.emit("RETIRE")

P.label("PB_DD_JPCC")
P.emit("EVAL_CC", opt=0)
P.jif("CCF", "PB_DD_JPCC_SKIP")
pc_set16(P_HL)
P.emit("RETIRE")
P.label("PB_DD_JPCC_SKIP")
P.emit("RETIRE")

P.label("PB_FD_JPCC")
P.emit("EVAL_CC", opt=0)
P.jif("CCF", "PB_FD_JPCC_SKIP")
mov16(P_T23, PC_NEXT_L)
alu16(P_T23, OP0, F_ADD, noflags=True)
pc_set16(P_T23)
P.emit("RETIRE")
P.label("PB_FD_JPCC_SKIP")
P.emit("RETIRE")

P.label("PB_DD_CALL_HL")
mov16(P_T67, PC_NEXT_L)
P.call("SUB_PUSH16")
pc_set16(P_HL)
P.emit("RETIRE")

P.label("PB_FD_CALL_REL")
mov16(P_T23, PC_NEXT_L)
alu16(P_T23, OP0, F_ADD, noflags=True)
mov16(P_T67, PC_NEXT_L)
P.call("SUB_PUSH16")
pc_set16(P_T23)
P.emit("RETIRE")

P.label("PB_DD_CALLCC")
P.emit("EVAL_CC", opt=0)
P.jif("CCF", "PB_DD_CALLCC_SKIP")
mov16(P_T67, PC_NEXT_L)
P.call("SUB_PUSH16")
pc_set16(P_HL)
P.emit("RETIRE")
P.label("PB_DD_CALLCC_SKIP")
P.emit("RETIRE")

P.label("PB_FD_CALLCC")
P.emit("EVAL_CC", opt=0)
P.jif("CCF", "PB_FD_CALLCC_SKIP")
mov16(P_T23, PC_NEXT_L)
alu16(P_T23, OP0, F_ADD, noflags=True)
mov16(P_T67, PC_NEXT_L)
P.call("SUB_PUSH16")
pc_set16(P_T23)
P.emit("RETIRE")
P.label("PB_FD_CALLCC_SKIP")
P.emit("RETIRE")

# ----------------------------------------------------------------------
# Z280 prefixed ED routines
# ----------------------------------------------------------------------
# prefixed ED word rr,(IX/Y+d8) / (IX/Y+d8),rr
P.label("EDX_WORD_LD_RR")
mem_rd(T0, inc=True, ea=EA_D8, base=P_HLIDX)
mem_rd(T1)
mov16(V_DYNRR, P_T01)
P.emit("RETIRE")
P.label("EDX_WORD_ST_RR")
rd_dyn16(P_T01)
mem_wr(T0, inc=True, ea=EA_D8, base=P_HLIDX)
mem_wr(T1)
P.emit("RETIRE")

# prefixed ED EX A,src
for pf in (1, 2):
    for fld in range(8):
        P.label("EDX_EXA_%d_%d" % (pf, fld))
        mov(T1, A)
        P.call("SUB_PRD_%d_%d" % (pf, fld))
        mov(T2, T0)
        mov(T0, T1)
        P.call("SUB_PWR_%d_%d" % (pf, fld))
        mov(A, T2)
        P.emit("RETIRE")

# prefixed ED IN/OUT r,(C)
for pf in (1, 2):
    for fld in range(8):
        P.label("EDX_IN_%d_%d" % (pf, fld))
        P.jif("IO_PRIV", "TRAP_PRIV")
        P.emit("IO_RD", a=T0, b=C, opt=2)
        P.call("SUB_IN_FLAGS")
        P.call("SUB_PWR_%d_%d" % (pf, fld))
        P.emit("RETIRE")
        P.label("EDX_OUT_%d_%d" % (pf, fld))
        P.jif("IO_PRIV", "TRAP_PRIV")
        P.call("SUB_PRD_%d_%d" % (pf, fld))
        P.emit("IO_WR", a=T0, b=C, opt=2)
        P.emit("RETIRE")

# prefixed ED LDUD/LDUP A,(IX/Y+d8) and stores
P.label("EDX_LDUD")
P.jif("USER", "TRAP_PRIV")
P.jif("BLK_REP", "EDX_LDUP_PATH")
P.emit("FORCE_USER")
P.jmp("EDX_LDUD_GO")
P.label("EDX_LDUP_PATH")
P.emit("FORCE_UPROG")
P.label("EDX_LDUD_GO")
P.jif("BLK_DEC", "EDX_LDUD_STORE")
mem_rd(A, ea=EA_D8, base=P_HLIDX)
P.jmp("EDX_LDUD_FIN")
P.label("EDX_LDUD_STORE")
mem_wr(A, ea=EA_D8, base=P_HLIDX)
P.label("EDX_LDUD_FIN")
mov(T0, F)
alu(T0, V_FE, F_AND, noflags=True)
mov(F, T0)
P.emit("RETIRE")

# prefixed ED byte multiply/divide operand wrappers
for pf in (1, 2):
    for fld in range(8):
        for kind, target in (("MUL", "MUL8_LOADED"), ("DIV", "DIV8_LOADED")):
            P.label("EDX_%s_%d_%d" % (kind, pf, fld))
            mov(T7, F)
            if pf == 2 and fld == 7:
                P.call("SUB_PRD_IMM7")
            else:
                P.call("SUB_PRD_%d_%d" % (pf, fld))
            P.jmp(target)

# prefixed ED word source load subroutines
for pf in (1, 2):
    for mode in range(4):
        P.label("SUB_EDX_SRC_%d_%d" % (pf, mode))
        if pf == 1:
            if mode == 0:
                mem_rd(T0, inc=True, ea=EA_BASE, base=P_HL)
                mem_rd(T1)
            elif mode == 1:
                mem_rd(T0, inc=True, ea=EA_IMM16)
                mem_rd(T1)
            elif mode == 2:
                mov16(P_T01, P_IX)
            else:
                mem_rd(T0, inc=True, ea=EA_D16, base=PC_NEXT_L)
                mem_rd(T1)
        else:
            if mode == 0:
                mem_rd(T0, inc=True, ea=EA_D16, base=P_IX)
                mem_rd(T1)
            elif mode == 1:
                mem_rd(T0, inc=True, ea=EA_D16, base=P_IY)
                mem_rd(T1)
            elif mode == 2:
                mov16(P_T01, P_IY)
            else:
                mov16(P_T01, OP0)
        P.uret()

# prefixed ED word multiply/divide/addw/subw/cpw wrappers
for pf in (1, 2):
    for mode in range(4):
        for variant, target in (
            ("MULWS", "ED_MULTW_VAL"), ("MULWU", "ED_MULTW_VAL"),
            ("DIVWS", "ED_DIVW_VAL"), ("DIVWU", "ED_DIVW_VAL"),
            ("ADDW", "ED_ADDW_VAL"), ("SUBW", "ED_SUBW_VAL"),
            ("CPW", "ED_CPW_VAL"), ("NOP", None)):
            P.label("EDX_W_%d_%d_%s" % (pf, mode, variant))
            if variant in ("MULWS", "MULWU", "DIVWS", "DIVWU"):
                mov(T7, F)
            P.call("SUB_EDX_SRC_%d_%d" % (pf, mode))
            if target is not None:
                P.jmp(target)
            else:
                P.emit("RETIRE")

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
B(0x09, "ADD16_BC")
B(0x19, "ADD16_DE")
B(0x29, "ADD16_HL")
B(0x39, "ADD16_SP")
B(0xE3, "EX_SP_HL")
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
E(0x4A, "ADC16_BC"); E(0x5A, "ADC16_DE")
E(0x6A, "ADC16_HL"); E(0x7A, "ADC16_SP")
E(0x42, "SBC16_BC"); E(0x52, "SBC16_DE")
E(0x62, "SBC16_HL"); E(0x72, "SBC16_SP")
E(0x46, "ED_IM0"); E(0x4E, "ED_IM3"); E(0x56, "ED_IM1"); E(0x5E, "ED_IM2")
E(0x55, "ED_RETIL")
E(0x66, "ED_LDCTL_RD")
E(0x6E, "ED_LDCTL_WR")
E(0x71, "ED_SC", 2)
E(0x77, "ED_DI_MASK", 1)
E(0x7E, "ED_DI_MASK", 1)
E(0x7F, "ED_EI_MASK", 1)
E(0x4C, "ED_NEG_HL")
E(0x64, "ED_EXTS_A")
E(0x6C, "ED_EXTS_HL")
E(0x6D, "ED_ADD_HL_A")
for op in (0xC6, 0xD6, 0xE6, 0xF6):
    E(op, "ED_ADDW")
for op in (0xCE, 0xDE, 0xEE, 0xFE):
    E(op, "ED_SUBW")
for op in (0xC7, 0xD7, 0xE7, 0xF7):
    E(op, "ED_CPW")
E(0x87, "ED_LDCTL_RD_USP")
E(0x8F, "ED_LDCTL_WR_USP")
for op in (0xA0, 0xA8, 0xB0, 0xB8):
    E(op, "BLK_LD")
for op in (0xA1, 0xA9, 0xB1, 0xB9):
    E(op, "BLK_CP")
E(0xB7, "ED_INW")
E(0xBF, "ED_OUTW")
for op in (0x82, 0x83, 0x8A, 0x8B, 0x92, 0x93, 0x9A, 0x9B,
           0xA2, 0xA3, 0xAA, 0xAB, 0xB2, 0xB3, 0xBA, 0xBB):
    E(op, "BLK_IO")
for op in (0x86, 0x8E, 0x96, 0x9E):
    E(op, "ED_LDUD")
for op in range(0xC0, 0x100):
    lo = op & 7
    odd3 = (op & 0x08) != 0
    if lo in (0, 1):
        E(op, "ED_MUL8")
    elif lo in (4, 5):
        E(op, "ED_DIV8")
    elif lo in (2, 3):
        if not odd3:
            E(op, "ED_MULTW")
        else:
            E(op, "ED_DIVW")

# ED extended address forms, word loads/stores, RLD/RRD, IN/OUT r,(C)
for op in range(0x00, 0x40):
    lo = op & 7
    idx = (op >> 3) & 7
    if lo in (2, 3, 4, 5):
        labs = {2: "ED_EXT_LDA", 3: "ED_EXT_ST_A",
                4: "ED_EXT_LD_HL", 5: "ED_EXT_ST_HL"}
        E(op, "%s_M%d" % (labs[lo], idx),
          0 if idx in (1, 2, 3) else 2)
    elif lo == 6:
        E(op, "ED_WORD_ST_RR" if (op & 0x08) else "ED_WORD_LD_RR", 0)
    elif lo == 7:
        E(op, "ED_EX_A", 0)
for op in (0x43, 0x53, 0x63, 0x73):
    E(op, "ED_EXT_ST_NN_RR", 2)
for op in (0x4B, 0x5B, 0x6B, 0x7B):
    E(op, "ED_EXT_LD_RR_NN", 2)
E(0x47, "ED_LD_I_A")
E(0x4F, "ED_LD_R_A")
E(0x57, "ED_LD_A_I")
E(0x5F, "ED_LD_A_R")
E(0x65, "OP_PCACHE")                   # PCACHE
E(0x67, "ED_RRD")
E(0x6F, "ED_RLD")
E(0x70, "ED_TSTI")
E(0xEF, "ED_EX_HL")
for field in (0, 1, 2, 3, 4, 5, 7):
    E(0x40 + (field << 3), "ED_IN_C", 0)
    E(0x41 + (field << 3), "ED_OUT_C", 0)

# CB table: every opcode goes to CB_EXEC
cb = {op: "CB_EXEC" for op in range(256)}
cb_extra = {op: 0 for op in range(256)}

code = P.resolve()

# ----------------------------------------------------------------------
# emit microcode hex
# ----------------------------------------------------------------------
def pack(op, a, b, opt, cond, tgt, useq=0, hctl=0):
    return (op | (a << 5) | (b << 11) | (opt << 17) |
            (cond << 24) | (tgt << 30) | (useq << 42) | (hctl << 44))

# full 48-bit image for inspection, plus 24-bit halves used by the
# two M9K-friendly ROM arrays in z280_tiny.v
nop = pack(OP["NOP"], 0, 0, 0, 0, 0)
words = [pack(*row) for row in code] + [nop] * (4096 - len(code))
with open(os.path.join(RTL, "z280_ucode.hex"), "w") as f:
    for v in words:
        f.write("%012x\n" % v)
with open(os.path.join(RTL, "z280_ucode_lo.hex"), "w") as f:
    for v in words:
        f.write("%06x\n" % (v & 0xffffff))
with open(os.path.join(RTL, "z280_ucode_hi.hex"), "w") as f:
    for v in words:
        f.write("%06x\n" % ((v >> 24) & 0xffffff))

# ----------------------------------------------------------------------
# emit decoder hex 1024 x 16-bit: {2'b0, extra[2:0], entry[10:0]}
# ----------------------------------------------------------------------
def resolve_map(m, labels):
    return {k: labels[v] if isinstance(v, str) else v for k, v in m.items()}

# decoder tables: 0=base, 1=DD, 2=FD, 3=ED, 4=DD+ED, 5=FD+ED, 6=CB
# Pad to 2048 entries for the 11-bit ROM address.
def build_pf_base_table(pf):
    m = {}
    ex = {}
    def S(op, lab, n=0):
        m[op] = lab
        ex[op] = n
    for op in range(256):
        S(op, "OP_NOP", 0)
    S(0x00, "OP_NOP", 0)
    S(0x01, "LD_BC_NN", 2); S(0x11, "LD_DE_NN", 2)
    S(0x31, "LD_SP_NN", 2); S(0x21, "LD_HL_NN", 2)
    S(0x02, "LD_BC_A", 0); S(0x12, "LD_DE_A", 0)
    S(0x0A, "LD_A_BC", 0); S(0x1A, "LD_A_DE", 0)
    S(0x22, "LD_NN_HL", 2); S(0x2A, "LD_HL_NN_MEM", 2)
    S(0x32, "LD_NN_A", 2); S(0x3A, "LD_A_NN", 2)
    for op, lab in ((0x07, "OP_RLCA"), (0x0F, "OP_RRCA"),
                    (0x17, "OP_RLA"), (0x1F, "OP_RRA"),
                    (0x27, "OP_DAA"), (0x2F, "OP_CPL"),
                    (0x37, "OP_SCF"), (0x3F, "OP_CCF"),
                    (0x08, "EX_AF")):
        S(op, lab, 0)
    S(0x10, "DJNZ", 1); S(0x18, "JR_E", 1)
    for op in (0x20, 0x28, 0x30, 0x38):
        S(op, "JR_CC", 1)
    for fld in range(8):
        S((fld << 3) | 4, "PB_INC_%d_%d" % (pf, fld),
          op8_disp_extra(pf, fld))
        S((fld << 3) | 5, "PB_DEC_%d_%d" % (pf, fld),
          op8_disp_extra(pf, fld))
        S((fld << 3) | 6, "PB_LDN_%d_%d" % (pf, fld),
          op8_disp_extra(pf, fld) + 1)
    if pf == 1:
        S(0x03, "PB_DD_ID03", 0); S(0x0B, "PB_DD_ID0B", 0)
        S(0x13, "PB_DD_ID13", 2); S(0x1B, "PB_DD_ID1B", 2)
        S(0x33, "PB_DD_ID33", 2); S(0x3B, "PB_DD_ID3B", 2)
    else:
        S(0x03, "PB_FD_ID03", 2); S(0x0B, "PB_FD_ID0B", 2)
        S(0x13, "PB_FD_ID13", 2); S(0x1B, "PB_FD_ID1B", 2)
        S(0x33, "OP_NOP", 0); S(0x3B, "OP_NOP", 0)
    S(0x23, "INC_HLIDX", 0); S(0x2B, "DEC_HLIDX", 0)
    S(0x09, "ADD16_BC", 0); S(0x19, "ADD16_DE", 0)
    S(0x29, "ADD16_HL", 0); S(0x39, "ADD16_SP", 0)
    # LD r,r' / (IX/Y+d) forms 0x40..0x77
    for op in range(0x40, 0x70):
        dst = (op >> 3) & 7
        src = op & 7
        if src == 6:
            S(op, "LD_R%d_MEM" % dst, 1)
        elif dst == 6:
            S(op, "LD_MEM_R%d" % src, 1)
        else:
            S(op, "LD_%02X" % op, 0)
    for op in range(0x70, 0x78):
        if op == 0x76:
            S(op, "OP_HALT", 0)
        else:
            S(op, "LD_MEM_R%d" % (op & 7), 1)
    # LD A, extended src and ALU A, extended src
    for fld in range(8):
        S(0x78 + fld, "PB_LDA_%d_%d" % (pf, fld),
          op8_disp_extra(pf, fld))
    for op in range(0x80, 0xC0):
        fld = op & 7
        S(op, "PB_ALU_%d_%d" % (pf, fld), op8_disp_extra(pf, fld))
    # opcodes whose prefixed semantics match the base instruction
    route_base = [
        0x02, 0x12, 0x0a, 0x1a, 0x32, 0x3a,
        0x07, 0x0f, 0x17, 0x1f, 0x27, 0x2f, 0x37, 0x3f, 0x08,
        0x10, 0x18, 0x20, 0x28, 0x30, 0x38, 0x01, 0x11, 0x31,
        0xc0, 0xc8, 0xd0, 0xd8, 0xe0, 0xe8, 0xf0, 0xf8, 0xc9,
        0xc6, 0xce, 0xd6, 0xde, 0xe6, 0xee, 0xf6, 0xfe,
        0xc7, 0xcf, 0xd7, 0xdf, 0xe7, 0xef, 0xf7, 0xff,
        0xd3, 0xdb, 0xd9, 0xf3, 0xfb]
    for op in route_base:
        S(op, base[op], extra.get((0, op), 0))
    # prefixed control/stack/index instructions
    S(0xE1, "POP_HLIDX", 0); S(0xE5, "PUSH_HLIDX", 0)
    S(0xE3, "EX_SP_HL", 0); S(0xE9, "JP_HL", 0); S(0xF9, "LD_SP_HL", 0)
    S(0xEB, "PB_EX_IDX_HL", 0)
    S(0xC1, "PB_POP_HL_MEM", 0); S(0xC5, "PB_PUSH_HL_MEM", 0)
    if pf == 1:
        S(0xD1, "PB_DD_D1", 2); S(0xD5, "PB_DD_D5", 2)
        S(0xF1, "PB_DD_F1", 2); S(0xF5, "PB_DD_F5", 2)
        S(0xC3, "PB_DD_JP_HL", 0)
        for op in (0xC2, 0xCA, 0xD2, 0xDA, 0xE2, 0xEA, 0xF2, 0xFA):
            S(op, "PB_DD_JPCC", 0)
        S(0xCD, "PB_DD_CALL_HL", 0)
        for op in (0xC4, 0xCC, 0xD4, 0xDC, 0xE4, 0xEC, 0xF4, 0xFC):
            S(op, "PB_DD_CALLCC", 0)
    else:
        S(0xD1, "POP_DE", 0); S(0xD5, "PUSH_DE", 0)
        S(0xF1, "POP_AF", 0); S(0xF5, "PB_FD_F5", 2)
        S(0xC3, "PB_FD_JP_REL", 2)
        for op in (0xC2, 0xCA, 0xD2, 0xDA, 0xE2, 0xEA, 0xF2, 0xFA):
            S(op, "PB_FD_JPCC", 2)
        S(0xCD, "PB_FD_CALL_REL", 2)
        for op in (0xC4, 0xCC, 0xD4, 0xDC, 0xE4, 0xEC, 0xF4, 0xFC):
            S(op, "PB_FD_CALLCC", 2)
    return m, ex

def build_pf_ed_table(pf):
    m = {}
    ex = {}
    def S(op, lab, n=0):
        m[op] = lab
        ex[op] = n
    for op in range(256):
        S(op, "OP_NOP", 0)
    for op in range(0x40):
        lo = op & 7
        fld = (op >> 3) & 7
        if lo in (2, 3, 4, 5):
            lab = {2: "ED_EXT_LDA", 3: "ED_EXT_ST_A",
                   4: "ED_EXT_LD_HL", 5: "ED_EXT_ST_HL"}[lo]
            S(op, "%s_M%d" % (lab, fld),
              0 if fld in (1, 2, 3) else 2)
        elif lo == 6:
            S(op, "EDX_WORD_ST_RR" if (op & 8) else "EDX_WORD_LD_RR", 1)
        elif lo == 7:
            S(op, "EDX_EXA_%d_%d" % (pf, fld), op8_disp_extra(pf, fld))
    for op in range(0x40, 0x80):
        if op == 0x6D:
            S(op, "ED_ADD_HL_A", 0)
        elif op == 0x66:
            S(op, "ED_LDCTL_RD", 0)
        elif op == 0x6E:
            S(op, "ED_LDCTL_WR", 0)
        elif (op & 0x0F) == 0x0A and 0x4A <= op <= 0x7A:
            rr = (op >> 4) & 3
            S(op, ("ADC16_BC", "ADC16_DE", "ADC16_HL", "ADC16_SP")[rr], 0)
        elif (op & 0x0F) == 0x02 and 0x42 <= op <= 0x72:
            rr = (op >> 4) & 3
            S(op, ("SBC16_BC", "SBC16_DE", "SBC16_HL", "SBC16_SP")[rr], 0)
        elif (op & 7) == 0:
            fld = (op >> 3) & 7
            S(op, "EDX_IN_%d_%d" % (pf, fld), op8_disp_extra(pf, fld))
        elif (op & 7) == 1:
            fld = (op >> 3) & 7
            S(op, "EDX_OUT_%d_%d" % (pf, fld), op8_disp_extra(pf, fld))
    for op in range(0x80, 0xC0):
        if op == 0x87:
            S(op, "ED_LDCTL_RD_USP", 0)
        elif op == 0x8F:
            S(op, "ED_LDCTL_WR_USP", 0)
        elif op in (0x86, 0x8E, 0x96, 0x9E):
            S(op, "EDX_LDUD", 1)
    S(0xEF, "ED_EX_HL", 0)
    for op in range(0xC0, 0x100):
        if op == 0xEF:
            continue
        lo = op & 7
        odd = (op & 8) != 0
        fld = (op >> 3) & 7
        mode = (op >> 4) & 3
        if lo in (0, 1, 4, 5):
            kind = "MUL" if lo in (0, 1) else "DIV"
            S(op, "EDX_%s_%d_%d" % (kind, pf, fld),
              op8_disp_extra(pf, fld, 1))
        elif lo in (2, 3, 6, 7):
            if lo == 2:
                variant = "DIVWS" if odd else "MULWS"
            elif lo == 3:
                variant = "DIVWU" if odd else "MULWU"
            elif lo == 6:
                variant = "SUBW" if odd else "ADDW"
            else:
                variant = "NOP" if odd else "CPW"
            if pf == 1:
                n = 0 if mode in (0, 2) else 2
            else:
                n = 0 if mode == 2 else 2
            S(op, "EDX_W_%d_%d_%s" % (pf, mode, variant), n)
    return m, ex

dd_map, dd_extra_map = build_pf_base_table(1)
fd_map, fd_extra_map = build_pf_base_table(2)
dded_map, dded_extra_map = build_pf_ed_table(1)
fded_map, fded_extra_map = build_pf_ed_table(2)
tables = [
    (resolve_map(base, P.labels), extra),
    (resolve_map(dd_map, P.labels), {(1, k): v for k, v in dd_extra_map.items()}),
    (resolve_map(fd_map, P.labels), {(2, k): v for k, v in fd_extra_map.items()}),
    (resolve_map(ed, P.labels), {(3, k): v for k, v in ed_extra.items()}),
    (resolve_map(dded_map, P.labels), {(4, k): v for k, v in dded_extra_map.items()}),
    (resolve_map(fded_map, P.labels), {(5, k): v for k, v in fded_extra_map.items()}),
    (resolve_map(cb, P.labels), {(6, k): v for k, v in cb_extra.items()}),
]

with open(os.path.join(RTL, "z280_decode.hex"), "w") as f:
    for t in range(7):
        m, ex = tables[t]
        for op in range(256):
            lab = m.get(op, P.labels["UNIMPL"])
            n = ex.get((t, op), 0)
            f.write("%04x\n" % ((lab & 0xfff) | ((n & 7) << 12)))
    for _ in range(2048 - 7 * 256):
        f.write("0000\n")

# ----------------------------------------------------------------------
# emit small Verilog include with trap entry addresses
# ----------------------------------------------------------------------
with open(os.path.join(RTL, "z280_defs.vh"), "w") as f:
    f.write("// generated by gen/gen_core.py\n")
    f.write("localparam [11:0] UADDR_TRAP_PRIV = %d;\n" %
            P.labels["TRAP_PRIV"])
    f.write("localparam [11:0] UADDR_TRAP_ACCESS = %d;\n" %
            P.labels["TRAP_ACCESS_CUR"])
    f.write("localparam [11:0] UADDR_TRAP_SINGLE = %d;\n" %
            P.labels["TRAP_SINGLE"])
    f.write("localparam [11:0] UADDR_TRAP_INT = %d;\n" %
            P.labels["TRAP_INT"])
    f.write("localparam [11:0] UADDR_TRAP_INT_DMA = %d;\n" %
            P.labels["TRAP_INT_DMA"])
    f.write("localparam [11:0] UADDR_TRAP_NMI = %d;\n" %
            P.labels["TRAP_NMI"])
    f.write("localparam [11:0] UADDR_UNIMPL = %d;\n" %
            P.labels["UNIMPL"])

print("microcode words:", len(code), "max address:", len(code) - 1)
print("trap entries: priv=%d access=%d" %
      (P.labels["TRAP_PRIV"], P.labels["TRAP_ACCESS_CUR"]))
