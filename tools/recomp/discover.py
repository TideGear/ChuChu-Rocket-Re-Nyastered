"""Recomp step S1: control-flow discovery over the user's own 1ST_READ.BIN (docs/recomp.md).

usage: discover.py [--bin local/cache/assets/dreamcast/files/1ST_READ.BIN] [--out local/recomp/discovery.json] [--interp]
Recursive descent from every Ghidra function entry (analysis/decomp/dc_1st/1ST_READ.BIN.functions.txt) and from the load
address. Register constants (pc-relative literal loads, mova, mov #imm, register copies) follow each path; calls clobber
r0-r7 (SH C calling convention). Resolved bsr/jsr/bsrf targets and jmp tail calls become functions; the walk repeats until
no new function appears. Prints coverage and writes the function set, unresolved indirect transfers, data words that point at
functions (callback candidates) and any decode problems. --interp also lists opcodes tools/oracle/sh4.py cannot execute.
Nothing from the binary is written outside local/."""
import json, os, struct, sys
from collections import Counter, defaultdict

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, HERE)
import sh4ops as S

BASE = 0x8c010000
CALLER_SAVED = range(8)


def writes(o):
    """Registers an instruction writes (general registers only)."""
    out = set()
    f = o.fmt
    if '@Rm+' in f: out.add(o.m)
    if '@-Rn' in f or '@Rn+' in f: out.add(o.n)
    dest = f.split(',')[-1] if f else ''
    if dest == 'Rn' and o.mnem not in ('cmp/eq', 'cmp/hs', 'cmp/ge', 'cmp/hi', 'cmp/gt', 'cmp/str', 'tst', 'div0s', 'div1') or dest == 'Rn' and o.mnem == 'div1':
        out.add(o.n)
    if f == 'Rn' and o.mnem not in ('bsrf', 'braf', 'cmp/pz', 'cmp/pl'): out.add(o.n)
    if dest == 'R0' and o.mnem not in ('cmp/eq', 'tst'): out.add(0)
    if o.mnem in ('stc',) and dest == 'Rn': out.add(o.n)
    return out


