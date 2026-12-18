"""Record a whole GBA 4P/Team battle for the lockstep test of the port's GBA CPU (game/tests/gba_cpu_lockstep.cpp).
At every entry of the per-frame CPU step 0x08008FDC it snapshots the CPU's inputs and the whole CPU state; during the frame it records the
LCG state at each CPU task entry (0x0800ACE8, r0 = the CPU's cursor object, player id at +3) and every arrow placed (0x08004EF0).
One fixed-size binary record per frame (layout below, little endian):
  u32 frame | field 567 (0x030029A0) | arr 80 (0x03002C10) | cursor bytes 8 (0x03002C68) | mode (0x03002990) | event (0x03002CC4) | u32 lcg (0x030001F8)
  | u8 ncats, 128 x (u16 px, u16 py) | u8 nmice, 128 x (u16 px, u16 py, u8 type)   (lists at 0x03001610, counts 0x03001690 / 0x03001694)
  | records 64 (0x03000220) | phase (0x03000274) | qn (0x03000260) | queue 12 (0x03000268) | heat, tabA, tabB, seed 4 x 216 (0x03000278, 0x03000350, 0x03000428, 0x03002DE0)
  | scan 8 (0x03000500) | rank 4 (0x03000508) | order 4 (0x0300050C) | types 12 (0x03002C90) | 4 x 36 cursor objects (0 when not known yet)
  | u8 ntasks, 4 x (u8 player, u32 lcg, i16 own score at the task entry) | u8 nplaced, 8 x (u8 player, u8 x, u8 y, u8 dir)   (tasks and placements of the frame that follows the snapshot)
usage (system Python, has unicorn): py -3 gba_cpu_lockstep.py 4p|team <seed> <out.bin> [frames]"""
import os, sys, struct
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gba_session import boot_to_menu, run
from unicorn import UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R1

def main(mode, seed, out, frames):
    g = boot_to_menu()
    if seed: g.uc.mem_write(0x030001F8, struct.pack('<I', seed & 0xffffffff))
    run(g, 60, {0: 'D'} if mode == 'team' else {}); run(g, 60, {0: 'A'}); run(g, 60, {}); run(g, 60, {0: 'A'})
    m = lambda a, n: bytes(g.uc.mem_read(a, n))
    sprites = {}; state = {'snap': None, 'tasks': [], 'placed': []}; f = open(out, 'wb'); count = [0]
    def flush():
        if state['snap'] is None: return
        t = state['tasks'][:4]; p = state['placed'][:8]
        f.write(state['snap'] + bytes([len(t)]) + b''.join(struct.pack('<BIH', a, b, c) for a, b, c in t) + b'\0' * 7 * (4 - len(t))
                + bytes([len(p)]) + b''.join(bytes(x) for x in p) + b'\0' * 4 * (8 - len(p)))
        count[0] += 1
    def step(uc, addr, size, ud):
        flush()
        nc = g.r8(0x03001690); nm = g.r8(0x03001694); ids = m(0x03001610, 0x80)
        obj = lambda i: (g.r16(0x03001740 + 36 * i + 0xA), g.r16(0x03001740 + 36 * i + 0xE), g.r8(0x03001740 + 36 * i + 0x1B))
        cats = [obj(ids[k]) for k in range(min(nc, 128))]; mice = [obj(ids[0x80 - nm + k]) for k in range(min(nm, 128))]
        s = struct.pack('<I', g.frame) + m(0x030029A0, 567) + m(0x03002C10, 80) + m(0x03002C68, 8) + bytes([g.r8(0x03002990), g.r8(0x03002CC4)]) + struct.pack('<I', g.r32(0x030001F8))
        s += bytes([len(cats)]) + b''.join(struct.pack('<HH', a, b) for a, b, _ in cats) + b'\0' * 4 * (128 - len(cats))
        s += bytes([len(mice)]) + b''.join(struct.pack('<HHB', a, b, c) for a, b, c in mice) + b'\0' * 5 * (128 - len(mice))
        s += m(0x03000220, 64) + bytes([g.r8(0x03000274), g.r8(0x03000260)]) + m(0x03000268, 12) + m(0x03000278, 216) + m(0x03000350, 216) + m(0x03000428, 216) + m(0x03002DE0, 216)
        s += m(0x03000500, 8) + m(0x03000508, 4) + m(0x0300050C, 4) + m(0x03002C90, 12)
        s += b''.join(m(sprites[p], 36) if p in sprites else b'\0' * 36 for p in range(4))
        state['snap'] = s; state['tasks'] = []; state['placed'] = []
    def task(uc, addr, size, ud):
        r0 = uc.reg_read(UC_ARM_REG_R0); p = g.r8(r0 + 3) & 3; sprites[p] = r0; state['tasks'].append((p, g.r32(0x030001F8), g.r16(0x03002C10 + 20 * p)))
    def arrow(uc, addr, size, ud):
        r0 = uc.reg_read(UC_ARM_REG_R0)
        state['placed'].append((g.r8(r0 + 3) & 3, (g.r16(r0 + 8) - 2) >> 1 & 0xff, (g.r16(r0 + 0xC) - 2) >> 1 & 0xff, uc.reg_read(UC_ARM_REG_R1) & 0xff))
    g.uc.hook_add(UC_HOOK_CODE, step, begin=0x08008FDC, end=0x08008FDC)
    g.uc.hook_add(UC_HOOK_CODE, task, begin=0x0800ACE8, end=0x0800ACE8)
    g.uc.hook_add(UC_HOOK_CODE, arrow, begin=0x08004EF0, end=0x08004EF0)
    g.run_frames(frames, 0); flush(); f.close()
    print('records', count[0], '->', out)

if __name__ == '__main__':
    main(sys.argv[1], int(sys.argv[2], 0), sys.argv[3], int(sys.argv[4]) if len(sys.argv) > 4 else 8400)
