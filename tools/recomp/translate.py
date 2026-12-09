"""Recomp step S2: translate the user's own 1ST_READ.BIN from SH-4 to C (docs/recomp.md).

usage: translate.py [--bin <1ST_READ.BIN>] [--out local/recomp/gen] [--only 0x8c0145a0,...] [--chunk 150]
Runs discover.py's walk, then writes one C function per original function (f_8cXXXXXX), a dispatch table and a header
into --out (local only; never commit the output). --only limits output to the call-graph closure of the given entries.
Semantics follow tools/oracle/sh4.py, the differential-test reference; instructions sh4.py does not run become rc_bad()."""
import os, sys
HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, HERE)
import sh4ops as S
from discover import Discover, BASE, extra_seeds

SIZE = {'b': 1, 'w': 2, 'l': 4}
RD = {1: 'rd8', 2: 'rd16', 4: 'rd32'}
WR = {1: 'wr8', 2: 'wr16', 4: 'wr32'}
SX = {1: 'S8', 2: 'S16', 4: ''}


def h(a): return '0x%08xu' % (a & 0xffffffff)


SETJMP = 0x8c07508c   # guest setjmp (saves the full context into the buffer in r4); its pair at 0x8c075018 is the longjmp

IDLE = {int(l.split('#')[0].split()[0], 16) for l in open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'idle.txt')) if l.split('#')[0].split()}
VOLATILE = {int(w, 16) for l in open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'volatile.txt')) for w in l.split('#')[0].split()}