class Discover:
    def __init__(self, data, seeds, base=BASE):
        self.base = base; self.b = data; self.end = base + len(data)
        self.funcs = set(seeds); self.ghidra = set(seeds)
        self.code = {}            # addr -> op word
        self.owner = {}           # addr -> function entry that first reached it
        self.data = {}            # addr -> size (pc-relative data)
        self.calls = defaultdict(set); self.tails = defaultdict(set)
        self.unresolved = []      # (kind, addr, reg, function)
        self.problems = []        # (kind, addr, detail)
        self.lits = {}            # literal address -> value (mov.l @(disp,PC))
        self.done = set(); self.switches = []; self.alias_jumps = []
        self.fn_insns = {}; self.switch_targets = {}; self.alias = {}

    def inside(self, a): return self.base <= a < self.end
    def h(self, a): return struct.unpack_from('<H', self.b, a - self.base)[0]
    def w(self, a): return struct.unpack_from('<I', self.b, a - self.base)[0]

    def effect(self, pc, o, regs):
        d = S.pc_data(pc, o)
        if d is not None:
            a, size = d
            if size and self.inside(a): self.data[a] = max(size, self.data.get(a, 0))
            if o.mnem == 'mov.l' and self.inside(a):
                v = self.w(a); self.lits[a] = v; regs[o.n] = v; return
            if o.mnem == 'mov.w' and self.inside(a):
                regs[o.n] = S.sext(self.h(a), 16) & 0xffffffff; return
            if o.mnem == 'mova': regs[0] = a; return
        if o.mnem == 'mov' and o.fmt == '#imm,Rn': regs[o.n] = S.sext(o.imm, 8) & 0xffffffff; return
        if o.mnem == 'mov' and o.fmt == 'Rm,Rn':
            if o.m in regs: regs[o.n] = regs[o.m]
            else: regs.pop(o.n, None)
            return
        if o.mnem == 'or' and o.fmt == 'Rm,Rn' and o.n in regs and o.m in regs: regs[o.n] = regs[o.n] | regs[o.m]; return
        if o.mnem == 'add' and o.fmt == '#imm,Rn' and o.n in regs: regs[o.n] = (regs[o.n] + S.sext(o.imm, 8)) & 0xffffffff; return
        for r in writes(o): regs.pop(r, None)

    def insn(self, pc, fn):
        if not self.inside(pc) or pc & 1:
            self.problems.append(('target outside binary', pc, hex(fn))); return None
        if pc in self.data: self.problems.append(('code over pc-relative data', pc, hex(fn)))
        op = self.h(pc); o = S.decode(op)
        if o is None: self.problems.append(('undefined opcode %04x' % op, pc, hex(fn))); return None
        self.code[pc] = op; self.owner.setdefault(pc, fn)
        return o

    def slot(self, pc, fn, regs):
        o = self.insn(pc, fn)
        if o is None: return
        if o.mnem in S.DELAYED or o.mnem in ('bt', 'bf'): self.problems.append(('branch in delay slot', pc, hex(fn)))
        self.effect(pc, o, regs)

    def call_target(self, kind, pc, reg, regs, fn, rel=False):
        if reg in regs:
            t = (pc + 4 + regs[reg]) & 0xffffffff if rel else regs[reg]
            if 0x8c000000 <= (t & 0x1fffffff) | 0x80000000 < 0x8d000000 and (t >> 29) in (4, 5): t = (t & 0x1fffffff) | 0x80000000   # P1/P2 alias of the same RAM
            if self.inside(t): return t
            self.problems.append(('%s to non-code %#x' % (kind, t), pc, hex(fn))); return None
        self.unresolved.append((kind, pc, 'r%d' % reg, fn)); return None

    def switch_table(self, pc, fn):
        """SH C switch idiom: mov #N,Rk; cmp/hs Rk,R0; bt default; shll R0; mov R0,R1; mova T,R0; mov.w @(R0,R1),R0; braf R0.
        Returns the N case targets (pc + 4 + signed table halfword) and marks the table as data, or None."""
        table = count = None
        for x in range(pc - 2, pc - 24, -2):
            o = S.decode(self.h(x))
            if o is None: break
            if table is None and o.mnem == 'mova': table = ((x + 4) & ~3) + o.imm * 4
            if o.mnem == 'cmp/hs':   # any index register: SHC also emits shll R4 ... mova ... mov.w @(R0,R4),R0
                p = S.decode(self.h(x - 2))
                if p is not None and p.mnem == 'mov' and p.fmt == '#imm,Rn' and p.n == o.m: count = S.sext(p.imm, 8)
                break
        if table is None or not count or count < 0:
            return None
        self.data[table] = 2 * count
        targets = [pc + 4 + S.sext(self.h(table + 2 * i), 16) for i in range(count)]
        self.switches.append((pc, table, count, fn)); self.switch_targets[pc] = targets
        return targets

    def walk(self, fn):
        seen = set(); work = [(fn, {})]
        while work:
            pc, regs = work.pop()
            while True:
                if pc in seen: break
                if pc != fn and pc in self.funcs and pc in self.ghidra:   # fell or branched into another known function
                    self.tails[fn].add(pc); break
                seen.add(pc)
                o = self.insn(pc, fn)
                if o is None: break
                m = o.mnem
                if m == 'lds' and o.fmt == 'Rm,PR' and o.m in regs:      # PR loaded with a known address: a later rts continues there
                    t = regs[o.m]
                    if 0x8c000000 <= (t & 0x1fffffff) | 0x80000000 < 0x8d000000 and (t >> 29) in (4, 5): t = (t & 0x1fffffff) | 0x80000000
                    if self.inside(t) and not t & 1: self.funcs.add(t); self.ghidra.add(t)
                if m in ('bt', 'bf'):
                    work.append((S.branch_target(pc, o), dict(regs))); pc += 2; continue
                if m in ('bt/s', 'bf/s'):
                    self.slot(pc + 2, fn, regs); work.append((S.branch_target(pc, o), dict(regs))); seen.add(pc + 2); pc += 4; continue
                if m == 'bra':
                    self.slot(pc + 2, fn, regs); seen.add(pc + 2); t = S.branch_target(pc, o)
                    if t in self.ghidra and t != fn: self.tails[fn].add(t); break
                    pc = t; continue
                if m in ('bsr', 'jsr', 'bsrf'):
                    pre = dict(regs)   # jsr/bsrf read their register before the delay slot runs
                    self.slot(pc + 2, fn, regs); seen.add(pc + 2)
                    t = S.branch_target(pc, o) if m == 'bsr' else self.call_target(m, pc, o.m if m == 'jsr' else o.n, pre, fn, rel=(m == 'bsrf'))
                    if t is not None: self.calls[fn].add(t); self.funcs.add(t)
                    for r in CALLER_SAVED: regs.pop(r, None)
                    pc += 4; continue
                if m in ('jmp', 'braf'):
                    pre = dict(regs); self.slot(pc + 2, fn, regs); seen.add(pc + 2)
                    if m == 'braf' and (o.n not in pre):
                        targets = self.switch_table(pc, fn)
                        if targets is not None:
                            for t in targets: work.append((t, dict(regs)))
                            break
                    t = self.call_target(m, pc, o.m if m == 'jmp' else o.n, pre, fn, rel=(m == 'braf'))
                    if t is not None:
                        if m == 'jmp' and (pre[o.m] >> 29) == 5:   # raw target in P2 (uncached): the same code reached through its alias
                            self.alias_jumps.append((pc, t, fn)); self.alias[pc] = t; work.append((t, dict(regs)))   # jump to the uncached alias of its own code
                        elif m == 'jmp': self.tails[fn].add(t); self.funcs.add(t)
                        else: work.append((t, dict(regs)))
                    break
                if m in ('rts', 'rte'):
                    self.slot(pc + 2, fn, regs); seen.add(pc + 2); break
                if m in ('sleep', 'trapa'): self.problems.append((m, pc, hex(fn)))
                self.effect(pc, o, regs); pc += 2
        self.fn_insns[fn] = seen

    def run(self):
        while True:
            todo = sorted(self.funcs - self.done)
            if not todo: break
            for f in todo: self.done.add(f); self.walk(f)

    def adopt_pointers(self):
        """Function-pointer tables and literal pools hold entries Ghidra never listed (indirect call targets).
        Every aligned data word that points into the binary outside known code is tried as a function entry on its own:
        it is adopted only if walking it (and what it calls) decodes without a problem. Returns the adopted entries."""
        n = len(self.b) // 4; cand = set()
        for i, v in enumerate(struct.unpack_from('<%dI' % n, self.b, 0)):
            a = self.base + i * 4
            if a in self.code or a + 2 in self.code: continue
            if self.inside(v) and not v & 1 and v not in self.code and v not in self.funcs: cand.add(v)
        known = set(self.funcs); adopted = []
        for c in sorted(cand):
            t = Discover(self.b, {c}, self.base); t.funcs = known | {c}; t.ghidra = set(self.ghidra) | {c}; t.done = set(known)
            t.run()
            if not t.problems and t.fn_insns.get(c): adopted.append(c)
        self.funcs.update(adopted); self.ghidra.update(adopted); self.run()
        return adopted

    def pointer_words(self):
        """Aligned words anywhere in the binary that equal a function entry (task callbacks, tables)."""
        hits = Counter(); n = len(self.b) // 4
        for i, v in enumerate(struct.unpack_from('<%dI' % n, self.b, 0)):
            a = self.base + i * 4
            if v in self.funcs and a not in self.code: hits[v] += 1
        return hits


