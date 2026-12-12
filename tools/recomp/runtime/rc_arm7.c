/* ARM7 core, C port of tools/arm7_interp.py. Keep branch order and error cases identical to that file. */
#include <string.h>
#include "rc_arm7.h"

#define M32 0xffffffffu

static void arm_trap(rc_arm7 *s, int status) {
    s->status = status;
    longjmp(s->trap, 1);
}

static uint32_t ld16(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8; }
static uint32_t ld32(const uint8_t *p) { return ld16(p) | ld16(p + 2) << 16; }
static void st16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void st32(uint8_t *p, uint32_t v) { st16(p, v); st16(p + 2, v >> 16); }

static uint8_t *region(rc_arm7 *s, uint32_t a, uint32_t size, uint32_t *at) {
    if (a < RC_ARM7_RAM_SIZE) {
        if (a + size > RC_ARM7_RAM_SIZE) arm_trap(s, RC_ARM7_ERR);
        *at = a;
        return s->ram;
    }
    if (a >= RC_ARM7_REG_BASE && a - RC_ARM7_REG_BASE < RC_ARM7_REG_SIZE) {
        *at = a - RC_ARM7_REG_BASE;
        return s->regs;
    }
    arm_trap(s, RC_ARM7_ERR);
    return NULL;
}

static uint32_t arm_read(rc_arm7 *s, uint32_t a, uint32_t size) {
    uint32_t at, value;
    uint8_t *m;
    if (s->io_read && (a & ~3u) - RC_ARM7_REG_BASE < RC_ARM7_REG_SIZE && s->io_read(s->io_ctx, a, size, &value)) return value;
    if (size == 4) {
        uint32_t w, sh = (a & 3) * 8;
        m = region(s, a & ~3u, 4, &at);
        w = ld32(m + at);
        return sh ? (w >> sh) | (w << (32 - sh)) : w;
    }
    if (size == 2) {
        m = region(s, a & ~1u, 2, &at);
        return ld16(m + at);
    }
    m = region(s, a, 1, &at);
    return m[at];
}

static void arm_write(rc_arm7 *s, uint32_t a, uint32_t size, uint32_t v) {
    uint32_t at;
    uint8_t *m;
    int io = s->io_write && (a & ~3u) - RC_ARM7_REG_BASE < RC_ARM7_REG_SIZE;
    if (a < RC_ARM7_RAM_SIZE) s->ram_stores++;
    if (io) s->io_write(s->io_ctx, a, size, v);
    if (size == 4) {
        m = region(s, a & ~3u, 4, &at);
        if (m == s->regs) st16(m + at, v & 0xffff);   /* the register block is 16-bit wide */
        else st32(m + at, v);
    } else if (size == 2) {
        m = region(s, a & ~1u, 2, &at);
        st16(m + at, v & 0xffff);
    } else {
        m = region(s, a, 1, &at);
        m[at] = (uint8_t)v;
    }
    if (io) s->io_post(s->io_ctx, a, size);
}

static uint32_t reg_read(const rc_arm7 *s, uint32_t idx, uint32_t pc) {
    return idx == 15 ? (pc + 8) & M32 : s->r[idx];
}

static uint32_t cpsr_word(const rc_arm7 *s) {
    return s->n << 31 | s->z << 30 | s->c << 29 | s->v << 28 | s->cpsr_low;
}

static uint32_t bank_count(uint32_t mode) { return mode == 0x11 ? 7 : 2; }
static uint32_t bank_reg(uint32_t mode, uint32_t k) { return mode == 0x11 ? 8 + k : 13 + k; }

static void set_mode(rc_arm7 *s, uint32_t nw) {
    uint32_t old = s->cpsr_low & 0x1f, k;
    if (nw == old) return;
    if (nw == 0x11 && old != 0x11) memcpy(s->user_hi, &s->r[8], sizeof s->user_hi);
    for (k = 0; k < bank_count(old); k++) s->bank[old][k] = s->r[bank_reg(old, k)];
    s->bank_ok[old] = 1;
    if (s->bank_ok[nw])
        for (k = 0; k < bank_count(nw); k++) s->r[bank_reg(nw, k)] = s->bank[nw][k];
    if (old == 0x11 && nw != 0x11) memcpy(&s->r[8], s->user_hi, sizeof s->user_hi);
    s->cpsr_low = (s->cpsr_low & ~0x1fu) | nw;
}

