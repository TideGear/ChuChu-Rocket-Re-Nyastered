#!/usr/bin/env python3
"""Compare the translated game's frames with Flycast captures (headless, no BIOS needed for the compare itself).

usage: fly_compare.py <flycast bmp prefix> <flycast frames a,b,c> <recomp first frame> <recomp last frame> <out dir> [--press START@720-730,START@900-910] [--gpu] [--region x0,y0,x1,y1]

For every Flycast frame the recomp frame (within the window) with the smallest mean absolute RGB error is chosen: both games run their own
frame counters, so the same animation phase is found by search, not by frame number. The report lists the whole-frame mean error and the
per-8x8-block largest differences; the best pair and the difference image are written to <out dir>. RC_BIOS / RC_VMU as for shots.py."""
import ctypes, os, sys
import numpy as np
from PIL import Image
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import boot, ta_render
from shots import BTN


def main(a):
    prefix, fframes, lo, hi, out = a[0], [int(x) for x in a[1].split(',')], int(a[2]), int(a[3]), a[4]
    press = a[a.index('--press') + 1] if '--press' in a else ''
    os.makedirs(out, exist_ok=True)
    presses = []
    for s in press.split(','):
        if s: k, r = s.split('@'); l, h = (r.split('-') + [r])[:2]; presses.append((BTN[k.upper()], int(l), int(h)))
    GPU = None
    if '--gpu' in a:                                                     # the GPU renderer (rc_gpu.dll, matches ta_render.py) is 100x faster: wide frame windows
        import gpu_render; GPU = gpu_render.load()
    reg = [int(x) for x in a[a.index('--region') + 1].split(',')] if '--region' in a else None      # x0,y0,x1,y1: only this part of the frame is compared (dynamic scenes: compare one element)
    crop = (lambda im: im[reg[1]:reg[3], reg[0]:reg[2]]) if reg else (lambda im: im)
    fly = {f: crop(np.asarray(Image.open('%s%05d.bmp' % (prefix, f)).convert('RGB'), dtype=np.int16)) for f in fframes}
    frames = {}; st = {'last': -1}

    def on_frame(L, mv, f):
        held = 0
        for b, l, h in presses:
            if l <= f <= h: held |= b
        L.rc_set_pad(0, 0xffff & ~held, 0, 0, 128, 128)
        c = L.rc_frame_count()
        if not (lo <= f <= hi) or c == st['last'] or c == 0: return
        st['last'] = c; i = c - 1
        ta = ctypes.string_at(L.rc_frame_data(i & 3), L.rc_frame_len(i & 3))
        vram = ctypes.string_at(L.rc_vram_ptr(), 0x800000)
        pal = np.array([L.rc_pvr_word(0x5f9000 + 4 * k) for k in range(1024)], dtype=np.uint32)
        pm = L.rc_pvr_word(0x5f8108) & 3
        frames[f] = crop((gpu_render.render(GPU, ta, vram, pal, pm) if GPU else ta_render.render(ta, vram, pal, pm)).astype(np.int16)).copy()
    boot.run(hi + 1, quiet=True, on_frame=on_frame, setup=lambda L: (setattr(L.rc_vram_ptr, 'restype', ctypes.c_void_p), setattr(L.rc_pvr_word, 'restype', ctypes.c_uint32), setattr(L.rc_pvr_word, 'argtypes', [ctypes.c_uint32]), setattr(L.rc_frame_count, 'restype', ctypes.c_int), setattr(L.rc_frame_data, 'restype', ctypes.c_void_p), setattr(L.rc_set_pad, 'argtypes', [ctypes.c_int] + [ctypes.c_uint32] * 5)))
    print('rendered %d recomp frames' % len(frames))
    for f, fi in fly.items():
        best = min(frames.items(), key=lambda kv: np.abs(kv[1] - fi).mean())
        d = np.abs(best[1] - fi); hh, ww = d.shape[0] // 8 * 8, d.shape[1] // 8 * 8; blk = d[:hh, :ww].reshape(hh // 8, 8, ww // 8, 8, 3).max(axis=(1, 3, 4))
        print('flycast %d <- recomp %d: mean abs error %.3f, max %d, blocks with a difference over 8 levels: %d of %d%s' % (f, best[0], d.mean(), d.max(), int((blk > 8).sum()), blk.size, ' (region %s)' % reg if reg else ''))
        Image.fromarray(np.clip(d * 4, 0, 255).astype(np.uint8)).save(os.path.join(out, 'diff_%05d.png' % f))
        Image.fromarray(best[1].astype(np.uint8)).save(os.path.join(out, 'recomp_%05d.png' % f)); Image.fromarray(fi.astype(np.uint8)).save(os.path.join(out, 'fly_%05d.png' % f))


if __name__ == '__main__':
    main(sys.argv[1:])
