"""Let the recompiled Dreamcast game play itself and note what of the original it uses: pictures drawn, functions run, sounds, songs and tasks asked for (docs/full_audit.md, second pass).
usage: content_log.py <out.json> [--frames N] [--seed S] [--vmu FILE] [--press START@120-130,...] [--walk FRAME] [--modes 2,5,7] [--poke 1ae8d0=1,...] [--shots DIR --want CHALLENGEMENU/scef,...] [--lang ENGLISH]
--walk: random keys from this frame on (default 1300). --modes: now and then ask for one of these modes (0x8c1af108), as the game's own setter does. --poke: RAM words written every frame.
--want: pictures of the frames in which these are drawn (the 1st, 20th, 90th, 200th and 400th such frame), into the --shots folder; the run ends after them.
Pictures are recognised by their bytes in video memory, compared with the disc's files."""
import collections, ctypes, hashlib, json, os, random, struct, sys
HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.dirname(os.path.dirname(HERE)); sys.path[:0] = [HERE, os.path.join(ROOT, 'tools')]
WATCH = {'sound': 0x8c01203a, 'sound2': 0x8c0120d4, 'music': 0x8c012350, 'task': 0x8c01f0a0, 'task2': 0x8c01f012, 'swap': 0x8c01f220}
BTN = {'C': 0x1, 'B': 0x2, 'A': 0x4, 'START': 0x8, 'UP': 0x10, 'DOWN': 0x20, 'LEFT': 0x40, 'RIGHT': 0x80, 'Y': 0x200, 'X': 0x400, 'L': 0x10000, 'R': 0x20000}
KEYS = [('A', 9), ('START', 4), ('B', 3), ('UP', 5), ('DOWN', 6), ('LEFT', 4), ('RIGHT', 5), ('X', 2), ('Y', 2), ('L', 1), ('R', 1)]