static void restore_cpsr(rc_arm7 *s) {
    uint32_t mode = s->cpsr_low & 0x1f, v;
    if (!s->spsr_ok[mode]) arm_trap(s, RC_ARM7_ERR);
    v = s->spsr[mode];
    s->n = v >> 31 & 1;
    s->z = v >> 30 & 1;
    s->c = v >> 29 & 1;
    s->v = v >> 28 & 1;
    set_mode(s, v & 0x1f);
    s->cpsr_low = v & 0xff;
}

uint32_t rc_arm7_enter_exception(rc_arm7 *s, uint32_t mode, uint32_t vector, uint32_t pc, uint32_t lr_offset) {
    uint32_t saved = cpsr_word(s);
    set_mode(s, mode);
    s->spsr[mode] = saved;
    s->spsr_ok[mode] = 1;
    s->r[14] = (pc + lr_offset) & M32;
    s->cpsr_low = (s->cpsr_low & 0x1f) | 0x80 | (mode == 0x11 ? 0x40u : 0);
    return vector;
}

static int cond_ok(const rc_arm7 *s, uint32_t cond) {
    uint32_t n = s->n, z = s->z, c = s->c, v = s->v;
    switch (cond) {
    case 0: return z;
    case 1: return !z;
    case 2: return c;
    case 3: return !c;
    case 4: return n;
    case 5: return !n;
    case 6: return v;
    case 7: return !v;
    case 8: return c && !z;
    case 9: return !c || z;
    case 10: return n == v;
    case 11: return n != v;
    case 12: return !z && n == v;
    case 13: return z || n != v;
    default: return 1;
    }
}

/* Barrel shifter. Returns the shifted value and sets *carry_out. */
static uint32_t shift_op(const rc_arm7 *s, uint32_t value, uint32_t kind, uint32_t amount, int by_reg, uint32_t *carry_out) {
    uint32_t c = s->c;
    switch (kind) {
    case 0: /* LSL */
        if (amount == 0) { *carry_out = c; return value; }
        if (amount < 32) { *carry_out = value >> (32 - amount) & 1; return value << amount; }
        *carry_out = amount == 32 ? (value & 1) : 0;
        return 0;
    case 1: /* LSR */
        if (amount == 0 && !by_reg) amount = 32;
        if (amount == 0) { *carry_out = c; return value; }
        if (amount < 32) { *carry_out = value >> (amount - 1) & 1; return value >> amount; }
        *carry_out = amount == 32 ? value >> 31 : 0;
        return 0;
    case 2: /* ASR */
        if (amount == 0 && !by_reg) amount = 32;
        if (amount == 0) { *carry_out = c; return value; }
        if (amount < 32) { *carry_out = value >> (amount - 1) & 1; return (uint32_t)((int32_t)value >> amount); }
        *carry_out = value >> 31;
        return value >> 31 ? M32 : 0;
    default: /* ROR, or RRX when the immediate amount is 0 */
        if (amount == 0 && !by_reg) { *carry_out = value & 1; return (value >> 1) | (c << 31); }
        if (amount == 0) { *carry_out = c; return value; }
        amount &= 31;
        if (amount == 0) { *carry_out = value >> 31; return value; }
        *carry_out = value >> (amount - 1) & 1;
        return (value >> amount) | (value << (32 - amount));
    }
}

