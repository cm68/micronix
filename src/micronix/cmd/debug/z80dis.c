/*
 * Z80 disassembler for debug(1)
 *
 * The instruction tables and the decode switch are the ones nm(1)
 * uses for object files; only the operand formatters are simplified -
 * there are no relocation or symbol tables here, just the literal
 * address.  dbyte() is supplied by debug.c and reads the traced
 * process through ptrace.
 */

#include <stdio.h>

extern int db_byte(unsigned short);
extern char *get_symname(unsigned short);

char *r8[] = { "b", "c", "d", "e", "h", "l", "(hl)", "a" };
char *r16[] = { "bc", "de", "hl", "sp" };
char *r16a[] = { "bc", "de", "hl", "af" };
char *cc[] = { "nz", "z", "nc", "c", "po", "pe", "p", "m" };
char *alu[] = { "add a,", "adc a,", "sub ", "sbc a,", "and ", "xor ", "or ", "cp " };

int disasm_pc;

void
fmt_addr(buf, val)
char *buf;
unsigned short val;
{
    char *s;

    if ((s = get_symname(val)) != 0) {
        sprintf(buf, "%s", s);
        return;
    }
    if ((val >> 12) >= 10)
        sprintf(buf, "0%04xh", val);
    else
        sprintf(buf, "%04xh", val);
}

void
fmt_byte(buf, val)
char *buf;
unsigned char val;
{
    if (val >= 0xa0)
        sprintf(buf, "0%02xh", val);
    else
        sprintf(buf, "%02xh", val);
}

void
fmt_rel_addr(buf, target)
char *buf;
unsigned short target;
{
    fmt_addr(buf, target);
}

char *
fmt_idx(reg, d)
char *reg;
int d;
{
    static char b[16];
    int v;

    v = (char)d;
    sprintf(b, "%s%c%d", reg, v < 0 ? '-' : '+', v < 0 ? -v : v);
    return b;
}

int
dbyte(a)
long a;
{
    return db_byte((unsigned short)a);
}

