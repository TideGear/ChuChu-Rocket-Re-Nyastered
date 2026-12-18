"""Whole GBA 4P/Team battles on the real ROM, for comparison with the port's GBA CPU (game/tests/gba_whole_battle.cpp).
The harness reads SIOCNT as a GBA with no cable (gba_oracle.py), so "Start Immediately" goes solo like the hardware: player 1 human (idle
here), players 2-4 CPUs of type 1 ("Weak", 0x08005604). Records each round until the result byte 0x03002994 is set: the stage byte
0x03000210, the board (0x03004BC0: "Start Immediately" draws it at random, 0x080213B4), the frames from the first timer tick to the result, final scores (0x03002C10 + 20p, team scores mirror in Team Battle),
arrows placed per player (calls of the arrow primitive 0x08004EF0, player id at r0 + 3) and the CPU types (0x03002C90 + 3p).
The seed varies the battle: the ROM's LCG (0x080054F4, state 0x030001F8) does not run in the menus, so its state at the start is what
the title demo left (0xAD09DB72 in this harness); a nonzero seed replaces it at Mode Select.
usage (system Python, has unicorn): py -3 gba_whole_battle.py 4p|team <seed> [rounds]"""
import os, sys, struct, json
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gba_session import boot_to_menu, run
from unicorn import UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_R0

def main(mode, seed, rounds):
    g = boot_to_menu()
    if seed: g.uc.mem_write(0x030001F8, struct.pack('<I', seed & 0xffffffff))
    run(g, 60, {0: 'D'} if mode == 'team' else {}); run(g, 60, {0: 'A'}); run(g, 60, {}); run(g, 60, {0: 'A'})
    placed = [0, 0, 0, 0]
    def arrow(uc, addr, size, ud): placed[g.r8(uc.reg_read(UC_ARM_REG_R0) + 3) & 3] += 1
    g.uc.hook_add(UC_HOOK_CODE, arrow, begin=0x08004EF0, end=0x08004EF0)
    for r in range(rounds):
        while g.r8(0x03002994) != 0: g.run_frames(1, 0)              # the previous result screen
        start = None; base = list(placed); last = g.r16(0x03002DB8)
        while True:
            g.run_frames(1, 0); t = g.r16(0x03002DB8)
            if start is None and t != last: start = g.frame
            last = t
            if g.r8(0x03002994) != 0: break
            if g.frame - (start or g.frame) > 60 * 400: break
        sc = [struct.unpack('<h', bytes(g.uc.mem_read(0x03002C10 + 20 * p, 2)))[0] for p in range(4)]
        print(json.dumps({'mode': mode, 'seed': seed, 'round': r, 'stage': g.r8(0x03000210), 'board': g.r8(0x03004BC0), 'frames': g.frame - (start or g.frame),
                          'types': [g.r8(0x03002C90 + 3 * p) for p in range(4)], 'scores': sc, 'placed': [placed[p] - base[p] for p in range(4)],
                          'result': g.r8(0x03002994)}), flush=True)

if __name__ == '__main__':
    main(sys.argv[1], int(sys.argv[2], 0), int(sys.argv[3]) if len(sys.argv) > 3 else 1)