static uint32_t data_op(rc_arm7 *s, uint32_t ins, uint32_t pc) {
    uint32_t *r = s->r;
    uint32_t opcode = ins >> 21 & 15, sbit = ins >> 20 & 1;
    uint32_t rn = ins >> 16 & 15, rd = ins >> 12 & 15;
    uint32_t op2, shifter_carry, a, carry_in, result = 0, carry = 0, overflow = 0, x = 0, y = 0, cin = 0;
    int arith = 0;

    if (ins & 0x02000000) {
        uint32_t rot = (ins >> 8 & 15) * 2, imm = ins & 255;
        op2 = rot ? (imm >> rot) | (imm << (32 - rot)) : imm;
        shifter_carry = rot ? op2 >> 31 : s->c;
    } else {
        uint32_t rm = ins & 15, amount, value;
        int by_reg = (ins >> 4 & 1) != 0;
        if (by_reg) {
            amount = r[ins >> 8 & 15] & 255;
            value = rm == 15 ? (pc + 12) & M32 : r[rm];
        } else {
            amount = ins >> 7 & 31;
            value = reg_read(s, rm, pc);
        }
        op2 = shift_op(s, value, ins >> 5 & 3, amount, by_reg, &shifter_carry);
    }

    if (opcode == 13 || opcode == 15) a = 0;
    else if (rn == 15) a = (pc + ((!(ins & 0x02000000) && (ins & 0x10)) ? 12 : 8)) & M32;
    else a = r[rn];
    carry_in = s->c;

    switch (opcode) {
    case 0: case 8: result = a & op2; break;
    case 1: case 9: result = a ^ op2; break;
    case 2: case 10: arith = 1; x = a; y = ~op2 & M32; cin = 1; break;
    case 3: arith = 1; x = op2; y = ~a & M32; cin = 1; break;
    case 4: case 11: arith = 1; x = a; y = op2; cin = 0; break;
    case 5: arith = 1; x = a; y = op2; cin = carry_in; break;
    case 6: arith = 1; x = a; y = ~op2 & M32; cin = carry_in; break;
    case 7: arith = 1; x = op2; y = ~a & M32; cin = carry_in; break;
    case 12: result = a | op2; break;
    case 13: result = op2; break;
    case 14: result = a & ~op2 & M32; break;
    default: result = ~op2 & M32; break;
    }
    if (arith) {
        uint64_t total = (uint64_t)x + y + cin;
        result = (uint32_t)total;
        carry = (uint32_t)(total >> 32);
        overflow = ((x ^ result) & (y ^ result)) >> 31 & 1;
    }

    if (sbit) {
        if (rd == 15 && opcode != 8 && opcode != 9 && opcode != 10 && opcode != 11) {
            restore_cpsr(s);
            return result & 0xfffffffcu;
        }
        s->n = result >> 31;
        s->z = result == 0;
        if (arith) { s->c = carry; s->v = overflow; }
        else s->c = shifter_carry;
    }
    if (opcode >= 8 && opcode <= 11) return (pc + 4) & M32;
    if (rd == 15) return result & 0xfffffffcu;
    r[rd] = result;
    return (pc + 4) & M32;
}

static uint32_t single_op(rc_arm7 *s, uint32_t ins, uint32_t pc) {
    uint32_t *r = s->r;
    uint32_t rn = ins >> 16 & 15, rd = ins >> 12 & 15;
    int load = ins >> 20 & 1, byte = ins >> 22 & 1, pre = ins >> 24 & 1, up = ins >> 23 & 1, wb = ins >> 21 & 1;
    uint32_t offset, base, target, address, value;

    if (ins & 0x02000000) {
        uint32_t carry;
        offset = shift_op(s, reg_read(s, ins & 15, pc), ins >> 5 & 3, ins >> 7 & 31, 0, &carry);
    } else {
        offset = ins & 0xfff;
    }
    base = reg_read(s, rn, pc);
    target = (up ? base + offset : base - offset) & M32;
    address = pre ? target : base;
    if (load) {
        value = arm_read(s, address, byte ? 1 : 4);
    } else {
        value = rd == 15 ? (pc + 12) & M32 : r[rd];
        arm_write(s, address, byte ? 1 : 4, value);
    }
    if (!pre || wb) {
        if (rn != rd || !load) r[rn] = target;
    }
    if (load) {
        if (rd == 15) return value & 0xfffffffcu;
        r[rd] = value;
    }
    return (pc + 4) & M32;
}

