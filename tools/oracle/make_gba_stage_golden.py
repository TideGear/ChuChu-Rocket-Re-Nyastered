"""Run the ROM's own stage-creation tools under Unicorn on random button presses and record the board after each press.
Writes local/testdata/gba_stage_golden.bin for game/tests/gba_stage_test.cpp: per case u8 kind, then per press u8 tool, button, x, y, message (255 none), sound, 216 bytes of cells.
usage: py -3.12 tools/oracle/make_gba_stage_golden.py [rom]"""
import os, random, struct, sys
from unicorn import Uc, UC_ARCH_ARM, UC_MODE_THUMB, UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_R0, UC_ARM_REG_SP
HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.join(HERE, '..', '..')
ROM = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, 'analysis', 'gba', 'ccr.gba')
WALLS, MICE, CATS, SOLUTION, ROCKETS, HATCH, PITS = range(2, 9)
TOOL = {WALLS: 0x8013708, MICE: 0x8013b48, CATS: 0x8013c08, SOLUTION: 0x8013cc8, HATCH: 0x8013d7c, PITS: 0x80141f4}
ROCKET = {0: 0x8013e30, 1: 0x801405c, 6: 0x8014128}
SETS = [(WALLS, ROCKETS, HATCH, PITS)] * 2 + [(WALLS, MICE, ROCKETS, PITS), (WALLS, MICE, CATS, ROCKETS, PITS), (WALLS, MICE, CATS, PITS), (WALLS, ROCKETS, HATCH, PITS), (WALLS, ROCKETS, HATCH, PITS), (WALLS, MICE, CATS, SOLUTION, ROCKETS, PITS)]
KEY = (1, 2, 0x200, 0x100)
uc = Uc(UC_ARCH_ARM, UC_MODE_THUMB)
for a, s in ((0x2000000, 0x40000), (0x3000000, 0x8000), (0x4000000, 0x1000), (0x5000000, 0x1000), (0x6000000, 0x20000), (0x7000000, 0x1000), (0x8000000, 0x800000)): uc.mem_map(a, s)
uc.mem_write(0x8000000, open(ROM, 'rb').read())
said = [255, 255]
def code(u, a, size, _):
    if a == 0x8024930: said[1] = u.reg_read(UC_ARM_REG_R0) & 255
    elif a == 0x80126ac: said[0] = u.reg_read(UC_ARM_REG_R0) & 255
    elif a != 0x801249c: return   # the cursor's own movement: not wanted here
    u.reg_write(UC_ARM_REG_PC, u.reg_read(UC_ARM_REG_LR) | 1)
for a in (0x8024930, 0x80126ac, 0x801249c): uc.hook_add(UC_HOOK_CODE, code, begin=a, end=a)
def call(f): uc.reg_write(UC_ARM_REG_SP, 0x3007e00); uc.reg_write(UC_ARM_REG_LR, 0x80000c1); uc.emu_start(f | 1, 0x80000c0, count=2000000)
rnd = random.Random(5); out = bytearray(); cases = 0
for kind in range(8):
    for case in range(4):
        uc.mem_write(0x3002fa0, bytes(216)); uc.mem_write(0x3002f78, bytes([kind])); uc.mem_write(0x3000600, b'\0'); call(0x8012574)
        steps = 260; out += struct.pack('<BH', kind, steps); cases += 1; stay = rnd.choice((2, 5, 12))
        for _ in range(steps):
            tool = rnd.choice(SETS[kind]) if case else rnd.choice([t for t in SETS[kind] if t != WALLS]); b = rnd.randrange(4); x, y = rnd.randrange(12 if stay > 2 else 3), rnd.randrange(9 if stay > 5 else 3)
            said[:] = 255, 255; uc.mem_write(0x3002f8c, bytes([x])); uc.mem_write(0x3002f74, bytes([y])); uc.mem_write(0x3001714, struct.pack('<H', KEY[b])); uc.mem_write(0x3001710, struct.pack('<H', KEY[b]))
            call(ROCKET.get(kind, 0x8013fc4) if tool == ROCKETS else TOOL[tool]); uc.mem_write(0x3001714, b'\0\0'); uc.mem_write(0x3001710, b'\0\0')
            if tool == WALLS: call(0x8013708)   # the button let go
            out += bytes((tool, b, x, y, *said)) + bytes(uc.mem_read(0x3002fa0, 216))
path = os.path.join(ROOT, 'local', 'testdata', 'gba_stage_golden.bin'); open(path, 'wb').write(struct.pack('<H', cases) + out); print('cases', cases, 'bytes', len(out))