def disc_pictures(lang):
    """(w, h, vq) -> {(offset of the tested bytes, their count, hash): names}"""
    import prs
    base = os.path.join(ROOT, 'local/cache/assets/dreamcast/files', lang); out = collections.defaultdict(lambda: collections.defaultdict(set))
    def add(name, b):
        i = b.find(b'PVRT')
        if i < 0: return
        dt = b[i + 9]; w, h = struct.unpack_from('<HH', b, i + 12); body = b[i + 16:i + 8 + struct.unpack_from('<I', b, i + 4)[0]]; vq = dt in (3, 4, 16, 17); skip = 0
        if dt >= 16: skip = 2048 - 8 * (16 if w <= 16 else (32, 128, 256)[(w > 32) + (w > 64)] if dt == 16 else (64, 256)[w > 32])   # small code books: the address points before them
        n = {1: w * h * 2, 7: w * h * 2, 9: w * h * 2, 13: w * h * 2, 3: 2048 + w * h // 4, 16: 2048 - skip + w * h // 4}.get(dt, len(body)); n = min(n, len(body))   # without the file's filler
        if dt == 16: out[w, h, vq][2048, w * h // 4, hashlib.md5(body[2048 - skip:n]).digest()].add(name); return   # its codes; the loader moves the code book
        out[w, h, vq][skip, n, hashlib.md5(body[:n]).digest()].add(name)
    for f in sorted(os.listdir(base)):
        b = open(os.path.join(base, f), 'rb').read(); n = f.upper()
        if n.endswith('.PVR'): add(n[:-4], b)
        elif n.endswith('.PRS'):
            try:
                for t, x in prs.unpack_pvm(prs.prs_decompress(b)): add(n[:-4] + '/' + t, x)
            except Exception: pass
    return out


def main(a):
    import numpy as np, boot
    get = lambda k, d: a[a.index(k) + 1] if k in a else d
    total = int(get('--frames', '20000')); rnd = random.Random(int(get('--seed', '1'))); walk = int(get('--walk', '1300')); modes = [int(x) for x in get('--modes', '').split(',') if x]
    if '--vmu' in a: os.environ['RC_VMU'] = get('--vmu', '')
    presses = []
    for s in get('--press', 'START@720-730,START@1000-1010').split(','):
        if s: k, r = s.split('@'); lo, hi = (r.split('-') + [r])[:2]; presses.append((BTN[k], int(lo), int(hi)))
    pokes = [(int(p.split('=')[0], 16), int(p.split('=')[1], 16)) for p in get('--poke', '').split(',') if p]; shots = get('--shots', ''); want = {x.upper(): 0 for x in get('--want', '').split(',') if x}
    pics = disc_pictures(get('--lang', 'ENGLISH')); seen = {}; drawn = collections.defaultdict(lambda: [0, set()]); unknown = {}; mode_time = collections.Counter(); st = {'c': 0, 'held': 0, 'until': 0, 'next': walk, 'force': walk + 900}
    keys = [BTN[k] for k, n in KEYS for _ in range(n)]

    def look(L, f, mode):
        c = L.rc_frame_count()
        if c == st['c'] or c == 0: return
        st['c'] = c; i = (c - 1) & 3; n = L.rc_frame_len(i) // 32
        if not n: return
        t = np.frombuffer(ctypes.string_at(L.rc_frame_data(i), n * 32), '<u4').reshape(-1, 8); kind = t[:, 0] >> 29
        h = t[((kind == 4) | (kind == 5)) & ((t[:, 0] & 8) != 0)]
        if not len(h): return
        vram = L.rc_vram_ptr()
        for tcw, size in {(int(x[3]), int(x[2]) & 63) for x in np.unique(h[:, :4], axis=0)}:
            w, hh, vq = 8 << (size >> 3), 8 << (size & 7), bool(tcw >> 30 & 1); base = (tcw & 0x1fffff) << 3
            if (tcw >> 27 & 7) in (5, 6): continue
            mark = ctypes.string_at(vram + base + (2048 if vq else 0), 48) + ctypes.string_at(vram + base + w * hh // 8 + (2048 if vq else w * hh // 2), 48); key = (tcw & 0x7fffffff, size); old = seen.get(key)
            if old is None or old[0] != mark or f - old[2] > 600:
                name = None; got = {}
                for (skip, length, digest), names in pics.get((w, hh, vq), {}).items():
                    if (skip, length) not in got: got[skip, length] = hashlib.md5(ctypes.string_at(vram + ((base + skip) & 0x7fffff), min(length, 0x800000 - ((base + skip) & 0x7fffff)))).digest()
                    if got[skip, length] == digest: name = tuple(sorted(names)); break
                seen[key] = old = (mark, name, f)
                if name is None: unknown.setdefault('%dx%d%s@%x' % (w, hh, ' vq' if vq else '', base), [f, mode])
            if old[1]:
                d = drawn['|'.join(old[1])]; d[0] += 1; d[1].add(mode)
                for x in {y.upper() for y in old[1]} & set(want):
                    want[x] += 1
                    if want[x] in (1, 20, 90, 200, 400): shoot(L, i, n, os.path.join(shots, '%s_%d_m%d_f%d.png' % (x.replace('/', '_'), want[x], mode, f)))

    def shoot(L, i, n, path):
        import ta_render
        from PIL import Image
        os.makedirs(shots, exist_ok=True); pal = np.array([L.rc_pvr_word(0x5f9000 + 4 * k) for k in range(1024)], dtype=np.uint32)
        Image.fromarray(ta_render.render(ctypes.string_at(L.rc_frame_data(i), n * 32), ctypes.string_at(L.rc_vram_ptr(), 0x800000), pal, L.rc_pvr_word(0x5f8108) & 3)).save(path); print(path, flush=True)

    def on_frame(L, mv, f):
        ram = lambda o: struct.unpack_from('<I', mv, o)[0]; mode = ram(0x1af100); mode_time[mode] += 1
        for o, v in pokes: struct.pack_into('<I', mv, o, v)
        held = 0
        for b, lo, hi in presses:
            if lo <= f <= hi: held |= b
        if f >= walk:
            if f >= st['next']: st['held'] = rnd.choice(keys) | (rnd.choice(keys) if rnd.random() < .1 else 0); hold = rnd.choice((3, 4, 6, 12, 30)); st['until'] = f + hold; st['next'] = f + hold + (rnd.choice((4, 8, 15, 30, 60)) if rnd.random() < .97 else rnd.choice((300, 700, 2100)))
            if f < st['until']: held |= st['held']
            if modes and f >= st['force']: struct.pack_into('<I', mv, 0x1af108, rnd.choice(modes)); st['force'] = f + rnd.randrange(900, 5000)
        L.rc_set_pad(0, 0xffff & ~held, 255 if held & 0x10000 else 0, 255 if held & 0x20000 else 0, 128, 128)
        if f % 2 == 0: look(L, f, mode)
        if f % 5000 == 0: save(L)
        return bool(want) and all(v >= 400 for v in want.values())

    def save(L):
        cov = np.ctypeslib.as_array(L.rc_cover(), (1 << 23,)); p = ctypes.POINTER(ctypes.c_uint32)(); n = L.rc_watched(ctypes.byref(p)); inv = {v: k for k, v in WATCH.items()}
        json.dump({'frames': int(L.rc_frame_no()), 'modes': {str(k): v for k, v in mode_time.items()}, 'pictures': {k: [v[0], sorted(v[1])] for k, v in sorted(drawn.items())}, 'unknown': unknown,
                   'functions': ['%x' % (0x8c000000 + 2 * int(i)) for i in np.nonzero(cov)[0]], 'calls': [[inv.get(p[4 * i] | 0x0c000000, '%x' % p[4 * i]), '%x' % p[4 * i + 1], '%x' % p[4 * i + 2], '%x' % p[4 * i + 3]] for i in range(n)]}, open(a[0], 'w'), indent=0)

    def setup(L):
        L.rc_vram_ptr.restype = ctypes.c_void_p; L.rc_pvr_word.restype = ctypes.c_uint32; L.rc_cover.restype = ctypes.POINTER(ctypes.c_uint8); L.rc_watch.argtypes = [ctypes.c_uint32]; L.rc_watched.argtypes = [ctypes.POINTER(ctypes.POINTER(ctypes.c_uint32))]
        for x in WATCH.values(): L.rc_watch(x)
    r = boot.run(total, quiet=True, on_frame=on_frame, setup=setup, trace=0); save(r['L'])
    print('stopped:', r['what'], 'pc %x' % r['pc'], 'frames', r['frames'], 'pictures', len(drawn), 'unknown', len(unknown), 'modes', dict(mode_time))


if __name__ == '__main__': main(sys.argv[1:])