static uint32_t halfword_op(rc_arm7 *s, uint32_t ins, uint32_t pc) {
    uint32_t *r = s->r;
    uint32_t rn = ins >> 16 & 15, rd = ins >> 12 & 15, sh = ins >> 5 & 3;
    int load = ins >> 20 & 1, pre = ins >> 24 & 1, up = ins >> 23 & 1, wb = ins >> 21 & 1;
    uint32_t offset, base, target, address, value;

    offset = (ins & 0x400000) ? ((ins >> 4 & 0xf0) | (ins & 15)) : r[ins & 15];
    base = reg_read(s, rn, pc);
    target = (up ? base + offset : base - offset) & M32;
    address = pre ? target : base;
    if (!load) {
        if (sh == 1) arm_write(s, address, 2, r[rd]);
        else if (sh == 2 || sh == 3) arm_trap(s, RC_ARM7_ERR);   /* LDRD/STRD: not modelled */
    } else {
        if (sh == 1) {
            value = arm_read(s, address, 2);
        } else if (sh == 2) {
            value = arm_read(s, address, 1);
            if (value & 0x80) value |= 0xffffff00u;
        } else {
            value = arm_read(s, address, 2);
            if (value & 0x8000) value |= 0xffff0000u;
        }
        r[rd] = value;
    }
    if (!pre || wb) {
        if (!load || rn != rd) r[rn] = target;
    }
    return (pc + 4) & M32;
}

static uint32_t block_op(rc_arm7 *s, uint32_t ins, uint32_t pc) {
    uint32_t *r = s->r;
    uint32_t rn = ins >> 16 & 15, base, low, fin, address, next_pc, i;
    int listing[16], count = 0, k, restore = 0, has_rn = 0, has_pc = 0;
    int load = ins >> 20 & 1, pre = ins >> 24 & 1, up = ins >> 23 & 1, wb = ins >> 21 & 1;

    for (i = 0; i < 16; i++) {
        if (ins >> i & 1) {
            listing[count++] = (int)i;
            if (i == rn) has_rn = 1;
            if (i == 15) has_pc = 1;
        }
    }
    if (ins & 0x400000) {
        if (!(load && has_pc)) arm_trap(s, RC_ARM7_ERR);
        restore = 1;
    }
    base = r[rn];
    low = up ? base : base - 4 * (uint32_t)count;
    if (pre == up) low += 4;
    fin = up ? base + 4 * (uint32_t)count : base - 4 * (uint32_t)count;
    address = low;
    next_pc = (pc + 4) & M32;
    for (k = 0; k < count; k++) {
        uint32_t index = (uint32_t)listing[k];
        if (load) {
            uint32_t value = arm_read(s, address, 4);
            if (index == 15) next_pc = value & 0xfffffffcu;
            else r[index] = value;
        } else {
            arm_write(s, address, 4, index == 15 ? (pc + 12) & M32 : r[index]);
        }
        address += 4;
    }
    if (wb && !(load && has_rn)) r[rn] = fin & M32;
    if (restore) restore_cpsr(s);
    return next_pc;
}

