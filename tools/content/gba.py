"""The GBA game's contents, from its ROM: the screens its main loop can run, what each function uses, every tune and sound, and every block of data.
items(rom path) -> rows (id, kind, name, address). Names say what the ROM itself tells us (use, size); what a thing shows goes in the checklist's evidence."""
import collections, os, struct, sys
sys.path[:0] = [os.path.dirname(os.path.abspath(__file__)), os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')]
import gba_args, gba_code
BASE, CODE_END = 0x08000000, 0x29800
SET_SCREEN, SET_BLANK = 0x080006e0, 0x0800075c          # what the main loop calls each frame / at each vertical blank
SONG, SONGS, SONG_COUNT, EMPTY_SONG = 0x08024930, 0x29858, 83, 0x08029af0
SONG_KEEP, SONG_STOP = 0x080249a8, 0x080249fc           # start unless it is already playing; stop
BGM_TEST, SE_TEST, SPOKEN = (0x28970, 18), (0x28982, 44), (0x94598, 9)   # the lists of Options' sound test, and the battle clock's (minute, second, song)


class Rom:
    def __init__(self, path):
        self.data = open(path, 'rb').read(); self.funcs = F = gba_code.code(self.data)
        self.screens = sorted({v - 1 for f in F.values() for a, t in f.calls.items() if t == SET_SCREEN for v in gba_args.values(f, a) if v})
        self.unknown = [(s, a) for s, f in F.items() for a, t in f.calls.items() if t == SET_SCREEN and gba_args.values(f, a)[0] is None]
        self.links = {s: {t for t in f.calls.values() if t in F} | {v - 1 for v in f.refs.values() if v & 1 and v - 1 in F} for s, f in F.items()}
        self.uses = {s: self.reach(s) for s in self.screens}

    def word(self, o): return struct.unpack_from('<I', self.data, o)[0]

    def reach(self, start):
        """Functions a screen can run before it hands over to another screen."""
        seen, todo = {start}, [start]
        while todo:
            for t in self.links[todo.pop()]:
                if t not in seen and t not in self.screens: seen.add(t); todo.append(t)
        return seen

    def users(self, funcs):
        return sorted(s for s in self.screens if self.uses[s] & funcs)


def packed(d, o):
    """(unpacked, packed) size of an LZ77 block, or None."""
    if o + 4 > len(d) or d[o] != 0x10: return None
    n = d[o + 1] | d[o + 2] << 8 | d[o + 3] << 16; out, p = 0, o + 4
    if not 32 <= n <= 0x20000: return None
    while out < n:
        if p >= len(d): return None
        flags = d[p]; p += 1
        for b in range(8):
            if out >= n: break
            if flags & (0x80 >> b):
                if p + 1 >= len(d) or ((d[p] & 15) << 8 | d[p + 1]) + 1 > out: return None
                out += (d[p] >> 4) + 3; p += 2
            else: out += 1; p += 1
    return n, p - o


def blocks(r):
    """Every start of data the code or a table of pointers names: {offset: functions that name it}. Tables are followed to what they point at."""
    d, own, todo = r.data, collections.defaultdict(set), []
    for s, f in r.funcs.items():
        for v in f.refs.values():
            if BASE + CODE_END <= v < BASE + len(d): todo.append((v - BASE, s))
    while todo:
        o, s = todo.pop()
        if s in own[o]: continue
        own[o].add(s)
        if o % 4 or packed(d, o): continue
        k = o; gap = 0
        while k + 4 <= len(d) and gap < 6 and (k == o or k not in own):   # pointers, also inside records with a few other words between
            v = r.word(k)
            if BASE + CODE_END <= v < BASE + len(d) and (v >> 16) & 0xff00 == 0x800: todo.append((v - BASE, s)); gap = 0
            else: gap += 1
            k += 4
    return own


FILE = 'analysis/gba/ccr.gba'
EVENTS = ('Cat Mania', 'Mouse Mania', 'Speed Up', 'Slow Down', 'Place Arrows Again', 'Everybody Move', 'Cat Attack', 'Mouse Monopoly', 'Special! (golden mice)', 'KapuKapu Kittens', 'Stealing Mania', 'Blindfold the Winner', 'Night Time')   # in the ROM's order (0x08007d3a)
BOARDS = (('battle', 24, 0x92f50, 216), ('challenge', 25, 0xa7778, 296), ('puzzle-user', 2500, 0xb6790, 256), ('character', 6, 0x3119d4, 0x248))


def present(root): return os.path.exists(os.path.join(root, FILE))


def items(root):
    r = Rom(os.path.join(root, FILE)); d = r.data; h = lambda s: '%08x' % s
    for s in r.screens: yield 'screen/' + h(s), 'screen', 'runs %d functions' % len(r.uses[s]), h(s)
    used = set().union(*r.uses.values())
    for s in sorted(set(r.funcs) - used): yield 'function/' + h(s), 'function', 'not run by a screen; %d bytes' % sum(i.size for i in r.funcs[s].code.values()), h(s)
    calls = collections.defaultdict(list)
    for s, f in r.funcs.items():
        for a, t in f.calls.items():
            if t in (SONG, SONG_KEEP, SONG_STOP): calls[gba_args.values(f, a)[0]].append(h(a))
    for at, count in (BGM_TEST, SE_TEST):
        for n in d[at:at + count]: calls[n].append('sound test')
    for k in range(SPOKEN[1]): calls[d[SPOKEN[0] + 3 * k + 2]].append('battle clock')
    for n in range(SONG_COUNT):
        head, player = struct.unpack_from('<IH', d, SONGS + 8 * n)
        what = 'empty' if head == EMPTY_SONG else ('tune' if player == 0 else 'sound') + ', %d tracks' % d[head - BASE]
        yield 'song/%02d' % n, 'song', what + ('; called at ' + ' '.join(calls[n][:6]) if calls[n] else ''), '%x' % (SONGS + 8 * n)
    for n, e in enumerate(EVENTS): yield 'event/%02d' % n, 'event', e, '08007840'
    for name, n, at, size in BOARDS: yield 'boards/' + name, 'boards', '%d records of %d bytes' % (n, size), '%x' % at
    own = blocks(r); whole = {o: packed(d, o) for o in own}; inside = 0; group = {}
    for o in sorted(own):
        if o < inside: del own[o]; continue      # a number that looks like an address in the middle of a packed picture
        if whole[o]: inside = o + whole[o][1]
    boards = [(at, at + n * size) for _, n, at, size in BOARDS]; starts = sorted(own) + [len(d)]
    for o, e in zip(starts, starts[1:]):
        if any(a < o < b for a, b in boards): continue
        who = r.users(own[o]); p = whole[o]
        yield 'data/%06x' % o, 'packed' if p else 'data', '%d bytes%s; %s' % (e - o, ', %d unpacked' % p[0] if p else '', 'used by ' + (' '.join(h(s)[2:] for s in who[:5]) + (' and %d more' % (len(who) - 5) if len(who) > 5 else '') if who else 'no screen: ' + ' '.join(h(s)[2:] for s in sorted(own[o])[:4]))), '%x' % o
