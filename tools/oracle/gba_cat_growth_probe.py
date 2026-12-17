"""How often GBA cats grow and leave in a real battle: runs the title demo (4 GBA CPUs) on the ROM and watches the cat eat counter.
Hooks: 0x080031a0 (count +1 written, cat record +0x19), 0x080031ba (SE 0x2a: crossed 50), 0x08004698 (cat leaves: count over 99, or a rocket).
usage (system Python, has unicorn): py -3 gba_cat_growth_probe.py <rom> <frames>"""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gba_oracle import GBA
from gba_session import run
from unicorn import UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R4

def main(rom, frames):
    g = GBA(rom); st = {'eats': 0, 'plus50': 0, 'grew': 0, 'leaves': 0, 'leavesOver99': 0, 'maxCount': 0, 'mode': set()}
    def eat(uc, a, s, d):
        r4 = uc.reg_read(UC_ARM_REG_R4); c = uc.mem_read(r4 + 0x19, 1)[0]; f = uc.mem_read(r4 + 3, 1)[0]
        st['eats'] += 1; st['plus50'] += 1 if f & 0x40 else 0; st['mode'].add(uc.mem_read(0x03002990, 1)[0])
    def after(uc, a, s, d): st['maxCount'] = max(st['maxCount'], uc.mem_read(uc.reg_read(UC_ARM_REG_R4) + 0x19, 1)[0])
    def grew(uc, a, s, d): st['grew'] += 1
    def leave(uc, a, s, d):
        c = uc.mem_read(uc.reg_read(UC_ARM_REG_R0) + 0x19, 1)[0]; st['leaves'] += 1; st['leavesOver99'] += 1 if c > 99 else 0
    g.uc.hook_add(UC_HOOK_CODE, eat, begin=0x0800319c, end=0x0800319c)
    g.uc.hook_add(UC_HOOK_CODE, after, begin=0x080031b0, end=0x080031b0)
    g.uc.hook_add(UC_HOOK_CODE, grew, begin=0x080031ba, end=0x080031ba)
    g.uc.hook_add(UC_HOOK_CODE, leave, begin=0x08004698, end=0x08004698)
    run(g, 600, {420: 'A', 520: 'A'})
    while g.frame < frames: g.run_frames(min(60, frames - g.frame), 0)
    st['mode'] = sorted(st['mode']); print('frames', g.frame, st)

if __name__ == '__main__':
    main(sys.argv[1], int(sys.argv[2]))