def interp_gaps(ops):
    sys.path.insert(0, os.path.join(ROOT, 'tools', 'oracle'))
    from sh4 import SH4
    gaps = Counter()
    for op in ops:
        ok = False
        for fpscr in (0x40000, 0xC0000):   # PR=0, then PR=1 (double precision): an FPU encoding is defined in at least one mode
            m = SH4(); m.fpscr = fpscr; m.rd16 = lambda a: 9; m.delay = lambda t: None
            for name in ('rd8', 'rd32'): setattr(m, name, lambda a: 0)
            for name in ('wr8', 'wr16', 'wr32'): setattr(m, name, lambda a, v: None)
            try: m.exec(op, 0x8c010000); ok = True
            except RuntimeError as e: ok = ok or 'unhandled opcode' not in str(e)
            except Exception: ok = True
            if ok: break
        if not ok: gaps[S.decode(op).mnem + ' ' + S.decode(op).fmt] += 1
    return gaps


def extra_seeds():
    """Entry points no pointer or call reaches statically: code the game copies to RAM and enters there (interrupt stubs)."""
    return {int(w, 16) for l in open(os.path.join(HERE, 'seeds.txt')) for w in l.split('#')[0].split()}


def main():
    a = sys.argv[1:]
    get = lambda k, d: a[a.index(k) + 1] if k in a else d
    binp = get('--bin', os.path.join(ROOT, 'local/cache/assets/dreamcast/files/1ST_READ.BIN'))
    out = get('--out', os.path.join(ROOT, 'local/recomp/discovery.json'))
    data = open(binp, 'rb').read()
    seeds = {BASE}
    for line in open(os.path.join(ROOT, 'analysis/decomp/dc_1st/1ST_READ.BIN.functions.txt')):
        p = line.split()
        if p: seeds.add(int(p[0], 16))
    d = Discover(data, seeds | extra_seeds()); d.run(); adopted = d.adopt_pointers()
    hist = Counter(S.decode(op).mnem for op in d.code.values())
    ptrs = d.pointer_words()
    new = sorted(d.funcs - d.ghidra)
    print(f'adopted from data words and literal pools (clean trial walk): {len(adopted)}')
    kinds = Counter(k for k, *_ in d.unresolved)
    probs = Counter(k.split(' %')[0] if k.startswith('undefined') is False else 'undefined opcode' for k, *_ in d.problems)
    code_bytes = 2 * len(d.code)
    print(f'binary {len(data)} bytes; functions {len(d.funcs)} (Ghidra {len(d.ghidra)}, new {len(new)}); instructions {len(d.code)} ({code_bytes} bytes, {100 * code_bytes // len(data)}% of the file); pc-relative data words {len(d.data)}')
    print('unresolved indirect transfers:', dict(kinds), '| problems:', dict(probs))
    print(f'switch tables resolved: {len(d.switches)} ({sum(c for _, _, c, _ in d.switches)} cases); jumps to an uncached alias of their own code: {len(d.alias_jumps)}')
    print('functions referenced from data words (callback candidates):', len(ptrs))
    print('mnemonics used:', len(hist), '| top:', ', '.join(f'{k} {v}' for k, v in hist.most_common(12)))
    rare = sorted(hist.items(), key=lambda kv: kv[1])[:25]
    print('rarest:', ', '.join(f'{k} {v}' for k, v in rare))
    gaps = interp_gaps(set(d.code.values())) if '--interp' in a else None
    if gaps is not None: print('sh4.py cannot execute:', ', '.join(f'{k} ({v} encodings)' for k, v in sorted(gaps.items())) or 'none')
    os.makedirs(os.path.dirname(out), exist_ok=True)
    json.dump({'functions': sorted(d.funcs), 'new_functions': new,
               'unresolved': [{'kind': k, 'pc': pc, 'reg': r, 'function': f} for k, pc, r, f in d.unresolved],
               'problems': [{'kind': k, 'pc': pc, 'function': f} for k, pc, f in d.problems],
               'pointer_words': {hex(k): v for k, v in ptrs.items()}, 'switches': [{'pc': a, 'table': t, 'count': c, 'function': f} for a, t, c, f in d.switches],
               'mnemonics': dict(hist), 'interp_gaps': dict(gaps) if gaps else None},
              open(out, 'w'), indent=0)
    print('written', os.path.relpath(out, ROOT))


if __name__ == '__main__':
    main()
