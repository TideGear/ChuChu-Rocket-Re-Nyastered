"""Disassemble the user's 1ST_READ.BIN with sh4ops.py (no capstone needed), printing literal-pool values next to pc-relative loads.

usage: bindis.py <hex addr> [count=80] [--bin path] [--base hex load address; IP.BIN: --bin local/recomp/IP.BIN --base 8c008000]"""
import os, struct, sys
HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, HERE)
import sh4ops

BASE = 0x8c010000


def main(a):
    global BASE
    get = lambda k, d: a[a.index(k) + 1] if k in a else d
    BASE = int(get('--base', '8c010000'), 16)
    path = get('--bin', os.path.join(ROOT, 'local/cache/assets/dreamcast/files/1ST_READ.BIN'))
    a = [x for i, x in enumerate(a) if not x.startswith('--') and (i == 0 or not a[i - 1].startswith('--'))]
    data = open(path, 'rb').read()
    pc = int(a[0], 16); n = int(a[1]) if len(a) > 1 else 80
    for _ in range(n):
        off = pc - BASE
        if off < 0 or off + 2 > len(data): break
        op = struct.unpack_from('<H', data, off)[0]
        o = sh4ops.decode(op)
        s = sh4ops.text(pc, o)
        d = sh4ops.pc_data(pc, o) if o else None
        if d and d[1]:
            do = d[0] - BASE
            v = struct.unpack_from('<I' if d[1] == 4 else '<h', data, do)[0]
            s += '    ; = %#x' % (v & 0xffffffff)
        print('%08x  %04x  %s' % (pc, op, s))
        pc += 2


if __name__ == '__main__':
    main(sys.argv[1:])
