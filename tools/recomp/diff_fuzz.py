"""Recomp S2 differential fuzz (docs/recomp.md): every translated function vs tools/oracle/sh4.py, from the same live RAM.

usage: diff_fuzz.py [--ram local/arr2/a00221.ram] [--cases 2] [--limit 100000] [--only 0x8c0145a0,...] [--from 0x8c107a00] [--to 0x8c107bd4] [--seed 1] [--show 20]
Each case loads the RAM dump into both machines, sets the same random registers (r4-r7 drawn from zero, small integers
and pointers into the dump's data), calls the function and compares every register and all 16 MiB of RAM.
Outcomes: same (both finished, identical state), DIFF (both finished, state differs: a translator bug), RCERR (only the
translation failed: a translator or discovery gap), skip (sh4.py failed: hardware access, opcode it lacks, or the limit).
Exit status 1 when any DIFF or RCERR."""
import os, random, struct, sys, time
import numpy as np
HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, HERE); sys.path.insert(0, os.path.join(ROOT, 'tools/oracle'))
os.environ.pop('SH4_BACKEND', None)
from sh4 import SH4, f2u
from rcbackend import RcSH4

REGS = ('pr', 'gbr', 'vbr', 'mach', 'macl', 'fpul', 'fpscr')


def table_addrs():
    for line in open(os.path.join(ROOT, 'local/recomp/gen/rc_table.c')):
        if line.startswith('const uint32_t rc_table_addr'):
            return [int(x.rstrip('u'), 16) for x in line.split('{')[1].split('}')[0].split(',')]


def state(m):
    s = {('r', i): m.r[i] & 0xffffffff for i in range(16)}
    s.update({('fr', i): m.fr[i] & 0xffffffff for i in range(16)}); s.update({('xf', i): m.xf[i] & 0xffffffff for i in range(16)})
    s.update({k: getattr(m, k) & 0xffffffff for k in REGS}); s['sr'] = m.sr & 0x303   # T, S, Q, M
    return s


def setup(m, base, regs):
    m.ram[:] = base
    for k, v in regs.items():
        if k[0] in ('r', 'fr', 'xf'): getattr(m, k[0])[k[1]] = v
        else: setattr(m, k, v)


def main():
    a = sys.argv[1:]
    get = lambda k, d: a[a.index(k) + 1] if k in a else d
    base = open(os.path.join(ROOT, get('--ram', 'local/arr2/a00221.ram')), 'rb').read()
    ncase, limit, show = int(get('--cases', '2')), int(get('--limit', '100000')), int(get('--show', '20'))
    rng = random.Random(int(get('--seed', '1')))
    funcs = [int(x, 16) for x in get('--only', '').split(',')] if '--only' in a else table_addrs()
    words = np.frombuffer(base, '<u4')
    ptrs = [int(w) for w in words[(0x1a0000 // 4):(0x200000 // 4)] if 0x8c010000 <= w < 0x8d000000 and not w & 3] or [0x8c1aee88]
    start = int(get('--from', '0'), 16); stop = int(get('--to', 'ffffffff'), 16)
    I, C = SH4(), RcSH4()
    tally = {'same': 0, 'DIFF': 0, 'RCERR': 0, 'bios': 0, 'nonlocal': 0, 'skip': 0}; shown = 0; t0 = time.time(); skips = {}
    for fi, fn in enumerate(funcs):
        for k in range(ncase):
            regs = {('r', i): 0 for i in range(16)}
            regs.update({('fr', i): f2u(rng.uniform(-100, 100)) for i in range(16)}); regs.update({('xf', i): f2u(rng.uniform(-2, 2)) for i in range(16)})
            for i in range(4, 8):
                regs[('r', i)] = [0, rng.randrange(0, 16), rng.getrandbits(32), rng.choice(ptrs)][(k + i) % 4] if k else 0
            regs.update(pr=0, gbr=0, mach=0, macl=0, fpul=rng.getrandbits(32), fpscr=0x40000, sr=0x700000F0, vbr=0x8c000000)   # every control register is reset: a leaked VBR once faked an RCERR
            args = [regs[('r', i)] for i in range(4, 8)]
            if fn < start or fn > stop: continue   # --from: same random inputs as a full sweep, earlier functions not run
            setup(I, base, regs); setup(C, base, regs)
            try: I.call(fn, *args, max_insn=limit); ierr = None
            except Exception as e: ierr = '%s: %s' % (type(e).__name__, str(e)[:60])
            try: C.call(fn, *args, max_insn=limit); cerr = None
            except Exception as e: cerr = str(e)
            if ierr:
                tally['skip'] += 1; key = ierr.split(':')[0] + (' (recomp ok)' if not cerr else ''); skips[key] = skips.get(key, 0) + 1
                continue
            if cerr:
                detail = cerr
                if 'no translated function' in cerr and int(cerr.split('value ')[1].rstrip(')'), 16) < 0x8c010000: out = 'bios'      # call into the BIOS area: S3 HLE
                elif 'rts to a different address' in cerr: out = 'nonlocal'      # longjmp (0x8c075018): needs C-level unwinding, S3
                else: out = 'RCERR'
                if out != 'RCERR': tally[out] += 1; continue
            if not cerr:
                si, sc = state(I), state(C)
                dr = [k2 for k2 in si if si[k2] != sc[k2]]
                ri, rc = np.frombuffer(I.ram, np.uint8), np.frombuffer(C.ram, np.uint8)
                dm = np.flatnonzero(ri != rc)
                if not dr and not len(dm): tally['same'] += 1; continue
                out = 'DIFF'
                detail = ' '.join('%s=%#x/%#x' % (k2, si[k2], sc[k2]) for k2 in dr[:6])
                if len(dm): detail += ' ram %d bytes from %#x (%#x/%#x)' % (len(dm), 0x8c000000 + dm[0], ri[dm[0]], rc[dm[0]])
            tally[out] += 1
            if shown < show: shown += 1; print('%s f_%08x case %d args %s: %s' % (out, fn, k, ' '.join('%#x' % x for x in args), detail), flush=True)
        if fi % 250 == 249: print('.. %d/%d functions %s %.0fs' % (fi + 1, len(funcs), tally, time.time() - t0), flush=True)
    print('functions %d, cases %d: %s' % (len(funcs), sum(tally.values()), tally))
    print('skips:', dict(sorted(skips.items(), key=lambda x: -x[1])))
    return 1 if tally['DIFF'] or tally['RCERR'] else 0


if __name__ == '__main__':
    raise SystemExit(main())
