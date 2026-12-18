"""Size of the GBA big cat: in the title demo battle, set one cat's eat count (+0x19) to 60, then read its OAM entry and affine matrix.
Big cats use the frame tables 0x08087a78 (affine, double size, 32x32 cell); normal cats 0x08087a48 (plain 32x32).
usage (system Python, has unicorn): py -3 gba_big_cat_scale.py <rom> [frame]"""
import os, sys, struct
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gba_oracle import GBA
from gba_session import run

def main(rom, at=2400):
    g = GBA(rom); run(g, 600, {420: 'A', 520: 'A'})
    while g.frame < at: g.run_frames(1, 0)
    n = g.r8(0x03001690); ids = [g.r8(0x03001610 + k) for k in range(n)]
    print('frame', g.frame, 'cats', n, 'ids', ids)
    if not n: return
    cat = 0x03001740 + 36 * ids[0]; g.uc.mem_write(cat + 0x19, bytes([60]))
    for k in range(120):
        g.run_frames(1, 0)
        if k % 20 == 0: print("f", g.frame, "count", g.r8(cat + 0x19), "table", hex(g.r32(cat + 0x10)), "x", g.r16(cat + 0xa), "y", g.r16(cat + 0xe))
        oam = bytes(g.uc.mem_read(0x07000000, 0x400))
        for i in range(128):
            a0, a1, a2 = struct.unpack_from('<3H', oam, 8 * i)
            if (a0 >> 8) & 3 == 3:
                s = (a1 >> 9) & 31; pa, pb, pc, pd = (struct.unpack_from('<h', oam, 32 * s + 6 + 8 * j)[0] for j in range(4))
                shape, size = a0 >> 14, a1 >> 14
                print('f', g.frame, 'obj', i, 'shape', shape, 'size', size, 'affine', s, 'pa pb pc pd', pa, pb, pc, pd, 'scale x', round(256 / pa, 4) if pa else None, 'y', round(256 / pd, 4) if pd else None, 'cat count', g.r8(cat + 0x19), 'table', hex(g.r32(cat + 0x10)))

if __name__ == '__main__':
    main(sys.argv[1], int(sys.argv[2]) if len(sys.argv) > 2 else 2400)
