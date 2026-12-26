"""The iPad's Puzzle clear screen (HD 1.0 drawPuzzleResult 0x18724) and stage card (PuzzleStageDrawPriority 0x3c150): their drawing calls for a stage. usage: hd_puzzle_result.py [stage tutorial spare selected]"""
import os, struct, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hd_env
from ios_oracle import u2f
from unicorn import UC_HOOK_CODE
from unicorn.arm_const import *
env = hd_env.make(os.environ.get('HD_LANG', 'en')); o = env.o; calls = []; state = {'spare': 1}
def seen(uc, addr, size, user):
    r = [uc.reg_read(UC_ARM_REG_R0 + i) for i in range(4)]; sp = uc.reg_read(UC_ARM_REG_SP); st = struct.unpack('<8I', bytes(uc.mem_read(sp, 32)))
    if addr == 0x1a250: calls.append(('image', hex(r[0]), r[1], u2f(r[2]), u2f(r[3]), st[0], u2f(st[1]), st[2]))
    elif addr in FRAMES: calls.append(('frame', *[x - (1 << 32) if x >> 31 else x for x in r], st[0], st[1]))
    elif addr in PRINTS: calls.append(('print', bytes(uc.mem_read(r[0], 40)).split(b'\0')[0], u2f(r[1]), u2f(r[2]), r[3], st[0], st[1], st[2], u2f(st[3]), st[4], st[5], st[6]))
    elif addr == 0x1a514: calls.append(('button', u2f(r[0]), u2f(r[1]), bytes(uc.mem_read(r[2], 40)).split(b'\0')[0], r[3]))
    uc.reg_write(UC_ARM_REG_PC, uc.reg_read(UC_ARM_REG_LR))
def spare(uc, addr, size, user): uc.reg_write(UC_ARM_REG_R0, state['spare']); uc.reg_write(UC_ARM_REG_PC, uc.reg_read(UC_ARM_REG_LR))
FRAMES, PRINTS = {0x1a60c}, {0x1a19c}
for a in {0x1a250, 0x1a514} | FRAMES | PRINTS: o.uc.hook_add(UC_HOOK_CODE, seen, begin=a, end=a)
o.uc.hook_add(UC_HOOK_CODE, spare, begin=0x13bb8, end=0x13bb8)
def result(stage, tutorial=0, left=1, selected=0):
    o.write(o.u32(0x159d0) + 4, struct.pack('<i', stage)); o.write(o.u32(0x18cf0), bytes([tutorial])); o.write(o.u32(0x3bcbc), struct.pack('<i', selected)); state['spare'] = left
    del calls[:]; o.call(0x18724); return list(calls)
def card(stage, tutorial=0):
    o.write(o.u32(0x159d0) + 4, struct.pack('<i', stage)); o.write(o.u32(o.u32(0x3c454)), bytes([tutorial])); task = o.alloc(0x40); o.write(task + 0x2c, bytes([stage % 25 + 1, stage // 25]))
    del calls[:]; o.call(0x3c150, task); return list(calls)
if __name__ == '__main__':
    for c in result(*map(int, sys.argv[1:])) if len(sys.argv) > 1 else result(1): print(c)
    print('card')
    for c in card(*(list(map(int, sys.argv[1:3])) or [1])): print(c)
