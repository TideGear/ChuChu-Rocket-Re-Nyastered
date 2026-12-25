"""Every function of the GBA ROM, by following the code: from the entry point, from calls, and from the pointers to Thumb code found in the ROM's data.
code(rom) -> {function start: Function}. Function: calls {address of bl: target}, refs {literal words loaded}, size."""
import struct
from capstone import Cs, CS_ARCH_ARM, CS_MODE_THUMB
BASE = 0x08000000


class Function:
    def __init__(self, start): self.start, self.calls, self.refs, self.blocks, self.code = start, {}, {}, set(), {}


def walk(rom, start, md, limit):
    f, todo = Function(start), [start]
    while todo:
        at = todo.pop()
        while at not in f.code:
            o = at - BASE
            if not 0 <= o < limit: return None
            ins = next(md.disasm(rom[o:o + 4], at), None)
            if ins is None: return None
            f.code[at] = ins; m, s = ins.mnemonic, ins.op_str; following = at + ins.size
            if m == 'ldr' and '[pc' in s:
                w = ((at + 4) & ~3) + (int(s.split('#')[-1].rstrip(']'), 0) if '#' in s else 0) - BASE
                if w + 4 > len(rom): return None
                f.refs[at] = struct.unpack_from('<I', rom, w)[0]
            if m == 'bl': f.calls[at] = int(s[1:], 0)
            elif m == 'b': todo.append(int(s[1:], 0)); break
            elif m.startswith('b') and m not in ('bic', 'bics', 'bx', 'blx') and s.startswith('#'): todo.append(int(s[1:], 0))
            elif m == 'bx' or (m == 'pop' and 'pc' in s): break
            elif m == 'mov' and s.startswith('pc,'):   # a switch: the table follows, or stands at the last literal
                for t in sorted(set(v for a, v in f.refs.items() if a > at - 24 and BASE < v < BASE + limit and not v & 3)):
                    k = t - BASE
                    while k + 4 <= limit:
                        v = struct.unpack_from('<I', rom, k)[0]
                        if not (start - 0x4000 < v < start + 0x8000) or v & 1: break
                        todo.append(v); k += 4
                break
            at = following
    return f


def code(rom, limit=0x29800):
    md = Cs(CS_ARCH_ARM, CS_MODE_THUMB); found, bad = {}, set()
    def add(starts):
        todo = list(starts)
        while todo:
            s = todo.pop()
            if s in found or s in bad: continue
            f = walk(rom, s, md, limit)
            if f is None: bad.add(s); continue
            found[s] = f; todo += [t for t in f.calls.values() if BASE <= t < BASE + limit]
            todo += [v - 1 for v in f.refs.values() if v & 1 and BASE + 0x200 < v < BASE + limit and rom[v - 1 - BASE + 1] == 0xb5]
    def pushes(o): return rom[o + 1] == 0xb5 and o % 2 == 0   # push {.., lr}
    inside = lambda: {a for f in found.values() for a in f.code}
    add([BASE + 0x24c] if pushes(0x24c) else [])
    # pointers to Thumb functions in data
    add(v - 1 for o in range(0, len(rom) - 3, 4) for v in [struct.unpack_from('<I', rom, o)[0]] if v & 1 and BASE + 0x200 < v < BASE + limit and pushes(v - 1 - BASE))
    # functions nobody was seen to call: a push {lr} right after the end of a known one
    known = inside(); o = 0x200
    while o < limit:
        if BASE + o not in known and pushes(o) and (rom[o - 2:o] in (b'\x00\x47', b'\x70\x47', b'\x08\x47', b'\x00\x00', b'\xc0\x46') or not o % 4):
            before = len(found); add([BASE + o])
            if len(found) > before: known = inside()
        o += 2
    return found


if __name__ == '__main__':
    import sys
    rom = open(sys.argv[1], 'rb').read(); F = code(rom); have = {a for f in F.values() for a in f.code}
    print(len(F), 'functions', sum(2 for _ in have), 'bytes of code at least')
    lit = set()
    size = sum(i.size for f in F.values() for i in f.code.values()); print('sum of sizes', size)
