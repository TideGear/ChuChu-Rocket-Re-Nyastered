"""Walk the GBA game by itself and log what it uses: every screen loop, function, tune, sound and packed picture, with one capture per new screen.
A search from Mode Select: it goes back to the least visited states and presses random keys, so it needs no script for any screen.
usage: gba_walk.py <out folder> <seed> <minutes> [snapshot name]   writes <out>/<seed>.json and <out>/<screen>_<n>.png"""
import json, os, pickle, random, sys, time, zlib
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path[:0] = [HERE, os.path.join(HERE, '..', 'content')]
from gba_oracle import GBA
from gba_session import boot_to_menu, KMAP, SNAPDIR, ROM
from gba_render import render
from unicorn import UC_HOOK_BLOCK
from unicorn.arm_const import UC_ARM_REG_R0
from PIL import Image
SONG, SCREEN = 0x8024930, 0x030016a0   # m4aSongNumStart; set by 0x080006e0


def main(out, seed, minutes, start=None):
    import gba_code
    rom = open(ROM, 'rb').read(); F = gba_code.code(rom)
    os.makedirs(out, exist_ok=True); rnd = random.Random(seed)
    funcs, songs, packed, now = set(), {}, {}, [()]
    def block(uc, addr, size, user):
        if addr == SONG: songs.setdefault(str(uc.reg_read(UC_ARM_REG_R0) & 0xffff), name())
        funcs.add(addr)
    def machine():
        g = GBA(ROM); lz = g._lz77
        def unpack(src, dst): packed.setdefault('%x' % src, name()); lz(src, dst)
        g._lz77 = unpack; g.uc.hook_add(UC_HOOK_BLOCK, block, begin=0x08000000, end=0x08030000); return g
    def screen(g):   # the function the main loop calls each frame, and the picture mode
        return (g.r32(SCREEN) & ~1,)
    name = lambda: '-'.join('%x' % s for s in now[0])
    cells, shots = {}, {}
    def save(g): st = g.save_state(); st['mem'] = [zlib.compress(m, 1) for m in st['mem']]; return st
    def load(g, st): st = dict(st); st['mem'] = [zlib.decompress(m) for m in st['mem']]; g.load_state(st)
    def note(g):
        now[0] = screen(g); mem = g.uc.mem_read; oam = g.r32(0x07000000) & 0x01f000f0   # a state: screen, layers, colours, and roughly where the first sprite is
        key = (now[0], zlib.crc32(bytes(mem(0x04000000, 16)) + bytes(mem(0x05000000, 0x400))) & 0xff, oam)
        if key in cells: return
        cells[key] = [save(g), 0]; n = shots.get(now[0], 0)
        if n < 4:
            im = render(g)
            if im.getextrema() != ((0, 0),) * 3: shots[now[0]] = n + 1; im.save('%s/%s_%d_%d.png' % (out, name(), seed, n))
    boot = boot_to_menu(); first = boot.save_state() if not start else pickle.load(open(start if os.path.exists(start) else os.path.join(SNAPDIR, start + '.pkl'), 'rb'))
    g = machine(); g.load_state(first); g.run_frames(2, 0); note(g)
    if not start:
        for row in range(9):   # every row of Mode Select, with everything unlocked in every other walk
            g.load_state(first); g.uc.mem_write(0x03002ee8, bytes([row])); g.uc.mem_write(0x030035bc, bytes([10 if seed & 1 else 4]))
            for _ in range(8): g.run_frames(4, KMAP['A']); g.run_frames(40, 0); note(g)
    end = time.time() + minutes * 60; steps = turns = 0
    while time.time() < end:
        turns += 1
        if turns % 60 == 0: g = machine()   # the emulator runs out of memory after many snapshots
        per = {}
        for k in cells: per.setdefault(k[0], []).append(k)
        scr = min(per, key=lambda s: sum(cells[k][1] for k in per[s]) * rnd.uniform(.3, 1.7)); k = min(per[scr], key=lambda k: cells[k][1] + rnd.random()); cells[k][1] += 1
        load(g, cells[k][0]); now[0] = scr
        for _ in range(rnd.randint(4, 14)):
            try: g.run_frames(rnd.choice((3, 3, 20)), KMAP[rnd.choice('AAAATTBRLUDRLUDrlS')]); g.run_frames(rnd.choice((12, 30, 30, 90)), 0)
            except Exception as e: print('stopped', repr(e)); g = machine(); break
            note(g); steps += 1
    starts = {a for a in funcs if a in F}; names = sorted({'-'.join('%x' % s for s in k[0]) for k in cells})
    json.dump({'steps': steps, 'cells': len(cells), 'screens': names, 'songs': songs, 'packed': packed, 'functions': sorted('%x' % s for s in starts)}, open('%s/%d.json' % (out, seed), 'w'))
    print(seed, 'steps', steps, 'cells', len(cells), 'screens', len(names), 'songs', len(songs), 'functions', len(starts), 'packed', len(packed))


if __name__ == '__main__': main(sys.argv[1], int(sys.argv[2]), float(sys.argv[3]), sys.argv[4] if len(sys.argv) > 4 else None)
