#!/usr/bin/env python3
"""Prove the idle-loop skip changes nothing: print an MD5 of main RAM, the registers and the TA frame stream every 100 host frames.
RAM is hashed from 0x100 (the BIOS constants block differs between a generated and a dumped seed). Run it twice, with and without RC_NO_IDLE=1 (and a separate RC_VMU file each), and diff the outputs; see docs/recomp.md."""
import ctypes, hashlib, os, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import boot
from shots import BTN

def main(a):
    frames = int(a[0]); presses = [(BTN['START'], 720, 730), (BTN['START'], 900, 910), (BTN['DOWN'], 1300, 1304), (BTN['DOWN'], 1340, 1344), (BTN['START'], 1450, 1460), (BTN['START'], 1620, 1630)]   # title, VMU, Mode Select, Puzzle, Stage Challenge A1 intro
    t0 = time.time()
    def on_frame(L, mv, f):
        held = 0
        for b, l, h in presses:
            if l <= f <= h: held |= b
        L.rc_set_pad(0, 0xffff & ~held, 0, 0, 128, 128)
        if f % 100 == 0:
            n = L.rc_frame_count(); i = (n - 1) & 3
            ta = ctypes.string_at(L.rc_frame_data(i), L.rc_frame_len(i)) if n else b''
            print('frame %5d ram %s ta %s units %d  (%.1fs)' % (f, hashlib.md5(bytes(mv)[0x100:]).hexdigest()[:16], hashlib.md5(ta).hexdigest()[:12], len(ta) // 32, time.time() - t0), flush=True)
    r = boot.run(frames, quiet=True, on_frame=on_frame, setup=lambda L: (setattr(L.rc_frame_count, 'restype', ctypes.c_int), setattr(L.rc_frame_data, 'restype', ctypes.c_void_p), setattr(L.rc_set_pad, 'argtypes', [ctypes.c_int] + [ctypes.c_uint32] * 5)))
    c = r['ctx']
    print('end: ticks %d regs %s pr %08x sr %08x  wall %.1fs' % (r['ticks'], ' '.join('%08x' % c.r[i] for i in range(16)), c.pr, c.sr, time.time() - t0))

if __name__ == '__main__':
    main(sys.argv[1:])
