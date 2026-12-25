"""Functions of an iOS build by source file, from the debugging symbols left in the program."""
import os, re, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))


def functions(path):
    """[(address, size, mangled name, source file)]"""
    from macho import Macho
    m = Macho(path); out = []; src = folder = ''; name = None
    for n, a, t, s in m.syms:
        if t == 100:   # N_SO: folder, then file; an empty one ends the file
            if n.endswith('/'): folder = n
            elif n: src = n
            else: src = folder = ''
        elif t == 36:  # N_FUN: name and address, then an empty one with the size
            if n: name = (n, a & ~1)
            elif name: out.append((name[1], a, name[0].split(':')[0], src)); name = None
    return sorted(out)


def plain(n):
    """Class::name of an Itanium name, enough to read it."""
    if n[:1] == '_' and n[1:3] != '_Z' and not n.startswith('__Z'): return n[1:]
    m = re.match(r'_+Z(?:L|St)?(N[KV]*)?', n); s = n[m.end():] if m else ''; parts = []
    while m and s:
        k = re.match(r'L?(\d+)', s)
        if k: i = int(k.group(1)); parts.append(s[k.end():k.end() + i]); s = s[k.end() + i:]
        elif s[:2] in ('C1', 'C2', 'C3'): parts.append(parts[-1]); break
        elif s[:2] in ('D0', 'D1', 'D2'): parts.append('~' + parts[-1]); break
        else: break
        if not m.group(1): break
    return '::'.join(parts) if parts else n


if __name__ == '__main__':
    import collections
    f = functions(sys.argv[1]); c = collections.OrderedDict()
    for a, z, n, s in f: c.setdefault(s, []).append((a, z))
    for s, l in c.items(): print('%-40s %4d %6d  %x' % (os.path.basename(s) or s, len(l), sum(z for _, z in l), l[0][0]))
