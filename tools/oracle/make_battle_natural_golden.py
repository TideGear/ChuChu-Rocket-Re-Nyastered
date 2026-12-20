"""Record whole-battle logs from the original with its own roulette selector running (no forcing) on a per-case deterministic threshold table, game time and BCD time.
The table is 128 floats from xorshift32 seeded with the case seed; game time = idx * 13 + 5; BCD time = (0x1000, 0x5000, 0x20000)[idx % 3]; battle_full_test NATURAL=1 derives the same values.
Output local/testdata/battle_natural[_team].txt. usage: make_battle_natural_golden.py [frames] [first_case] [case_count] [output] (TEAM=1 for Team Battle)."""
import sys, struct, random
sys.path.insert(0, '.')
import battle_probe as B
from battle_probe import *
from unicorn import UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R1

import os
TEAM = os.environ.get('TEAM') == '1'
frames = int(sys.argv[1]) if len(sys.argv) > 1 else 3000
first = int(sys.argv[2]) if len(sys.argv) > 2 else 0
count = int(sys.argv[3]) if len(sys.argv) > 3 else 26
import numpy as np
d = open(r'C:\Dev\ChuChu Rocket\analysis\extracted\dc_files\ENGLISH\BTSTAGE25.DAT', 'rb').read()
path = sys.argv[4] if len(sys.argv) > 4 else 'local/testdata/battle_natural%s.txt' % ('_team' if TEAM else '')
out = open(path, 'w' if first == 0 else 'a')
rl = []
def selector(uc, addr, size, data):
    if addr == BASE + 0x3c368 - G:  # common epilogue after mov r0,r4
        rl[-1].append(uc.reg_read(UC_ARM_REG_R0))
        return
    player = uc.reg_read(UC_ARM_REG_R0)
    assert uc.reg_read(UC_ARM_REG_R1) == 0xffffffff
    rank = o.u32(arr + 16 + 4 * player)
    bcd, gt = struct.unpack('<II', o.read(BASE + 0x17b600 - G, 8))
    threshold = o.u32(BASE + 0x184cac - G + 4 * (gt & 127))
    rl.append([B.frame_no[0], player, rank, bcd, gt, threshold])
for ga in (0x3c2bc, 0x3c368):
    o.uc.hook_add(UC_HOOK_CODE, selector, begin=BASE + ga - G, end=BASE + ga - G)
pa = (lit(0x3d3d8) + 0x3d366 + lit(0x3d3dc) - G) & 0xffffffff
cases = [(i, 1000 + i * 17, True) for i in range(25)] + [(5, 2024, False)]
for idx, seed, use_arrows in cases[first:first + count]:
    tiles, walls = ascii_stage(d[idx * 477:idx * 477 + 475])
    B.spawns.clear(); rl.clear(); setup_battle(tiles, walls, seed, 0xd, 1) if TEAM else setup_battle(tiles, walls, seed)
    mode, game_type = gcall(0x2bc64), gcall(0x2ed3c)
    assert (mode, game_type) == ((13, 1) if TEAM else (12, 0))
    gcall(0x3d2bc)                                              # SC_InitScoreBoard
    # RL_StartRoulette4Manager (0x3cd90), without consuming its 128 RNG draws.
    o.write(BASE + 0x184c8c - G, struct.pack('<8i', 0, 0, -1, -1, -1, 0, 0, 0))
    o.write(BASE + 0x17518c - G, struct.pack('<I', 0))
    o.write(BASE + 0x17b604 - G, struct.pack('<I', idx * 13 + 5)); o.write(BASE + 0x17b600 - G, struct.pack('<I', (0x1000, 0x5000, 0x20000)[idx % 3]))   # game time and BCD time = 0, as battle_full_test GT=0 assumes
    x = seed & 0xffffffff or 1; tab = []
    for _ in range(128):
        x ^= (x << 13) & 0xffffffff; x ^= x >> 17; x ^= (x << 5) & 0xffffffff; tab.append(float(np.float32((x >> 8) / 16777216.0)))
    o.write(BASE + 0x184cac - G, struct.pack('<128f', *tab))   # the roulette threshold table
    arr = o.u32(BASE + pa)
    sc = []; prev = None
    rng = random.Random(seed); placements = []
    if use_arrows:
        for f in range(10, frames, 40):
            placements.append((f, rng.randrange(4), rng.randrange(12), rng.randrange(9), rng.randrange(4)))
    pend = {p[0]: p for p in placements}
    pt = o.heap_ptr; o.heap_ptr += 16
    for f in range(1, frames + 1):
        B.frame_no[0] = f
        if f in pend:
            _, pl, x, y, dd = pend[f]; o.write(pt, struct.pack('<hh', x, y)); gcall(0x286ac, pl, pt, dd)
        step('SmpColLoopInit', 0x2993c); step('SmpTskExeServer', 0x3da60); step('SmpColAnalyze', 0x29b1c)
        s = tuple(struct.unpack('<4i', o.read(arr, 16)))
        if s != prev: sc.append((f,) + s); prev = s
    ev = []
    for s in B.spawns:
        if not ev or ev[-1] != s: ev.append(s)
    r = [row[0] for row in rl]
    out.write('CASE %d %d %d %d %d %d %d %d %d\n' % (idx, seed, frames, len(sc), len(r), len(ev), len(placements), mode, game_type))
    for x in placements: out.write('A %d %d %d %d %d\n' % x)
    for x in sc: out.write('SC %d %d %d %d %d\n' % x)
    for row in rl: out.write('RL %d %d %d %d %d %d %d\n' % tuple(row))
    for s in ev: out.write('S %d %s %d %d %d %d\n' % s)
    out.flush()
    print('natural case', idx, seed, 'score changes', len(sc), 'roulette', r[:5], 'final', sc[-1] if sc else None, flush=True)
out.close()
