"""Record the drawing calls of Android 1.15's Puzzle stage card (PuzzleStageDrawPriority 0x269fc) and clear screen (0x242cc) on the phone layout.
usage: android_puzzle_screens.py <libccrjni.so 1.15> [stage group selected left]   (group 4 = the tutorial)"""
from pathlib import Path
import struct, sys
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
from ccr_oracle import BASE, HEAP, Oracle, u2f
from extract_android import elf_symbols
from unicorn import UC_HOOK_CODE
from unicorn.arm_const import *
GOT = 0x69498


def run(path, fn, stage, group, selected=0, left=1, wide=False):
    o = Oracle(str(path)); syms, _ = elf_symbols(o.d); slot = lambda off: o.u32(BASE + GOT + off)
    o.write(slot(0x520), struct.pack('<I', BASE + syms['dataPhone'][0])); o.write(slot(0x56c), struct.pack('<i', 0))
    app = HEAP + 0x2000; o.write(slot(0x31c), struct.pack('<I', app)); o.write(app + 0x6c84, struct.pack('<i', 5 if wide else 0))
    # every image slot gets the same table of 40 empty frames (the original moves each digit by half its width)
    table = HEAP + 0x20000; o.write(table, struct.pack('<I', 40) + (bytes(0x10) + struct.pack('<2h', 28, 28) + bytes(16)) * 40)
    texture = HEAP + 0x21000; o.write(texture + 0x28, struct.pack('<I', table))
    o.write(app + 0x6000, struct.pack('<I', texture) * 0x320)
    o.write(app + 0x6c84, struct.pack('<i', 5 if wide else 0))
    calls = []; hooks = {}
    for name, value in syms.items():
        if name.startswith(('_ZN6Render', 'BHLib_', '_Z13RemainCurrsor', '_Z14GA_GetStageLev', '_Z14GA_GetStageNum', '_Z17GA_GetStageNumber', '_Z18getPuzzleLevelName', '_Z21FI_getPuzzleStageName', '_ZN5Input7getData', '_ZN7AppData')): hooks[BASE + (value[0] & ~1)] = name

    def hook(uc, addr, size, data):
        n = hooks.get(addr)
        if not n: return
        r = [uc.reg_read(x) for x in (UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3)]; st = struct.unpack('<7I', o.read(uc.reg_read(UC_ARM_REG_SP), 28)); ret = 0
        if 'drawImage' in n: calls.append(('image', hex(r[0]), r[1], round(u2f(r[2]), 2), round(u2f(r[3]), 2), n[21:], st[0], round(u2f(st[1]), 3)))
        elif 'drawFrame' in n: calls.append(('frame', *r, st[0], st[1]))
        elif 'printString' in n: calls.append(('print', u2f(r[1]), u2f(r[2]), r[3], st[:3], round(u2f(st[3]), 3), st[4:]))
        elif 'drawButton' in n: calls.append(('button', u2f(r[0]), u2f(r[1]), hex(r[2]), r[3]))
        elif 'RemainCurrsor' in n: ret = left
        elif 'StageLev' in n: ret = group
        elif 'StageNum' in n: ret = stage
        elif 'getAlphaRect' in n: ret = 0xc0
        elif 'getData' in n: ret = selected
        elif 'LevelName' in n or 'StageName' in n: ret = HEAP + 0x30000
        elif n.startswith('BHLib') and 'FilledRect' not in n: calls.append((n,))
        uc.reg_write(UC_ARM_REG_R0, ret); uc.reg_write(UC_ARM_REG_PC, uc.reg_read(UC_ARM_REG_LR))
    for a in hooks: o.uc.hook_add(UC_HOOK_CODE, hook, begin=a, end=a)
    task = HEAP + 0x31000; o.write(task + 0x2c, bytes([stage % 25 + 1, group]))
    try: o.call(fn, task)
    except Exception as e: calls.append(('fault', hex(o.uc.reg_read(UC_ARM_REG_PC) - BASE)))
    return calls


if __name__ == '__main__':
    v = [int(x) for x in sys.argv[2:]] + [1, 0, 0, 1][len(sys.argv) - 2:]
    for title, fn in (('card', 0x269fc), ('clear', 0x242cc)):
        print(title)
        for c in run(Path(sys.argv[1]), fn, *v): print(' ', c)
