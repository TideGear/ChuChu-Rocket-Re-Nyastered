"""Run the recomp boot and render chosen host frames with ta_render.py while they are live (VRAM changes between screens).
usage: shots.py <total frames> <out dir> [--every N] [--at f1,f2,..] [--press START@120-130,A@200-205,2.A@210-215]   (2. to 4.: the pad in that port, which is then plugged in from the start)
Writes <out>/s<frame>.png (the newest completed TA frame at that vblank), and prints one line per shot."""
import ctypes, os, sys
import numpy as np
from PIL import Image
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, HERE)
import boot, ta_render
BTN = {'C': 0x1, 'B': 0x2, 'A': 0x4, 'START': 0x8, 'UP': 0x10, 'DOWN': 0x20, 'LEFT': 0x40, 'RIGHT': 0x80, 'Y': 0x200, 'X': 0x400, 'L': 0x10000, 'R': 0x20000}   # L / R are the analog triggers


def main(a):
    a_ = a
    get = lambda k, d: a[a.index(k) + 1] if k in a else d
    total = int(a[0]); out = a[1]; os.makedirs(out, exist_ok=True)
    every = int(get('--every', '0')); at = {int(x) for x in get('--at', '').split(',') if x}
    presses = []
    for s in get('--press', '').split(','):
        if s: k, r = s.split('@'); lo, hi = (r.split('-') + [r])[:2]; pad, k = (int(k[0]) - 1, k[2:]) if k[1:2] == '.' else (0, k); presses.append((pad, BTN[k.upper()], int(lo), int(hi)))
    st = {'last': -1}

    def on_frame(L, mv, f):
        for pad in {0} | {q[0] for q in presses}:
            held = 0
            for p, b, lo, hi in presses:
                if p == pad and lo <= f <= hi: held |= b
            L.rc_set_pad(pad, 0xffff & ~held, 255 if held & 0x10000 else 0, 255 if held & 0x20000 else 0, 128, 128)
        c = L.rc_frame_count()
        if c == st['last'] or not ((every and f % every == 0) or f in at): return
        if c == 0: return
        st['last'] = c; i = c - 1
        ln = L.rc_frame_len(i & 3); ta = ctypes.string_at(L.rc_frame_data(i & 3), ln)
        vram = ctypes.string_at(L.rc_vram_ptr(), 0x800000)
        pal = np.array([L.rc_pvr_word(0x5f9000 + 4 * k) for k in range(1024)], dtype=np.uint32)
        pm = L.rc_pvr_word(0x5f8108) & 3
        if '--dump' in a_:                                       # ta_render.load_frame layout: f0000.ta, vram.bin, pal.bin, pvr.bin (regs 0x5f8000..)
            d = os.path.join(out, 'dump%04d' % f); os.makedirs(d, exist_ok=True)
            open(os.path.join(d, 'f0000.ta'), 'wb').write(ta); open(os.path.join(d, 'vram.bin'), 'wb').write(vram); open(os.path.join(d, 'pal.bin'), 'wb').write(pal.tobytes())
            open(os.path.join(d, 'pvr.bin'), 'wb').write(np.array([L.rc_pvr_word(0x5f8000 + 4 * k) for k in range(2048)], dtype=np.uint32).tobytes())
        img = ta_render.render(ta, vram, pal, pm)
        Image.fromarray(img).save(os.path.join(out, 's%04d.png' % f))
        print('shot host frame %d: TA frame %d, %d units, mean %.1f' % (f, i, ln // 32, img.mean()), flush=True)
    r = boot.run(total, quiet=True, on_frame=on_frame, setup=lambda L: (setattr(L.rc_vram_ptr, 'restype', ctypes.c_void_p), setattr(L.rc_pvr_word, 'restype', ctypes.c_uint32), setattr(L.rc_pvr_word, 'argtypes', [ctypes.c_uint32]), setattr(L.rc_frame_count, 'restype', ctypes.c_int), setattr(L.rc_set_pad, 'argtypes', [ctypes.c_int] + [ctypes.c_uint32] * 5)))
    print('stopped:', r['what'], 'frames', r['frames']); print({k: (v if k != 'ram' else '...') for k, v in r.items() if k not in ('what', 'frames')})


if __name__ == '__main__':
    main(sys.argv[1:])