int
disasm(addr, pc, buf)
long addr;
int pc;
char *buf;
{
    unsigned char op, op2, d, n;
    unsigned short nn;
    int len = 1;
    char abuf[32];
    char rel;
    int r, b;
    static char *rot[] = { "rlc", "rrc", "rl", "rr", "sla", "sra", "sll", "srl" };

    op = dbyte(addr);

    /* CB prefix - bit operations */
    if (op == 0xcb) {
        op2 = dbyte(addr + 1);
        len = 2;
        r = op2 & 7;
        b = (op2 >> 3) & 7;
        if (op2 < 0x40) {
            sprintf(buf, "%s %s", rot[b], r8[r]);
        } else if (op2 < 0x80) {
            sprintf(buf, "bit %d,%s", b, r8[r]);
        } else if (op2 < 0xc0) {
            sprintf(buf, "res %d,%s", b, r8[r]);
        } else {
            sprintf(buf, "set %d,%s", b, r8[r]);
        }
        return len;
    }

    /* ED prefix - extended */
    if (op == 0xed) {
        op2 = dbyte(addr + 1);
        len = 2;
        switch (op2) {
        case 0x40: sprintf(buf, "in b,(c)"); break;
        case 0x41: sprintf(buf, "out (c),b"); break;
        case 0x42: sprintf(buf, "sbc hl,bc"); break;
        case 0x43: nn = dbyte(addr+2) | (dbyte(addr+3)<<8); len=4;
                   disasm_pc = pc + 2;
                   fmt_addr(abuf, nn); sprintf(buf, "ld (%s),bc", abuf); break;
        case 0x44: sprintf(buf, "neg"); break;
        case 0x45: sprintf(buf, "retn"); break;
        case 0x46: sprintf(buf, "im 0"); break;
        case 0x47: sprintf(buf, "ld i,a"); break;
        case 0x48: sprintf(buf, "in c,(c)"); break;
        case 0x49: sprintf(buf, "out (c),c"); break;
        case 0x4a: sprintf(buf, "adc hl,bc"); break;
        case 0x4b: nn = dbyte(addr+2) | (dbyte(addr+3)<<8); len=4;
                   disasm_pc = pc + 2;
                   fmt_addr(abuf, nn); sprintf(buf, "ld bc,(%s)", abuf); break;
        case 0x4d: sprintf(buf, "reti"); break;
        case 0x4f: sprintf(buf, "ld r,a"); break;
        case 0x50: sprintf(buf, "in d,(c)"); break;
        case 0x51: sprintf(buf, "out (c),d"); break;
        case 0x52: sprintf(buf, "sbc hl,de"); break;
        case 0x53: nn = dbyte(addr+2) | (dbyte(addr+3)<<8); len=4;
                   disasm_pc = pc + 2;
                   fmt_addr(abuf, nn); sprintf(buf, "ld (%s),de", abuf); break;
        case 0x56: sprintf(buf, "im 1"); break;
        case 0x57: sprintf(buf, "ld a,i"); break;
        case 0x58: sprintf(buf, "in e,(c)"); break;
        case 0x59: sprintf(buf, "out (c),e"); break;
        case 0x5a: sprintf(buf, "adc hl,de"); break;
        case 0x5b: nn = dbyte(addr+2) | (dbyte(addr+3)<<8); len=4;
                   disasm_pc = pc + 2;
                   fmt_addr(abuf, nn); sprintf(buf, "ld de,(%s)", abuf); break;
        case 0x5e: sprintf(buf, "im 2"); break;
        case 0x5f: sprintf(buf, "ld a,r"); break;
        case 0x60: sprintf(buf, "in h,(c)"); break;
        case 0x61: sprintf(buf, "out (c),h"); break;
        case 0x62: sprintf(buf, "sbc hl,hl"); break;
        case 0x67: sprintf(buf, "rrd"); break;
        case 0x68: sprintf(buf, "in l,(c)"); break;
        case 0x69: sprintf(buf, "out (c),l"); break;
        case 0x6a: sprintf(buf, "adc hl,hl"); break;
        case 0x6f: sprintf(buf, "rld"); break;
        case 0x72: sprintf(buf, "sbc hl,sp"); break;
        case 0x73: nn = dbyte(addr+2) | (dbyte(addr+3)<<8); len=4;
                   disasm_pc = pc + 2;
                   fmt_addr(abuf, nn); sprintf(buf, "ld (%s),sp", abuf); break;
        case 0x78: sprintf(buf, "in a,(c)"); break;
        case 0x79: sprintf(buf, "out (c),a"); break;
        case 0x7a: sprintf(buf, "adc hl,sp"); break;
        case 0x7b: nn = dbyte(addr+2) | (dbyte(addr+3)<<8); len=4;
                   disasm_pc = pc + 2;
                   fmt_addr(abuf, nn); sprintf(buf, "ld sp,(%s)", abuf); break;
        case 0xa0: sprintf(buf, "ldi"); break;
        case 0xa1: sprintf(buf, "cpi"); break;
        case 0xa2: sprintf(buf, "ini"); break;
        case 0xa3: sprintf(buf, "outi"); break;
        case 0xa8: sprintf(buf, "ldd"); break;
        case 0xa9: sprintf(buf, "cpd"); break;
        case 0xaa: sprintf(buf, "ind"); break;
        case 0xab: sprintf(buf, "outd"); break;
        case 0xb0: sprintf(buf, "ldir"); break;
        case 0xb1: sprintf(buf, "cpir"); break;
        case 0xb2: sprintf(buf, "inir"); break;
        case 0xb3: sprintf(buf, "otir"); break;
        case 0xb8: sprintf(buf, "lddr"); break;
        case 0xb9: sprintf(buf, "cpdr"); break;
        case 0xba: sprintf(buf, "indr"); break;
        case 0xbb: sprintf(buf, "otdr"); break;
        default: sprintf(buf, "db 0edh,0%02xh", op2); break;
        }
        return len;
    }

    /* DD/FD prefix - IX/IY */
    if (op == 0xdd || op == 0xfd) {
        char *ir = (op == 0xdd) ? "ix" : "iy";
        op2 = dbyte(addr + 1);
        len = 2;

        if (op2 == 0x21) {
            nn = dbyte(addr+2) | (dbyte(addr+3)<<8); len=4;
            disasm_pc = pc + 2;
            fmt_addr(abuf, nn); sprintf(buf, "ld %s,%s", ir, abuf);
        } else if (op2 == 0x22) {
            nn = dbyte(addr+2) | (dbyte(addr+3)<<8); len=4;
            disasm_pc = pc + 2;
            fmt_addr(abuf, nn); sprintf(buf, "ld (%s),%s", abuf, ir);
        } else if (op2 == 0x23) {
            sprintf(buf, "inc %s", ir);
        } else if (op2 == 0x2a) {
            nn = dbyte(addr+2) | (dbyte(addr+3)<<8); len=4;
            disasm_pc = pc + 2;
            fmt_addr(abuf, nn); sprintf(buf, "ld %s,(%s)", ir, abuf);
        } else if (op2 == 0x2b) {
            sprintf(buf, "dec %s", ir);
        } else if (op2 == 0x34) {
            d = dbyte(addr+2); len=3;
            sprintf(buf, "inc (%s)", fmt_idx(ir, d));
        } else if (op2 == 0x35) {
            d = dbyte(addr+2); len=3;
            sprintf(buf, "dec (%s)", fmt_idx(ir, d));
        } else if (op2 == 0x36) {
            d = dbyte(addr+2); n = dbyte(addr+3); len=4;
            sprintf(buf, "ld (%s),0%02xh", fmt_idx(ir, d), n);
        } else if (op2 == 0xe1) {
            sprintf(buf, "pop %s", ir);
        } else if (op2 == 0xe3) {
            sprintf(buf, "ex (sp),%s", ir);
        } else if (op2 == 0xe5) {
            sprintf(buf, "push %s", ir);
        } else if (op2 == 0xe9) {
            sprintf(buf, "jp (%s)", ir);
        } else if (op2 == 0xf9) {
            sprintf(buf, "ld sp,%s", ir);
        } else if ((op2 & 0xc0) == 0x40 && (op2 & 7) == 6) {
            /* ld r,(ix+d) */
            d = dbyte(addr+2); len=3;
            sprintf(buf, "ld %s,(%s)", r8[(op2>>3)&7], fmt_idx(ir, d));
        } else if ((op2 & 0xc0) == 0x40 && ((op2>>3) & 7) == 6) {
            /* ld (ix+d),r */
            d = dbyte(addr+2); len=3;
            sprintf(buf, "ld (%s),%s", fmt_idx(ir, d), r8[op2&7]);
        } else if ((op2 & 0xc0) == 0x80 && (op2 & 7) == 6) {
            /* alu (ix+d) */
            d = dbyte(addr+2); len=3;
            sprintf(buf, "%s(%s)", alu[(op2>>3)&7], fmt_idx(ir, d));
        } else if (op2 == 0xcb) {
            /* DD/FD CB d op */
            int b;
            static char *rot[] = { "rlc", "rrc", "rl", "rr", "sla", "sra", "sll", "srl" };
            d = dbyte(addr+2);
            op2 = dbyte(addr+3);
            len = 4;
            b = (op2 >> 3) & 7;
            if (op2 < 0x40) {
                sprintf(buf, "%s (%s)", rot[b], fmt_idx(ir, d));
            } else if (op2 < 0x80) {
                sprintf(buf, "bit %d,(%s)", b, fmt_idx(ir, d));
            } else if (op2 < 0xc0) {
                sprintf(buf, "res %d,(%s)", b, fmt_idx(ir, d));
            } else {
                sprintf(buf, "set %d,(%s)", b, fmt_idx(ir, d));
            }
        } else {
            sprintf(buf, "db 0%02xh,0%02xh", op, op2);
        }
        return len;
    }

    /* main opcodes */
    switch (op) {
    case 0x00: sprintf(buf, "nop"); break;
    case 0x01: nn = dbyte(addr+1) | (dbyte(addr+2)<<8); len=3;
               disasm_pc = pc + 1;
               fmt_addr(abuf, nn); sprintf(buf, "ld bc,%s", abuf); break;
    case 0x02: sprintf(buf, "ld (bc),a"); break;
    case 0x03: sprintf(buf, "inc bc"); break;
    case 0x04: sprintf(buf, "inc b"); break;
    case 0x05: sprintf(buf, "dec b"); break;
    case 0x06: disasm_pc = pc + 1;
               fmt_byte(abuf, dbyte(addr+1)); sprintf(buf, "ld b,%s", abuf); len=2; break;
    case 0x07: sprintf(buf, "rlca"); break;
    case 0x08: sprintf(buf, "ex af,af'"); break;
    case 0x09: sprintf(buf, "add hl,bc"); break;
    case 0x0a: sprintf(buf, "ld a,(bc)"); break;
    case 0x0b: sprintf(buf, "dec bc"); break;
    case 0x0c: sprintf(buf, "inc c"); break;
    case 0x0d: sprintf(buf, "dec c"); break;
    case 0x0e: disasm_pc = pc + 1;
               fmt_byte(abuf, dbyte(addr+1)); sprintf(buf, "ld c,%s", abuf); len=2; break;
    case 0x0f: sprintf(buf, "rrca"); break;

    case 0x10: rel = dbyte(addr+1); len=2;
               nn = pc + 2 + rel;
               fmt_rel_addr(abuf, nn); sprintf(buf, "djnz %s", abuf); break;
    case 0x11: nn = dbyte(addr+1) | (dbyte(addr+2)<<8); len=3;
               disasm_pc = pc + 1;
               fmt_addr(abuf, nn); sprintf(buf, "ld de,%s", abuf); break;
    case 0x12: sprintf(buf, "ld (de),a"); break;
    case 0x13: sprintf(buf, "inc de"); break;
    case 0x14: sprintf(buf, "inc d"); break;
    case 0x15: sprintf(buf, "dec d"); break;
    case 0x16: disasm_pc = pc + 1;
               fmt_byte(abuf, dbyte(addr+1)); sprintf(buf, "ld d,%s", abuf); len=2; break;
    case 0x17: sprintf(buf, "rla"); break;
    case 0x18: rel = dbyte(addr+1); len=2;
               nn = pc + 2 + rel;
               fmt_rel_addr(abuf, nn); sprintf(buf, "jr %s", abuf); break;
    case 0x19: sprintf(buf, "add hl,de"); break;
    case 0x1a: sprintf(buf, "ld a,(de)"); break;
    case 0x1b: sprintf(buf, "dec de"); break;
    case 0x1c: sprintf(buf, "inc e"); break;
    case 0x1d: sprintf(buf, "dec e"); break;
    case 0x1e: disasm_pc = pc + 1;
               fmt_byte(abuf, dbyte(addr+1)); sprintf(buf, "ld e,%s", abuf); len=2; break;
    case 0x1f: sprintf(buf, "rra"); break;

    case 0x20: rel = dbyte(addr+1); len=2;
               nn = pc + 2 + rel;
               fmt_rel_addr(abuf, nn); sprintf(buf, "jr nz,%s", abuf); break;
    case 0x21: nn = dbyte(addr+1) | (dbyte(addr+2)<<8); len=3;
               disasm_pc = pc + 1;
               fmt_addr(abuf, nn); sprintf(buf, "ld hl,%s", abuf); break;
    case 0x22: nn = dbyte(addr+1) | (dbyte(addr+2)<<8); len=3;
               disasm_pc = pc + 1;
               fmt_addr(abuf, nn); sprintf(buf, "ld (%s),hl", abuf); break;
    case 0x23: sprintf(buf, "inc hl"); break;
    case 0x24: sprintf(buf, "inc h"); break;
    case 0x25: sprintf(buf, "dec h"); break;
    case 0x26: disasm_pc = pc + 1;
               fmt_byte(abuf, dbyte(addr+1)); sprintf(buf, "ld h,%s", abuf); len=2; break;
    case 0x27: sprintf(buf, "daa"); break;
    case 0x28: rel = dbyte(addr+1); len=2;
               nn = pc + 2 + rel;
               fmt_rel_addr(abuf, nn); sprintf(buf, "jr z,%s", abuf); break;
    case 0x29: sprintf(buf, "add hl,hl"); break;
    case 0x2a: nn = dbyte(addr+1) | (dbyte(addr+2)<<8); len=3;
               disasm_pc = pc + 1;
               fmt_addr(abuf, nn); sprintf(buf, "ld hl,(%s)", abuf); break;
    case 0x2b: sprintf(buf, "dec hl"); break;
    case 0x2c: sprintf(buf, "inc l"); break;
    case 0x2d: sprintf(buf, "dec l"); break;
    case 0x2e: disasm_pc = pc + 1;
               fmt_byte(abuf, dbyte(addr+1)); sprintf(buf, "ld l,%s", abuf); len=2; break;
    case 0x2f: sprintf(buf, "cpl"); break;

    case 0x30: rel = dbyte(addr+1); len=2;
               nn = pc + 2 + rel;
               fmt_rel_addr(abuf, nn); sprintf(buf, "jr nc,%s", abuf); break;
    case 0x31: nn = dbyte(addr+1) | (dbyte(addr+2)<<8); len=3;
               disasm_pc = pc + 1;
               fmt_addr(abuf, nn); sprintf(buf, "ld sp,%s", abuf); break;
    case 0x32: nn = dbyte(addr+1) | (dbyte(addr+2)<<8); len=3;
               disasm_pc = pc + 1;
               fmt_addr(abuf, nn); sprintf(buf, "ld (%s),a", abuf); break;
    case 0x33: sprintf(buf, "inc sp"); break;
    case 0x34: sprintf(buf, "inc (hl)"); break;
    case 0x35: sprintf(buf, "dec (hl)"); break;
    case 0x36: disasm_pc = pc + 1;
               fmt_byte(abuf, dbyte(addr+1)); sprintf(buf, "ld (hl),%s", abuf); len=2; break;
    case 0x37: sprintf(buf, "scf"); break;
    case 0x38: rel = dbyte(addr+1); len=2;
               nn = pc + 2 + rel;
               fmt_rel_addr(abuf, nn); sprintf(buf, "jr c,%s", abuf); break;
    case 0x39: sprintf(buf, "add hl,sp"); break;
    case 0x3a: nn = dbyte(addr+1) | (dbyte(addr+2)<<8); len=3;
               disasm_pc = pc + 1;
               fmt_addr(abuf, nn); sprintf(buf, "ld a,(%s)", abuf); break;
    case 0x3b: sprintf(buf, "dec sp"); break;
    case 0x3c: sprintf(buf, "inc a"); break;
    case 0x3d: sprintf(buf, "dec a"); break;
    case 0x3e: disasm_pc = pc + 1;
               fmt_byte(abuf, dbyte(addr+1)); sprintf(buf, "ld a,%s", abuf); len=2; break;
    case 0x3f: sprintf(buf, "ccf"); break;

    case 0x76: sprintf(buf, "halt"); break;

    case 0xc0: sprintf(buf, "ret nz"); break;
    case 0xc1: sprintf(buf, "pop bc"); break;
    case 0xc2: nn = dbyte(addr+1) | (dbyte(addr+2)<<8); len=3;
               disasm_pc = pc + 1;
               fmt_addr(abuf, nn); sprintf(buf, "jp nz,%s", abuf); break;
    case 0xc3: nn = dbyte(addr+1) | (dbyte(addr+2)<<8); len=3;
               disasm_pc = pc + 1;
               fmt_addr(abuf, nn); sprintf(buf, "jp %s", abuf); break;
    case 0xc4: nn = dbyte(addr+1) | (dbyte(addr+2)<<8); len=3;
               disasm_pc = pc + 1;
               fmt_addr(abuf, nn); sprintf(buf, "call nz,%s", abuf); break;
    case 0xc5: sprintf(buf, "push bc"); break;
    case 0xc6: disasm_pc = pc + 1;
               fmt_byte(abuf, dbyte(addr+1)); sprintf(buf, "add a,%s", abuf); len=2; break;
    case 0xc7: sprintf(buf, "rst 00h"); break;
    case 0xc8: sprintf(buf, "ret z"); break;
    case 0xc9: sprintf(buf, "ret"); break;
    case 0xca: nn = dbyte(addr+1) | (dbyte(addr+2)<<8); len=3;
               disasm_pc = pc + 1;
               fmt_addr(abuf, nn); sprintf(buf, "jp z,%s", abuf); break;
    case 0xcc: nn = dbyte(addr+1) | (dbyte(addr+2)<<8); len=3;
               disasm_pc = pc + 1;
               fmt_addr(abuf, nn); sprintf(buf, "call z,%s", abuf); break;
    case 0xcd: nn = dbyte(addr+1) | (dbyte(addr+2)<<8); len=3;
               disasm_pc = pc + 1;
               fmt_addr(abuf, nn); sprintf(buf, "call %s", abuf); break;
    case 0xce: disasm_pc = pc + 1;
               fmt_byte(abuf, dbyte(addr+1)); sprintf(buf, "adc a,%s", abuf); len=2; break;
    case 0xcf: sprintf(buf, "rst 08h"); break;

    case 0xd0: sprintf(buf, "ret nc"); break;
    case 0xd1: sprintf(buf, "pop de"); break;
    case 0xd2: nn = dbyte(addr+1) | (dbyte(addr+2)<<8); len=3;
               disasm_pc = pc + 1;
               fmt_addr(abuf, nn); sprintf(buf, "jp nc,%s", abuf); break;
    case 0xd3: sprintf(buf, "out (0%02xh),a", dbyte(addr+1)); len=2; break;
    case 0xd4: nn = dbyte(addr+1) | (dbyte(addr+2)<<8); len=3;
               disasm_pc = pc + 1;
               fmt_addr(abuf, nn); sprintf(buf, "call nc,%s", abuf); break;
    case 0xd5: sprintf(buf, "push de"); break;
    case 0xd6: disasm_pc = pc + 1;
               fmt_byte(abuf, dbyte(addr+1)); sprintf(buf, "sub %s", abuf); len=2; break;
    case 0xd7: sprintf(buf, "rst 10h"); break;
    case 0xd8: sprintf(buf, "ret c"); break;
    case 0xd9: sprintf(buf, "exx"); break;
    case 0xda: nn = dbyte(addr+1) | (dbyte(addr+2)<<8); len=3;
               disasm_pc = pc + 1;
               fmt_addr(abuf, nn); sprintf(buf, "jp c,%s", abuf); break;
    case 0xdb: sprintf(buf, "in a,(0%02xh)", dbyte(addr+1)); len=2; break;
    case 0xdc: nn = dbyte(addr+1) | (dbyte(addr+2)<<8); len=3;
               disasm_pc = pc + 1;
               fmt_addr(abuf, nn); sprintf(buf, "call c,%s", abuf); break;
    case 0xde: disasm_pc = pc + 1;
               fmt_byte(abuf, dbyte(addr+1)); sprintf(buf, "sbc a,%s", abuf); len=2; break;
    case 0xdf: sprintf(buf, "rst 18h"); break;

    case 0xe0: sprintf(buf, "ret po"); break;
    case 0xe1: sprintf(buf, "pop hl"); break;
    case 0xe2: nn = dbyte(addr+1) | (dbyte(addr+2)<<8); len=3;
               disasm_pc = pc + 1;
               fmt_addr(abuf, nn); sprintf(buf, "jp po,%s", abuf); break;
    case 0xe3: sprintf(buf, "ex (sp),hl"); break;
    case 0xe4: nn = dbyte(addr+1) | (dbyte(addr+2)<<8); len=3;
               disasm_pc = pc + 1;
               fmt_addr(abuf, nn); sprintf(buf, "call po,%s", abuf); break;
    case 0xe5: sprintf(buf, "push hl"); break;
    case 0xe6: disasm_pc = pc + 1;
               fmt_byte(abuf, dbyte(addr+1)); sprintf(buf, "and %s", abuf); len=2; break;
    case 0xe7: sprintf(buf, "rst 20h"); break;
    case 0xe8: sprintf(buf, "ret pe"); break;
    case 0xe9: sprintf(buf, "jp (hl)"); break;
    case 0xea: nn = dbyte(addr+1) | (dbyte(addr+2)<<8); len=3;
               disasm_pc = pc + 1;
               fmt_addr(abuf, nn); sprintf(buf, "jp pe,%s", abuf); break;
    case 0xeb: sprintf(buf, "ex de,hl"); break;
    case 0xec: nn = dbyte(addr+1) | (dbyte(addr+2)<<8); len=3;
               disasm_pc = pc + 1;
               fmt_addr(abuf, nn); sprintf(buf, "call pe,%s", abuf); break;
    case 0xee: disasm_pc = pc + 1;
               fmt_byte(abuf, dbyte(addr+1)); sprintf(buf, "xor %s", abuf); len=2; break;
    case 0xef: sprintf(buf, "rst 28h"); break;

    case 0xf0: sprintf(buf, "ret p"); break;
    case 0xf1: sprintf(buf, "pop af"); break;
    case 0xf2: nn = dbyte(addr+1) | (dbyte(addr+2)<<8); len=3;
               disasm_pc = pc + 1;
               fmt_addr(abuf, nn); sprintf(buf, "jp p,%s", abuf); break;
    case 0xf3: sprintf(buf, "di"); break;
    case 0xf4: nn = dbyte(addr+1) | (dbyte(addr+2)<<8); len=3;
               disasm_pc = pc + 1;
               fmt_addr(abuf, nn); sprintf(buf, "call p,%s", abuf); break;
    case 0xf5: sprintf(buf, "push af"); break;
    case 0xf6: disasm_pc = pc + 1;
               fmt_byte(abuf, dbyte(addr+1)); sprintf(buf, "or %s", abuf); len=2; break;
    case 0xf7: sprintf(buf, "rst 30h"); break;
    case 0xf8: sprintf(buf, "ret m"); break;
    case 0xf9: sprintf(buf, "ld sp,hl"); break;
    case 0xfa: nn = dbyte(addr+1) | (dbyte(addr+2)<<8); len=3;
               disasm_pc = pc + 1;
               fmt_addr(abuf, nn); sprintf(buf, "jp m,%s", abuf); break;
    case 0xfb: sprintf(buf, "ei"); break;
    case 0xfc: nn = dbyte(addr+1) | (dbyte(addr+2)<<8); len=3;
               disasm_pc = pc + 1;
               fmt_addr(abuf, nn); sprintf(buf, "call m,%s", abuf); break;
    case 0xfe: disasm_pc = pc + 1;
               fmt_byte(abuf, dbyte(addr+1)); sprintf(buf, "cp %s", abuf); len=2; break;
    case 0xff: sprintf(buf, "rst 38h"); break;

    default:
        /* ld r,r' and alu r patterns */
        if (op >= 0x40 && op < 0x80) {
            sprintf(buf, "ld %s,%s", r8[(op>>3)&7], r8[op&7]);
        } else if (op >= 0x80 && op < 0xc0) {
            sprintf(buf, "%s%s", alu[(op>>3)&7], r8[op&7]);
        } else {
            sprintf(buf, "db 0%02xh", op);
        }
        break;
    }

    return len;
}
