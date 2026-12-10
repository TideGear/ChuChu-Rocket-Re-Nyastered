#!/usr/bin/env python3
"""Small ARM (A32, ARMv4) disassembler for the sound driver MANATEE.DRV (no capstone needed).
usage: armd.py <image file> <start hex> <end hex> [base hex]   (literal-pool loads are annotated with their value)"""
import struct, sys

CC = ['eq', 'ne', 'cs', 'cc', 'mi', 'pl', 'vs', 'vc', 'hi', 'ls', 'ge', 'lt', 'gt', 'le', '', 'nv']
DP = ['and', 'eor', 'sub', 'rsb', 'add', 'adc', 'sbc', 'rsc', 'tst', 'teq', 'cmp', 'cmn', 'orr', 'mov', 'bic', 'mvn']
SH = ['lsl', 'lsr', 'asr', 'ror']
R = lambda n: ['r0', 'r1', 'r2', 'r3', 'r4', 'r5', 'r6', 'r7', 'r8', 'r9', 'r10', 'r11', 'r12', 'sp', 'lr', 'pc'][n]


def op2(i):
    if i >> 25 & 1:
        rot = (i >> 8 & 15) * 2; v = (i & 255) >> rot | (i & 255) << (32 - rot) & 0xffffffff if rot else i & 255
        return '#0x%x' % (v & 0xffffffff)
    rm = R(i & 15); t = i >> 5 & 3
    if i & 0x10: return '%s, %s %s' % (rm, SH[t], R(i >> 8 & 15))
    a = i >> 7 & 31
    if a == 0 and t == 0: return rm
    if a == 0 and t == 3: return '%s, rrx' % rm
    return '%s, %s #%d' % (rm, SH[t], a or 32)


def dis(i, pc, lit=None):
    c = CC[i >> 28]
    k = i >> 25 & 7
    if i >> 28 == 15: return '.word 0x%08x' % i
    if k == 0 and i & 0xf0 == 0x90:
        if i & 0x0fc00000 == 0: return 'mul%s%s %s, %s, %s' % (c, 's' if i >> 20 & 1 else '', R(i >> 16 & 15), R(i & 15), R(i >> 8 & 15)) if not i >> 21 & 1 else 'mla%s %s, %s, %s, %s' % (c, R(i >> 16 & 15), R(i & 15), R(i >> 8 & 15), R(i >> 12 & 15))
        if i & 0x0f800000 == 0x00800000: return '%s%s %s, %s, %s, %s' % (['umull', 'umlal', 'smull', 'smlal'][i >> 21 & 3], c, R(i >> 12 & 15), R(i >> 16 & 15), R(i & 15), R(i >> 8 & 15))
        if i & 0x0fb00ff0 == 0x01000090: return 'swp%s%s %s, %s, [%s]' % (c, 'b' if i >> 22 & 1 else '', R(i >> 12 & 15), R(i & 15), R(i >> 16 & 15))
    if k == 0 and i & 0x90 == 0x90:
        op = 'ldr' if i >> 20 & 1 else 'str'; sfx = ['', 'h', 'sb', 'sh'][i >> 5 & 3]
        off = '#%d' % ((i >> 4 & 0xf0 | i & 15) * (1 if i >> 23 & 1 else -1)) if i >> 22 & 1 else ('' if i >> 23 & 1 else '-') + R(i & 15)
        return '%s%s%s %s, [%s%s%s]%s' % (op, c, sfx, R(i >> 12 & 15), R(i >> 16 & 15), ', ' + off if i >> 24 & 1 else '', '', '!' if i >> 21 & 1 and i >> 24 & 1 else '') if i >> 24 & 1 else '%s%s%s %s, [%s], %s' % (op, c, sfx, R(i >> 12 & 15), R(i >> 16 & 15), off)
    if k in (0, 1):
        if i & 0x0fbf0fff == 0x010f0000: return 'mrs%s %s, %s' % (c, R(i >> 12 & 15), 'spsr' if i >> 22 & 1 else 'cpsr')
        if i & 0x0db0f000 == 0x0120f000: return 'msr%s %s_%s%s, %s' % (c, 'spsr' if i >> 22 & 1 else 'cpsr', 'c' if i >> 16 & 1 else '', 'f' if i >> 19 & 1 else '', op2(i))
        o = i >> 21 & 15; s = i >> 20 & 1
        if o in (8, 9, 10, 11): return '%s%s %s, %s' % (DP[o], c, R(i >> 16 & 15), op2(i))
        if o in (13, 15): return '%s%s%s %s, %s' % (DP[o], c, 's' if s else '', R(i >> 12 & 15), op2(i))
        return '%s%s%s %s, %s, %s' % (DP[o], c, 's' if s else '', R(i >> 12 & 15), R(i >> 16 & 15), op2(i))
    if k in (2, 3):
        op = 'ldr' if i >> 20 & 1 else 'str'; b = 'b' if i >> 22 & 1 else ''; u = 1 if i >> 23 & 1 else -1
        off = ('#%d' % (u * (i & 0xfff))) if k == 2 else ('' if u > 0 else '-') + op2(i & ~0x02000000 | 0)
        rn = i >> 16 & 15; note = ''
        if k == 2 and rn == 15 and lit is not None and i >> 24 & 1:
            a = pc + 8 + u * (i & 0xfff); v = lit(a)
            note = '   ; [0x%x] = %s' % (a, '0x%08x' % v if v is not None else '?')
        if i >> 24 & 1: return '%s%s%s %s, [%s, %s]%s%s' % (op, c, b, R(i >> 12 & 15), R(rn), off, '!' if i >> 21 & 1 else '', note)
        return '%s%s%s %s, [%s], %s' % (op, c, b, R(i >> 12 & 15), R(rn), off)
    if k == 4:
        regs = ','.join(R(x) for x in range(16) if i >> x & 1)
        mode = ['da', 'ia', 'db', 'ib'][(i >> 23 & 1) * 1 + (i >> 24 & 1) * 2] if False else {(0, 0): 'da', (1, 0): 'ia', (0, 1): 'db', (1, 1): 'ib'}[(i >> 23 & 1, i >> 24 & 1)]
        return '%s%s%s %s%s, {%s}%s' % ('ldm' if i >> 20 & 1 else 'stm', c, mode, R(i >> 16 & 15), '!' if i >> 21 & 1 else '', regs, '^' if i >> 22 & 1 else '')
    if k == 5:
        off = ((i & 0xffffff) ^ 0x800000) - 0x800000
        return '%s%s 0x%x' % ('bl' if i >> 24 & 1 else 'b', c, (pc + 8 + off * 4) & 0xffffffff)
    if k == 7 and i >> 24 & 1: return 'swi%s 0x%x' % (c, i & 0xffffff)
    return '.word 0x%08x' % i


def main(a):
    d = open(a[0], 'rb').read(); lo, hi = int(a[1], 16), int(a[2], 16); base = int(a[3], 16) if len(a) > 3 else 0
    lit = lambda addr: struct.unpack_from('<I', d, addr - base)[0] if 0 <= addr - base <= len(d) - 4 else None
    for pc in range(lo, hi, 4):
        i = struct.unpack_from('<I', d, pc - base)[0]
        print('%06x: %08x  %s' % (pc, i, dis(i, pc, lit)))


if __name__ == '__main__':
    main(sys.argv[1:])
