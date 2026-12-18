"""Whole-battle numbers of the GBA CPU on the real ROM: runs the title demo battle (4 GBA CPUs) and records, every 600 frames,
the stage byte 0x03000210, the timer 0x03002DB8, each player's score (0x03002C10 + 20p) and arrows placed (writes of a direction byte to
the arrow slots +7/+11/+15 of the same record), plus the CPU types (0x03002C90 + 3p). For comparison with the port's GBA CPU on the same board.
usage (system Python, has unicorn): py -3 gba_battle_stats.py <rom> <frames>"""
import os, sys, struct
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gba_oracle import GBA
from gba_session import run
from unicorn import UC_HOOK_MEM_WRITE

def main(rom, frames):
    g = GBA(rom); placed = [0, 0, 0, 0]
    def w(uc, access, addr, size, value, ud):
        off = addr - 0x03002C10; p, k = off // 20, off % 20
        if p < 4 and k in (7, 11, 15) and size == 1 and value & 0xff: placed[p] += 1
    g.uc.hook_add(UC_HOOK_MEM_WRITE, w, begin=0x03002C10, end=0x03002C10 + 80)
    run(g, 600, {420: 'A', 520: 'A'})
    while g.frame < frames:
        g.run_frames(min(600, frames - g.frame), 0)
        sc = [struct.unpack('<h', bytes(g.uc.mem_read(0x03002C10 + 20 * p, 2)))[0] for p in range(4)]
        types = [g.r8(0x03002C90 + 3 * p) for p in range(4)]
        print('frame', g.frame, 'stage', g.r8(0x03000210), 'mode', g.r8(0x03002990), 'timer', g.r16(0x03002DB8), 'types', types, 'scores', sc, 'placed', list(placed))

if __name__ == '__main__':
    main(sys.argv[1], int(sys.argv[2]))