class Gen:
    def __init__(self, d, fn):
        self.d = d; self.fn = fn; self.insns = d.fn_insns[fn]
        self.labels = {fn}; self.out = []
        self.sj_sites = 0                       # setjmp call sites (indirect jsr in a function that loads the setjmp address): each gets a host jmp_buf
        self.uses_sj = any(self.loads_word(pc, SETJMP) for pc in self.insns)

    def loads_word(self, pc, value):
        o = S.decode(self.d.h(pc)); dd = S.pc_data(pc, o) if o else None
        return bool(dd and dd[1] == 4 and o.mnem == 'mov.l' and self.d.inside(dd[0]) and self.d.w(dd[0]) == value)

    def target(self, t, pc, tail_ok=True):
        """C for a transfer to t: goto inside this function, else a tail call."""
        if t in self.insns: self.labels.add(t); return 'goto L_%08x;' % t
        if t in self.d.funcs: return 'rc_tail_addr(c, %s, ret); return;' % h(t)
        return 'rc_bad(c, %s, "branch outside known code", %s); return;' % (h(pc), h(t))

    def op(self, pc, o):
        """C statements for a non-branch instruction."""
        m, f, n, mm, imm = o.mnem, o.fmt, o.n, o.m, o.imm
        sz = SIZE.get(m[-1]) if m.startswith('mov.') else None
        if m == 'mov' and f == '#imm,Rn': return 'R(%d) = S8(%d);' % (n, imm)
        if m == 'mov' and f == 'Rm,Rn': return 'R(%d) = R(%d);' % (n, mm)
        if m in ('mov.l', 'mov.w') and f == '@(disp,PC),Rn':
            a, size = S.pc_data(pc, o)
            if size == 4 and a in VOLATILE: return 'R(%d) = rd32(c, %s);' % (n, h(a))
            v = self.d.w(a) if size == 4 else S.sext(self.d.h(a), 16) & 0xffffffff
            return 'R(%d) = %s;' % (n, h(v))
        if m == 'mova': return 'R(0) = %s;' % h(S.pc_data(pc, o)[0])
        if sz:
            rd = lambda addr: '%s(%s(c, %s))' % (SX[sz], RD[sz], addr) if SX[sz] else '%s(c, %s)' % (RD[sz], addr)
            wr = lambda addr, v: '%s(c, %s, %s);' % (WR[sz], addr, v)
            if f == 'Rm,@Rn': return wr('R(%d)' % n, 'R(%d)' % mm)
            if f == 'Rm,@-Rn': return 'R(%d) -= %d; %s' % (n, sz, wr('R(%d)' % n, 'R(%d)' % mm))
            if f == 'Rm,@(R0,Rn)': return wr('R(0) + R(%d)' % n, 'R(%d)' % mm)
            if f == 'Rm,@(disp,Rn)': return wr('R(%d) + %d' % (n, imm * 4), 'R(%d)' % mm)
            if f == 'R0,@(disp,Rm)': return wr('R(%d) + %d' % (mm, imm * sz), 'R(0)')
            if f == 'R0,@(disp,GBR)': return wr('c->gbr + %d' % (imm * sz), 'R(0)')
            if f == '@Rm,Rn': return 'R(%d) = %s;' % (n, rd('R(%d)' % mm))
            if f == '@Rm+,Rn':
                inc = '' if n == mm else ' R(%d) += %d;' % (mm, sz)
                return '{ uint32_t v = %s;%s R(%d) = v; }' % (rd('R(%d)' % mm), inc, n)
            if f == '@(R0,Rm),Rn': return 'R(%d) = %s;' % (n, rd('R(0) + R(%d)' % mm))
            if f == '@(disp,Rm),Rn': return 'R(%d) = %s;' % (n, rd('R(%d) + %d' % (mm, imm * 4)))
            if f == '@(disp,Rm),R0': return 'R(0) = %s;' % rd('R(%d) + %d' % (mm, imm * sz))
            if f == '@(disp,GBR),R0': return 'R(0) = %s;' % rd('c->gbr + %d' % (imm * sz))
        if m == 'movca.l': return 'wr32(c, R(%d), R(0));' % n
        if m == 'movt': return 'R(%d) = T;' % n
        if m == 'swap.b': return 'R(%d) = (R(%d) & 0xffff0000u) | ((R(%d) & 0xffu) << 8) | ((R(%d) >> 8) & 0xffu);' % (n, mm, mm, mm)
        if m == 'swap.w': return 'R(%d) = (R(%d) << 16) | (R(%d) >> 16);' % (n, mm, mm)
        if m == 'xtrct': return 'R(%d) = (R(%d) << 16) | (R(%d) >> 16);' % (n, mm, n)
        if m == 'not': return 'R(%d) = ~R(%d);' % (n, mm)
        if m == 'neg': return 'R(%d) = 0u - R(%d);' % (n, mm)
        if m == 'negc': return '{ uint32_t t0 = 0u - R(%d), res = t0 - T; SETT(0u < t0 || t0 < res); R(%d) = res; }' % (mm, n)
        if m == 'extu.b': return 'R(%d) = R(%d) & 0xffu;' % (n, mm)
        if m == 'extu.w': return 'R(%d) = R(%d) & 0xffffu;' % (n, mm)
        if m == 'exts.b': return 'R(%d) = S8(R(%d));' % (n, mm)
        if m == 'exts.w': return 'R(%d) = S16(R(%d));' % (n, mm)
        if m == 'add' and f == '#imm,Rn': return 'R(%d) += S8(%d);' % (n, imm)
        if m == 'add': return 'R(%d) += R(%d);' % (n, mm)
        if m == 'addc': return '{ uint64_t v = (uint64_t)R(%d) + R(%d) + T; SETT(v > 0xffffffffull); R(%d) = (uint32_t)v; }' % (n, mm, n)
        if m == 'addv': return '{ int64_t v = (int64_t)(int32_t)R(%d) + (int32_t)R(%d); SETT(v > 0x7fffffffll || v < -0x80000000ll); R(%d) = (uint32_t)v; }' % (n, mm, n)
        if m == 'sub': return 'R(%d) -= R(%d);' % (n, mm)
        if m == 'subc': return '{ int64_t v = (int64_t)R(%d) - R(%d) - T; SETT(v < 0); R(%d) = (uint32_t)v; }' % (n, mm, n)
        if m == 'subv': return '{ int64_t v = (int64_t)(int32_t)R(%d) - (int32_t)R(%d); SETT(v > 0x7fffffffll || v < -0x80000000ll); R(%d) = (uint32_t)v; }' % (n, mm, n)
        if m in ('and', 'or', 'xor'):
            sym = {'and': '&', 'or': '|', 'xor': '^'}[m]
            return ('R(0) %s= %du;' % (sym, imm)) if f == '#imm,R0' else 'R(%d) %s= R(%d);' % (n, sym, mm)
        if m == 'tst': return 'SETT((R(0) & %du) == 0);' % imm if f == '#imm,R0' else 'SETT((R(%d) & R(%d)) == 0);' % (n, mm)
        if m in ('tst.b', 'and.b', 'xor.b', 'or.b'):
            a = 'c->gbr + R(0)'
            if m == 'tst.b': return 'SETT((rd8(c, %s) & %du) == 0);' % (a, imm)
            sym = {'and.b': '&', 'xor.b': '^', 'or.b': '|'}[m]
            return 'wr8(c, %s, rd8(c, %s) %s %du);' % (a, a, sym, imm)
        if m == 'cmp/eq': return 'SETT((int32_t)R(0) == (int8_t)%d);' % imm if f == '#imm,R0' else 'SETT(R(%d) == R(%d));' % (n, mm)
        if m == 'cmp/hs': return 'SETT(R(%d) >= R(%d));' % (n, mm)
        if m == 'cmp/hi': return 'SETT(R(%d) > R(%d));' % (n, mm)
        if m == 'cmp/ge': return 'SETT((int32_t)R(%d) >= (int32_t)R(%d));' % (n, mm)
        if m == 'cmp/gt': return 'SETT((int32_t)R(%d) > (int32_t)R(%d));' % (n, mm)
        if m == 'cmp/pz': return 'SETT((int32_t)R(%d) >= 0);' % n
        if m == 'cmp/pl': return 'SETT((int32_t)R(%d) > 0);' % n
        if m == 'cmp/str': return '{ uint32_t a = R(%d) ^ R(%d); SETT(!(a & 0xffu) || !(a & 0xff00u) || !(a & 0xff0000u) || !(a & 0xff000000u)); }' % (n, mm)
        if m == 'div0s': return 'c->sr = (c->sr & ~0x300u) | ((R(%d) >> 31) << 8) | ((R(%d) >> 31) << 9); SETT(((R(%d) >> 31) ^ (R(%d) >> 31)) & 1);' % (n, mm, n, mm)
        if m == 'div0u': return 'c->sr &= ~0x301u;'
        if m == 'div1': return 'DIV1(c, %d, %d);' % (n, mm)
        if m == 'dmulu.l': return '{ uint64_t v = (uint64_t)R(%d) * R(%d); c->macl = (uint32_t)v; c->mach = (uint32_t)(v >> 32); }' % (n, mm)
        if m == 'dmuls.l': return '{ int64_t v = (int64_t)(int32_t)R(%d) * (int32_t)R(%d); c->macl = (uint32_t)v; c->mach = (uint32_t)((uint64_t)v >> 32); }' % (n, mm)
        if m == 'mul.l': return 'c->macl = R(%d) * R(%d);' % (n, mm)
        if m == 'mulu.w': return 'c->macl = (R(%d) & 0xffffu) * (R(%d) & 0xffffu);' % (n, mm)
        if m == 'muls.w': return 'c->macl = (uint32_t)((int32_t)(int16_t)R(%d) * (int32_t)(int16_t)R(%d));' % (n, mm)
        if m == 'clrmac': return 'c->mach = c->macl = 0;'
        if m == 'clrt': return 'SETT(0);'
        if m == 'sett': return 'SETT(1);'
        if m == 'clrs': return 'c->sr &= ~2u;'
        if m == 'sets': return 'c->sr |= 2u;'
        if m == 'nop' or m in ('ocbi', 'ocbp', 'ocbwb'): return ';'
        if m == 'pref': return 'rc_pref(c, R(%d));' % n
        if m == 'dt': return 'R(%d) -= 1; SETT(R(%d) == 0);' % (n, n)
        sh = {'shll': 'SETT(R(N) >> 31); R(N) <<= 1;', 'shal': 'SETT(R(N) >> 31); R(N) <<= 1;', 'shlr': 'SETT(R(N) & 1); R(N) >>= 1;',
              'shar': 'SETT(R(N) & 1); R(N) = (uint32_t)((int32_t)R(N) >> 1);', 'rotl': 'SETT(R(N) >> 31); R(N) = (R(N) << 1) | (R(N) >> 31);',
              'rotr': 'SETT(R(N) & 1); R(N) = (R(N) >> 1) | (R(N) << 31);',
              'rotcl': '{ uint32_t t0 = T; SETT(R(N) >> 31); R(N) = (R(N) << 1) | t0; }', 'rotcr': '{ uint32_t t0 = T; SETT(R(N) & 1); R(N) = (R(N) >> 1) | (t0 << 31); }',
              'shll2': 'R(N) <<= 2;', 'shll8': 'R(N) <<= 8;', 'shll16': 'R(N) <<= 16;', 'shlr2': 'R(N) >>= 2;', 'shlr8': 'R(N) >>= 8;', 'shlr16': 'R(N) >>= 16;'}
        if m in sh: return sh[m].replace('R(N)', 'R(%d)' % n)
        if m == 'shad': return '{ uint32_t s = R(%d); int32_t v = (int32_t)R(%d); if (!(s & 0x80000000u)) R(%d) = (uint32_t)v << (s & 31); else { s = (0u - s) & 31; R(%d) = s ? (uint32_t)(v >> s) : (v < 0 ? 0xffffffffu : 0); } }' % (mm, n, n, n)
        if m == 'shld': return '{ uint32_t s = R(%d), v = R(%d); if (!(s & 0x80000000u)) R(%d) = v << (s & 31); else { s = (0u - s) & 31; R(%d) = s ? v >> s : 0; } }' % (mm, n, n, n)
        if m == 'tas.b': return '{ uint32_t v = rd8(c, R(%d)); SETT(v == 0); wr8(c, R(%d), v | 0x80u); }' % (n, n)
        regs = {'MACH': 'c->mach', 'MACL': 'c->macl', 'PR': 'c->pr', 'FPUL': 'c->fpul', 'FPSCR': 'c->fpscr', 'GBR': 'c->gbr', 'SR': 'c->sr', 'VBR': 'c->vbr',
                'SSR': 'c->ssr', 'SPC': 'c->spc', 'SGR': 'c->sgr', 'DBR': 'c->dbr'}
        def ld(reg, val):      # store into a control register; SR and FPSCR have side effects (register bank, FPU modes)
            if reg == 'SR': return 'rc_set_sr(c, %s);' % val
            if reg == 'FPSCR': return 'rc_set_fpscr(c, %s);' % val
            if reg.endswith('_BANK'): return 'c->rbank[%d] = %s;' % (int(reg[1:-5]), val)
            return '%s = %s;' % (regs[reg], val)
        def st(reg):
            return 'c->rbank[%d]' % int(reg[1:-5]) if reg.endswith('_BANK') else regs[reg]
        fb = f.replace('Rm_BANK', 'R%d_BANK' % (mm or 0)).replace('Rn_BANK', 'R%d_BANK' % (n or 0))
        src, dst = fb.split(',')[0], fb.split(',')[-1]
        known = lambda x: x in regs or x.endswith('_BANK')
        if m in ('sts', 'stc') and known(src): return 'R(%d) = %s;' % (n, st(src))
        if m in ('lds', 'ldc') and known(dst): return ld(dst, 'R(%d)' % mm)
        if m in ('sts.l', 'stc.l') and known(src): return 'R(%d) -= 4; wr32(c, R(%d), %s);' % (n, n, st(src))
        if m in ('lds.l', 'ldc.l') and known(dst): return '{ uint32_t v = rd32(c, R(%d)); R(%d) += 4; %s }' % (mm, mm, ld(dst, 'v'))
        if m.startswith('f'): return self.fpu(pc, o)
        return 'rc_bad(c, %s, "unsupported instruction %s", 0); return;' % (h(pc), m)

    def fpu(self, pc, o):
        m, f, n, mm = o.mnem, o.fmt, o.n, o.m
        if m in ('fmov', 'fmov.s'):
            single = {'FRm,FRn': 'FRB(c)[%d] = FRB(c)[%d];' % (n, mm),
                      '@Rm,FRn': 'FRB(c)[%d] = rd32(c, R(%d));' % (n, mm),
                      '@Rm+,FRn': 'FRB(c)[%d] = rd32(c, R(%d)); R(%d) += 4;' % (n, mm, mm),
                      'FRm,@Rn': 'wr32(c, R(%d), FRB(c)[%d]);' % (n, mm),
                      'FRm,@-Rn': 'R(%d) -= 4; wr32(c, R(%d), FRB(c)[%d]);' % (n, n, mm),
                      '@(R0,Rm),FRn': 'FRB(c)[%d] = rd32(c, R(0) + R(%d));' % (n, mm),
                      'FRm,@(R0,Rn)': 'wr32(c, R(0) + R(%d), FRB(c)[%d]);' % (n, mm)}[f]
            pn, pm = '{ uint32_t* d = PAIRB(c, %d); ' % n, '{ uint32_t* s = PAIRB(c, %d); ' % mm
            en, em = n & ~1, mm & ~1
            pair = {'FRm,FRn': pn + pm + 'uint32_t hi = s[%d], lo = s[%d]; d[%d] = hi; d[%d] = lo; } }' % (em, em + 1, en, en + 1),
                    '@Rm,FRn': pn + 'd[%d] = rd32(c, R(%d)); d[%d] = rd32(c, R(%d) + 4); }' % (en, mm, en + 1, mm),
                    '@Rm+,FRn': pn + 'd[%d] = rd32(c, R(%d)); d[%d] = rd32(c, R(%d) + 4); R(%d) += 8; }' % (en, mm, en + 1, mm, mm),
                    'FRm,@Rn': pm + 'wr32(c, R(%d), s[%d]); wr32(c, R(%d) + 4, s[%d]); }' % (n, em, n, em + 1),
                    'FRm,@-Rn': pm + 'R(%d) -= 8; wr32(c, R(%d), s[%d]); wr32(c, R(%d) + 4, s[%d]); }' % (n, n, em, n, em + 1),
                    '@(R0,Rm),FRn': pn + 'uint32_t a = R(0) + R(%d); d[%d] = rd32(c, a); d[%d] = rd32(c, a + 4); }' % (mm, en, en + 1),
                    'FRm,@(R0,Rn)': pm + 'uint32_t a = R(0) + R(%d); wr32(c, a, s[%d]); wr32(c, a + 4, s[%d]); }' % (n, em, em + 1)}[f]
            return 'if (SZ) %s else { %s }' % (pair, single)
        bad = 'rc_bad(c, %s, "FPU instruction undefined in this precision mode", c->fpscr); return;' % h(pc)
        if m in ('fadd', 'fsub', 'fmul', 'fdiv', 'fcmp/eq', 'fcmp/gt'):
            sym = {'fadd': '+', 'fsub': '-', 'fmul': '*', 'fdiv': '/'}.get(m)
            if sym:
                single = 'FSET(c, %d, FGET(c, %d) %s FGET(c, %d));' % (n, n, sym, mm)
                dbl = 'DSET(c, %d, DGET(c, %d) %s DGET(c, %d));' % (n, n, sym, mm)
            else:
                cmp = '==' if m == 'fcmp/eq' else '>'
                single = 'SETT(FGET(c, %d) %s FGET(c, %d));' % (n, cmp, mm)
                dbl = 'SETT(DGET(c, %d) %s DGET(c, %d));' % (n, cmp, mm)
            return 'if (PR_) { %s } else { %s }' % (dbl, single)
        if m == 'fmac': return 'if (PR_) { %s } else { float p = FGET(c, 0) * FGET(c, %d); FSET(c, %d, p + FGET(c, %d)); }' % (bad, mm, n, n)
        if m == 'fsts': return 'FRB(c)[%d] = c->fpul;' % n
        if m == 'flds': return 'c->fpul = FRB(c)[%d];' % mm
        if m == 'float': return 'if (PR_) DSET(c, %d, (double)(int32_t)c->fpul); else FSET(c, %d, (float)(int32_t)c->fpul);' % (n, n)
        if m == 'ftrc': return 'c->fpul = PR_ ? FTRC(DGET(c, %d)) : FTRC((double)FGET(c, %d));' % (mm, mm)
        if m == 'fneg': return 'FRB(c)[%d] ^= 0x80000000u;' % (n if True else n)   # PR=1 flips the high word FR[n&~1]; n is even then
        if m == 'fabs': return 'FRB(c)[%d] &= 0x7fffffffu;' % n
        if m == 'fsqrt': return 'if (PR_) { double v = DGET(c, %d); DSET(c, %d, v >= 0 ? sqrt(v) : NAN); } else FSET(c, %d, sqrtf(FGET(c, %d)));' % (n, n, n, n)
        if m == 'fsrra': return 'if (PR_) { %s } else FSET(c, %d, 1.0f / sqrtf(FGET(c, %d)));' % (bad, n, n)
        if m == 'fldi0': return 'if (PR_) { %s } else FRB(c)[%d] = 0;' % (bad, n)
        if m == 'fldi1': return 'if (PR_) { %s } else FRB(c)[%d] = 0x3f800000u;' % (bad, n)
        if m == 'fcnvsd': return 'if (!PR_) { %s } else DSET(c, %d, (double)u2f(c->fpul));' % (bad, n)
        if m == 'fcnvds': return 'if (!PR_) { %s } else c->fpul = f2u((float)DGET(c, %d));' % (bad, mm)
        if m == 'fschg': return 'c->fpscr ^= 0x100000u;'
        if m == 'frchg': return 'c->fpscr ^= 0x200000u;'
        if m == 'fsca':
            k = n * 2
            return '{ double a = (double)(c->fpul & 0xffffu) * (2.0 * 3.14159265358979323846 / 65536.0); FSET(c, %d, (float)sin(a)); FSET(c, %d, (float)cos(a)); }' % (k, k + 1)
        if m == 'ftrv':
            k = n * 4
            return ('{ double v[4]; float r4[4]; int i, j; for (j = 0; j < 4; ++j) v[j] = FGET(c, %d + j); '
                    'for (i = 0; i < 4; ++i) { double s = 0; for (j = 0; j < 4; ++j) s += (double)u2f(XFB(c)[i + 4 * j]) * v[j]; r4[i] = (float)s; } '
                    'for (i = 0; i < 4; ++i) FSET(c, %d + i, r4[i]); }') % (k, k)
        if m == 'fipr':
            vn, vm = n * 4, mm * 4
            return '{ double s = 0; int i; for (i = 0; i < 4; ++i) s += (double)FGET(c, %d + i) * (double)FGET(c, %d + i); FSET(c, %d, (float)s); }' % (vn, vm, vn + 3)
        return 'rc_bad(c, %s, "unsupported FPU instruction %s", 0); return;' % (h(pc), m)

    def jump_targets(self):
        """Addresses inside this function that a branch, switch or alias jump reaches directly."""
        tg = {self.fn}
        for pc in self.insns:
            o = S.decode(self.d.h(pc))
            t = S.branch_target(pc, o) if o and o.mnem != 'bsr' else None
            if t is not None: tg.add(t)
        for pc in self.insns:
            tg.update(self.d.switch_targets.get(pc, ()))
            if pc in self.d.alias: tg.add(self.d.alias[pc])
        return tg & set(self.insns)

    def emit(self):
        fn = self.fn
        slots = self.slot_targets(); reach = self.jump_targets()
        lines = []
        for pc in sorted(self.insns):
            o = S.decode(self.d.h(pc))
            if pc in slots:
                if pc not in reach: continue      # executed inside its branch
                # a delay slot that is also a branch target: run it alone, then fall through
                lines.append(('L', pc))
                lines.append(('C', '/* %08x %s (slot, also a target) */ %s' % (pc, S.text(pc, o), self.op(pc, o))))
                lines.append(('C', self.next(pc + 2, pc)))
                continue
            lines.append(('L', pc))
            lines.append(('C', '/* %08x %s */' % (pc, S.text(pc, o))))
            lines.extend(('C', x) for x in self.branch(pc, o) if x)
        body_has_sj = self.sj_sites
        out = ['void f_%08x(RcCtx* c) {' % fn, '    const uint32_t ret = rc_expect; (void)ret;']
        if body_has_sj: out.append('    jmp_buf rc_jb[%d];' % body_has_sj)
        if fn != min(self.insns): self.labels.add(fn); out.append('    goto L_%08x;' % fn)   # entry is not the lowest address
        for kind, x in lines:
            if kind == 'L':
                if x in self.labels: out.append('L_%08x: RC_TICK(c, %s);%s' % (x, h(x), (' RC_IDLE(c, %s);' % h(x)) if x in IDLE else ''))
            else: out.append('    ' + x)
        out.append('    rc_bad(c, %s, "fell off the end of the function", 0);' % h(fn))
        out.append('}')
        return out

    def next(self, a, pc):
        """Continue sequentially at a (fallthrough)."""
        if a in self.insns: self.labels.add(a); return 'goto L_%08x;' % a
        return self.target(a, pc)

    def slot(self, pc):
        so = S.decode(self.d.h(pc + 2))
        return '/* slot %08x %s */ %s' % (pc + 2, S.text(pc + 2, so), self.op(pc + 2, so))

    def branch(self, pc, o):
        m = o.mnem
        if m in ('bt', 'bf'):
            t = S.branch_target(pc, o)
            return ['if (%sT) { %s }' % ('' if m == 'bt' else '!', self.target(t, pc)), self.next(pc + 2, pc) if (pc + 2) not in self.insns or (pc + 2) in self.labels else '']
        if m in ('bt/s', 'bf/s'):
            t = S.branch_target(pc, o)
            return ['{ const uint32_t take = %sT;' % ('' if m == 'bt/s' else '!'), '  ' + self.slot(pc),
                    '  if (take) { %s } }' % self.target(t, pc), self.next(pc + 4, pc)]
        if m == 'bra':
            return [self.slot(pc), self.target(S.branch_target(pc, o), pc)]
        if m in ('bsr', 'jsr', 'bsrf'):
            if m == 'bsr': pre = ''; call = 'rc_call_addr(c, %s);' % h(S.branch_target(pc, o))
            elif m == 'jsr' and self.uses_sj:
                k = self.sj_sites; self.sj_sites += 1
                pre = 'const uint32_t tgt = R(%d);' % o.m
                call = ('if (tgt == %s) { if (setjmp(rc_jb[%d]) == 0) { rc_sj_note(c, &rc_jb[%d]); rc_dispatch(c, tgt); } } else rc_dispatch(c, tgt);' % (h(SETJMP), k, k))
            elif m == 'jsr': pre = 'const uint32_t tgt = R(%d);' % o.m; call = 'rc_dispatch(c, tgt);'
            else: pre = 'const uint32_t tgt = %s + R(%d);' % (h(pc + 4), o.n); call = 'rc_dispatch(c, tgt);'
            return ['{ %s' % pre, '  ' + self.slot(pc), '  c->pr = %s; %s }' % (h(pc + 4), call), self.next(pc + 4, pc)]
        if m in ('jmp', 'braf'):
            reg = o.m if m == 'jmp' else o.n
            expr = 'R(%d)' % reg if m == 'jmp' else '(%s + R(%d))' % (h(pc + 4), reg)
            out = ['{ const uint32_t tgt = %s;' % expr, '  ' + self.slot(pc)]
            if pc in self.d.alias:
                out.append('  %s }' % self.target(self.d.alias[pc], pc))
            elif pc in self.d.switch_targets:
                cases = ' '.join('case %s: %s' % (h(t), self.target(t, pc)) for t in sorted(set(self.d.switch_targets[pc])))
                out.append('  switch (tgt) { %s default: rc_bad(c, %s, "switch target", tgt); return; } }' % (cases, h(pc)))
            else:
                out.append('  rc_tail_dispatch(c, tgt, ret); return; }')
            return out
        if m == 'rts': return [self.slot(pc), 'rc_check_return(c, %s, ret); return;' % h(pc)]
        if m == 'rte': return [self.slot(pc), 'rc_rte(c); return;']
        if m == 'sleep': return ['rc_sleep(c, %s);' % h(pc), self.next(pc + 2, pc)]
        if m == 'trapa': return ['rc_bad(c, %s, "trapa", %d); return;' % (h(pc), o.imm)]
        code = self.op(pc, o)
        nxt = self.next(pc + 2, pc) if (pc + 2) not in self.insns or (pc + 2) in self.slot_targets() else ''
        return [code, nxt]

    def slot_targets(self):
        if not hasattr(self, '_st'):
            self._st = set()
            for pc in self.insns:
                o = S.decode(self.d.h(pc))
                if o and o.mnem in S.DELAYED: self._st.add(pc + 2)
        return self._st