static uint32_t step(rc_arm7 *s, uint32_t pc) {
    uint32_t *r = s->r, ins, cond, kind;

    s->steps++;
    if ((uint64_t)pc + 4 > RC_ARM7_RAM_SIZE) arm_trap(s, RC_ARM7_ERR);
    ins = ld32(s->ram + pc);
    cond = ins >> 28;
    if (cond == 15 || !cond_ok(s, cond)) return (pc + 4) & M32;
    kind = ins >> 25 & 7;

    if (kind == 0 && (ins & 0x90) == 0x90) {
        if ((ins & 0x60) == 0) {
            if ((ins & 0x0fc000f0) == 0x90) {                    /* MUL, MLA */
                uint32_t rd = ins >> 16 & 15, rn = ins >> 12 & 15, rs = ins >> 8 & 15, rm = ins & 15;
                uint32_t value = r[rm] * r[rs] + ((ins & 0x200000) ? r[rn] : 0);
                r[rd] = value;
                if (ins & 0x100000) { s->n = value >> 31; s->z = value == 0; }
                return (pc + 4) & M32;
            }
            if ((ins & 0x0f8000f0) == 0x00800090) {              /* UMULL, UMLAL, SMULL, SMLAL */
                uint32_t rdhi = ins >> 16 & 15, rdlo = ins >> 12 & 15, rs = ins >> 8 & 15, rm = ins & 15;
                uint64_t value;
                if (ins & 0x400000)
                    value = (uint64_t)((int64_t)(int32_t)r[rm] * (int64_t)(int32_t)r[rs]);
                else
                    value = (uint64_t)r[rm] * r[rs];
                if (ins & 0x200000) value += (uint64_t)r[rdhi] << 32 | r[rdlo];
                r[rdlo] = (uint32_t)value;
                r[rdhi] = (uint32_t)(value >> 32);
                if (ins & 0x100000) { s->n = (uint32_t)(value >> 63); s->z = value == 0; }
                return (pc + 4) & M32;
            }
            if ((ins & 0x0fb00ff0) == 0x01000090) {              /* SWP, SWPB */
                uint32_t rn = ins >> 16 & 15, rd = ins >> 12 & 15, rm = ins & 15;
                uint32_t size = (ins & 0x400000) ? 1 : 4;
                uint32_t old = arm_read(s, r[rn], size);
                arm_write(s, r[rn], size, r[rm]);
                r[rd] = old;
                return (pc + 4) & M32;
            }
            arm_trap(s, RC_ARM7_ERR);
        }
        return halfword_op(s, ins, pc);
    }
    if (kind == 0 || kind == 1) {
        if ((ins >> 23 & 3) == 2 && !(ins >> 20 & 1)) {          /* MRS, MSR */
            if ((ins & 0x0fbf0fff) == 0x010f0000) {
                r[ins >> 12 & 15] = cpsr_word(s);
                return (pc + 4) & M32;
            }
            if ((ins & 0x0db0f000) == 0x0120f000 && !(ins & 0x400000)) {
                uint32_t value;
                if (ins & 0x02000000) {
                    uint32_t rot = (ins >> 8 & 15) * 2, imm = ins & 255;
                    value = rot ? ((imm >> rot) | (imm << (32 - rot))) : imm;
                } else {
                    value = r[ins & 15];
                }
                if (ins & 0x80000) {
                    s->n = value >> 31 & 1;
                    s->z = value >> 30 & 1;
                    s->c = value >> 29 & 1;
                    s->v = value >> 28 & 1;
                }
                if (ins & 0x10000) {
                    uint32_t mode = value & 0x1f;
                    if (mode != 0x11 && mode != 0x12 && mode != 0x13) arm_trap(s, RC_ARM7_ERR);
                    set_mode(s, mode);
                    s->cpsr_low = value & 0xff;
                }
                return (pc + 4) & M32;
            }
            arm_trap(s, RC_ARM7_ERR);
        }
        return data_op(s, ins, pc);
    }
    if (kind == 2 || kind == 3) {
        if (kind == 3 && (ins & 0x10)) arm_trap(s, RC_ARM7_ERR);
        return single_op(s, ins, pc);
    }
    if (kind == 4) return block_op(s, ins, pc);
    if (kind == 5) {                                             /* B, BL */
        int32_t offset = (int32_t)((ins & 0xffffff) ^ 0x800000u) - 0x800000;
        if (ins & 0x1000000) r[14] = (pc + 4) & M32;
        return (pc + 8 + (uint32_t)(offset * 4)) & M32;
    }
    arm_trap(s, RC_ARM7_ERR);
    return 0;
}

void rc_arm7_init(rc_arm7 *s, uint8_t *ram, uint8_t *regs) {
    memset(s, 0, sizeof *s);
    s->ram = ram;
    s->regs = regs;
    s->cpsr_low = 0x13;
}

int rc_arm7_step(rc_arm7 *s, uint32_t *pc) {
    if (setjmp(s->trap)) return s->status;
    s->status = RC_ARM7_OK;
    *pc = step(s, *pc);
    return RC_ARM7_OK;
}

int rc_arm7_run(rc_arm7 *s, uint32_t pc, uint32_t stop, uint64_t limit) {
    uint64_t i;
    if (setjmp(s->trap)) return s->status;
    s->status = RC_ARM7_OK;
    for (i = 0; i < limit; i++) {
        if (pc == stop) {
            s->r[15] = pc;
            return RC_ARM7_OK;
        }
        pc = step(s, pc);
    }
    s->status = RC_ARM7_LIMIT;
    return RC_ARM7_LIMIT;
}
