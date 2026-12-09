#!/usr/bin/env python3
"""Host loop for the recomp: runs the translated game, draws each new TA frame on the GPU (rc_gpu.dll), shows it in a window, reads the keyboard / first
game controller and paces to 60 Hz.

usage: play.py [--window] [--vmu FILE] [--frames N] [--press START@720-730,...] [--fast] [--pace] [--bios dc_boot.bin] [--shot out.png]
  default (no --window): headless; the window is created hidden, nothing is shown and no input is read, so tests never take the screen; scripted --press only.
  --window: visible window, 60 Hz pacing (unless --fast); keys: arrows D-pad, Z = A, X = B, A = X, S = Y, Enter/Space = Start, Q = L trigger, E or W = R trigger, Esc quits.
  In Puzzle the R trigger starts the mice (Start pauses); L cancels.
  --pace: the 60 Hz pacing without a window (tests).   --vmu: memory card image (128 KB, formatted on first use); default local/recomp/vmu.bin.   --bios: optional BIOS for the original ROM font.
Needs the local build: `rcbackend.py build` and `rcbackend.py gpu`, plus the disc image and flash from mkdisc.py / mkflash.py (docs/recomp.md)."""
import ctypes, os, sys, time
import numpy as np
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, HERE)
BTN = {'C': 0x1, 'B': 0x2, 'A': 0x4, 'START': 0x8, 'UP': 0x10, 'DOWN': 0x20, 'LEFT': 0x40, 'RIGHT': 0x80, 'Y': 0x200, 'X': 0x400}

def main(a):
    get = lambda k, d: a[a.index(k) + 1] if k in a else d
    window = '--window' in a; fast = '--fast' in a
    if '--vmu' in a: os.environ['RC_VMU'] = get('--vmu', '')
    if '--bios' in a: os.environ['RC_BIOS'] = get('--bios', '')
    import boot, gpu_render
    G = gpu_render.load(visible=1 if window else 0)
    G.rc_gpu_render.argtypes = [ctypes.c_void_p, ctypes.c_size_t, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_int, ctypes.c_void_p]
    G.rc_gpu_poll.argtypes = [ctypes.c_void_p]; G.rc_gpu_poll.restype = ctypes.c_int
    presses = []
    for s in get('--press', '').split(','):
        if s: k, r = s.split('@'); lo, hi = (r.split('-') + [r])[:2]; presses.append((BTN[k.upper()], int(lo), int(hi)))
    shot = get('--shot', ''); frames = int(get('--frames', '0')) or (1 << 40)
    st = {'last': -1, 'draw': 0, 't0': time.perf_counter(), 'next': time.perf_counter(), 'n0': 0, 'tt': time.perf_counter()}
    pad = (ctypes.c_uint32 * 5)(); out = np.zeros((480, 640, 3), np.uint8)

    def on_frame(L, mv, f):
        quit_ = 0
        if window:
            quit_ = G.rc_gpu_poll(ctypes.addressof(pad)); L.rc_set_pad(0, pad[0], pad[1], pad[2], pad[3], pad[4])
        else:
            held = 0
            for b, lo, hi in presses:
                if lo <= f <= hi: held |= b
            L.rc_set_pad(0, 0xffff & ~held, 0, 0, 128, 128)
        c = L.rc_frame_count()
        if c and c != st['last']:
            st['last'] = c; i = (c - 1) & 3
            pal = np.array([L.rc_pvr_word(0x5f9000 + 4 * k) for k in range(1024)], dtype='<u4')
            last = (shot and f >= frames)
            G.rc_gpu_render(L.rc_frame_data(i), L.rc_frame_len(i), L.rc_vram_ptr(), pal.ctypes.data, L.rc_pvr_word(0x5f8108) & 3, out.ctypes.data if last else None)
            if window: G.rc_gpu_present()
            st['draw'] += 1
            if last:
                from PIL import Image; Image.fromarray(out).save(shot)
        if (window or '--pace' in a) and not fast:                                                  # 60 Hz pacing on the vblank
            st['next'] += 1 / 60; d = st['next'] - time.perf_counter()
            if d > 0.002: time.sleep(d - 0.001)
            while time.perf_counter() < st['next']: pass
            if d < -0.25: st['next'] = time.perf_counter()
        if f % 300 == 0:
            n = time.perf_counter(); print('frame %d: %.1f fps, %d drawn' % (f, 300 / (n - st['tt']) if f else 0, st['draw'] - st['n0']), flush=True); st['tt'] = n; st['n0'] = st['draw']
        return quit_

    def setup(L):
        L.rc_vram_ptr.restype = ctypes.c_void_p; L.rc_frame_data.restype = ctypes.c_void_p; L.rc_frame_count.restype = ctypes.c_int; L.rc_frame_len.restype = ctypes.c_size_t
        L.rc_pvr_word.restype = ctypes.c_uint32; L.rc_pvr_word.argtypes = [ctypes.c_uint32]; L.rc_set_pad.argtypes = [ctypes.c_int] + [ctypes.c_uint32] * 5
    r = boot.run(frames, quiet=True, trace=0, on_frame=on_frame, setup=setup)
    print('stopped:', r['what'], 'frames', r['frames'])

if __name__ == '__main__':
    main(sys.argv[1:])