def closure(d, roots):
    seen = set(); todo = list(roots)
    while todo:
        f = todo.pop()
        if f in seen or f not in d.fn_insns: continue
        seen.add(f)
        todo.extend(d.calls.get(f, ())); todo.extend(d.tails.get(f, ()))
        g = Gen(d, f)
        for pc in d.fn_insns[f]:   # direct branch targets outside the function are tail calls
            o = S.decode(d.h(pc))
            t = S.branch_target(pc, o) if o else None
            if t is not None and t not in d.fn_insns[f] and t in d.funcs: todo.append(t)
            if (pc + 2) not in d.fn_insns[f] and (pc + 2) in d.funcs: todo.append(pc + 2)
    return seen


def main():
    a = sys.argv[1:]
    get = lambda k, dflt: a[a.index(k) + 1] if k in a else dflt
    binp = get('--bin', os.path.join(ROOT, 'local/cache/assets/dreamcast/files/1ST_READ.BIN'))
    out = get('--out', os.path.join(ROOT, 'local/recomp/gen'))
    chunk = int(get('--chunk', '150'))
    data = open(binp, 'rb').read()
    seeds = {BASE}
    for line in open(os.path.join(ROOT, 'analysis/decomp/dc_1st/1ST_READ.BIN.functions.txt')):
        p = line.split()
        if p: seeds.add(int(p[0], 16))
    base = BASE
    ipp = os.path.join(ROOT, 'local/recomp/IP.BIN')
    if '--no-ip' not in a and os.path.exists(ipp):   # IP.BIN (the disc's first 16 sectors) is code too: it sets VBR and loads 1ST_READ.BIN
        ip = open(ipp, 'rb').read(); data = ip + data; base = BASE - len(ip); seeds.add(0x8c008300)
    d = Discover(data, seeds | extra_seeds(), base); d.run(); adopted = d.adopt_pointers()
    funcs = sorted(d.fn_insns)
    if '--only' in a: funcs = sorted(closure(d, [int(x, 16) for x in get('--only', '').split(',')]))
    os.makedirs(out, exist_ok=True)
    for f in os.listdir(out):
        if f.startswith('rc_') and f.endswith(('.c', '.h')): os.remove(os.path.join(out, f))
    hdr = ['/* generated by tools/recomp/translate.py from the user\'s own 1ST_READ.BIN: local only, never commit */', '#include "rc_runtime.h"']
    hdr += ['void f_%08x(RcCtx* c);' % f for f in funcs]
    open(os.path.join(out, 'rc_funcs.h'), 'w').write('\n'.join(hdr) + '\n')
    n_lines = 0
    for i in range(0, len(funcs), chunk):
        body = ['#include "rc_funcs.h"', '#pragma GCC diagnostic ignored "-Wunused-label"']
        for f in funcs[i:i + chunk]:
            body += Gen(d, f).emit()
        n_lines += len(body)
        open(os.path.join(out, 'rc_funcs_%03d.c' % (i // chunk)), 'w').write('\n'.join(body) + '\n')
    tab = ['#include "rc_funcs.h"', 'const uint32_t rc_table_addr[] = {' + ','.join(h(f) for f in funcs) + '};',
           'const RcFn rc_table_fn[] = {' + ','.join('f_%08x' % f for f in funcs) + '};',
           'const int rc_table_count = %d;' % len(funcs)]
    open(os.path.join(out, 'rc_table.c'), 'w').write('\n'.join(tab) + '\n')
    print(f'adopted {len(adopted)} function-pointer targets; translated {len(funcs)} functions, {sum(len(d.fn_insns[f]) for f in funcs)} instructions, {n_lines} C lines into {os.path.relpath(out, ROOT)}')


if __name__ == '__main__':
    main()
