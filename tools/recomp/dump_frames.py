"""Run the recomp boot and save the TA frames, VRAM and PVR registers of chosen frames under local/recomp/frames/.
usage: dump_frames.py <frames to run> [out dir]    writes f<N>.ta (the 32-byte TA units of the frame that STARTRENDER closed), f<N>.json (registers), vram.bin, pal.bin at the end"""
import ctypes, json, os, struct, sys
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, HERE)
import boot
REGS = (0x5f8014, 0x5f8020, 0x5f802c, 0x5f8040, 0x5f8044, 0x5f8048, 0x5f804c, 0x5f8050, 0x5f8054, 0x5f805c, 0x5f8060, 0x5f8064, 0x5f8068, 0x5f806c, 0x5f8128, 0x5f8140)


def main(n, out):
    os.makedirs(out, exist_ok=True)
    seen = {'n': 0}

    def on_frame(L, mv, f):
        L.rc_frame_count.restype = ctypes.c_int
        c = L.rc_frame_count()
        while seen['n'] < c:                                   # frames closed since the last vblank (the ring keeps 4)
            i = seen['n']; seen['n'] += 1
            if c - i > 4: continue
            ln = L.rc_frame_len(i); p = L.rc_frame_data(i)
            open(os.path.join(out, 'f%04d.ta' % i), 'wb').write(ctypes.string_at(p, ln))
            json.dump({'host_frame': f, 'regs': {hex(r): L.rc_frame_reg(i & 3, k) for k, r in enumerate(REGS)}}, open(os.path.join(out, 'f%04d.json' % i), 'w'))
    r = boot.run(n, quiet=True, on_frame=on_frame)
    L = r['L']
    L.rc_vram_ptr.restype = ctypes.c_void_p; L.rc_pvr_word.restype = ctypes.c_uint32; L.rc_pvr_word.argtypes = [ctypes.c_uint32]
    open(os.path.join(out, 'vram.bin'), 'wb').write(ctypes.string_at(L.rc_vram_ptr(), 0x800000))
    open(os.path.join(out, 'pal.bin'), 'wb').write(b''.join(struct.pack('<I', L.rc_pvr_word(0x5f9000 + 4 * i)) for i in range(1024)))
    open(os.path.join(out, 'pvr.bin'), 'wb').write(b''.join(struct.pack('<I', L.rc_pvr_word(0x5f8000 + 4 * i)) for i in range(0x800)))
    print('frames saved:', len(os.listdir(out)), 'stopped:', r['what'])


if __name__ == '__main__':
    main(int(sys.argv[1]), sys.argv[2] if len(sys.argv) > 2 else os.path.join(os.path.dirname(os.path.dirname(HERE)), 'local/recomp/frames'))
