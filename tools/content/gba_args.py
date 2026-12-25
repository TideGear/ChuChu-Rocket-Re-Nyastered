"""The constant arguments (r0-r3) at each call of a GBA function, followed back through straight code. None where the value is worked out at run time."""
def values(f, at, regs=(0,)):
    order = sorted(f.code); k = order.index(at); known = {}
    lo = k
    while lo > 0 and k - lo < 60:   # back to the last call: values in r4-r7 are followed further
        lo -= 1
    state = {}
    for a in order[lo:k]:
        i = f.code[a]; m, ops = i.mnemonic, [x.strip() for x in i.op_str.split(',', 1)]
        if m == 'bl': [state.pop('r%d' % r, None) for r in range(4)]; continue
        d = ops[0] if ops else ''; rest = ops[1] if len(ops) > 1 else ''
        def val(s): s = s.strip(); return int(s[1:], 0) if s.startswith('#') else state.get(s)
        if m in ('movs', 'mov'): state[d] = val(rest)
        elif m == 'ldr' and a in f.refs: state[d] = f.refs[a]
        elif m in ('adds', 'subs', 'lsls', 'lsrs'):
            p = [x.strip() for x in rest.split(',')]; p = [d] + p if len(p) == 1 else p; x, y = val(p[0]), val(p[1])
            state[d] = None if x is None or y is None else {'adds': x + y, 'subs': x - y, 'lsls': x << (y & 31), 'lsrs': x >> (y & 31)}[m] & 0xffffffff
        elif m in ('cmp', 'str', 'strb', 'strh', 'push', 'pop', 'stm') or m.startswith('b'): pass
        else: state[d] = None
    return [state.get('r%d' % r) for r in regs]
