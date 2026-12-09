#!/usr/bin/env python3
"""ctypes wrapper for the GPU TA renderer (tools/recomp/gpu/rc_gpu.c, built by `rcbackend.py gpu`) and a per-frame comparison with the CPU reference.

usage: gpu_render.py <dump dir> [<dump dir> ...]     (dirs written by `shots.py --dump`: f0000.ta, vram.bin, pal.bin, pvr.bin)
Prints the mean and largest difference between the GPU frame and ta_render.py's, and the 8x8 blocks over 8 levels; writes gpu.png / cpu.png / diff.png in each dir."""
import ctypes, os, sys, time
import numpy as np
from PIL import Image
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, HERE)
import ta_render
DLL = os.path.join(os.path.dirname(os.path.dirname(HERE)), 'local/recomp/build/rc_gpu.dll')

def load(visible=0):
    L = ctypes.CDLL(DLL)
    L.rc_gpu_init.argtypes = [ctypes.c_int]; L.rc_gpu_init.restype = ctypes.c_int
    L.rc_gpu_render.argtypes = [ctypes.c_char_p, ctypes.c_size_t, ctypes.c_char_p, ctypes.c_void_p, ctypes.c_int, ctypes.c_void_p]; L.rc_gpu_render.restype = ctypes.c_int
    if not L.rc_gpu_init(visible): raise SystemExit('rc_gpu_init failed')
    return L

def render(L, ta, vram, pal, pm):
    out = np.zeros((480, 640, 3), np.uint8); pal = np.ascontiguousarray(pal, dtype='<u4')
    L.rc_gpu_render(ta, len(ta), vram, pal.ctypes.data, pm, out.ctypes.data)
    return out

def main(dirs):
    L = load()
    for d in dirs:
        ta, vram, pal, pm = ta_render.load_frame(d, 0)
        t = time.time(); g = render(L, ta, vram, pal, pm); tg = time.time() - t
        t = time.time(); c = ta_render.render(ta, vram, pal, pm); tc = time.time() - t
        e = np.abs(g.astype(int) - c.astype(int)); m = e.max(axis=2)
        blocks = int(sum((m[y:y + 8, x:x + 8] > 8).any() for y in range(0, 480, 8) for x in range(0, 640, 8)))
        print('%s: mean %.3f max %d, px>8: %d, 8x8 blocks over 8 levels: %d of 4800  (gpu %.3f s, cpu %.1f s)' % (d, e.mean(), m.max(), int((m > 8).sum()), blocks, tg, tc))
        Image.fromarray(g).save(os.path.join(d, 'gpu.png')); Image.fromarray(c).save(os.path.join(d, 'cpu.png')); Image.fromarray(np.clip(m * 4, 0, 255).astype(np.uint8)).save(os.path.join(d, 'diff.png'))

if __name__ == '__main__':
    main(sys.argv[1:])
