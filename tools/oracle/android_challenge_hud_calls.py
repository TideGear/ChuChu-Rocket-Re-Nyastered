"""Record the draw calls of Android 1.15's Challenge HUD render node (ChallengeGameScreen::render registers it with
Render::addRendernodeFixed in state 0x40; node at 0x2fe58, the counterpart of HD 1.0's renderChallengeHud).
The phone layout is device_type 0 with device_data = dataPhone (Core::settingsInit 0x1bd08); type 3 is dataA800.
usage: android_challenge_hud_calls.py <libccrjni.so> [type mice cat0 cat1 team0 team1 device]
Prints one line per Render::drawImage call: kind id frame x y [scale alpha]."""
from pathlib import Path
import struct, sys
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
from ccr_oracle import BASE, HEAP, Oracle, u2f
from extract_android import elf_symbols
from unicorn import UC_HOOK_CODE
from unicorn.arm_const import *

NODE = 0x2fe58
GOT = 0x69498


def run(path, ctype=0, mice=0, cat=(0, 0), team=(0, 0), device=0):
    o = Oracle(str(path))
    syms, _ = elf_symbols(o.d)
    A = lambda n: BASE + (syms[n][0] & ~1)
    slot = lambda off: o.u32(BASE + GOT + off)
    o.write(slot(0x520), struct.pack('<I', A('dataA800' if device == 3 else 'dataPhone') | 0))   # Core::device_data
    o.write(slot(0x56c), struct.pack('<i', device))                                               # Core::device_type
    calls = []
    hooks = {A('_ZN6Render9drawImageEiiff'): 'img', A('_ZN6Render9drawImageEiiffif'): 'imgsa',
             A('_Z16GetChallengeTypev'): 'type', A('_Z22getChallengeMouseCountv'): 'mice',
             A('_Z20getChallengeCatScorei'): 'cat', A('_Z21getChallengeTeamScorei'): 'team'}

    def hook(uc, addr, size, data):
        kind = hooks[addr]
        r = [uc.reg_read(x) for x in (UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3)]
        sp = uc.reg_read(UC_ARM_REG_SP)
        ret = 0
        if kind == 'img':
            calls.append('img %d %d %.2f %.2f' % (r[0], r[1], u2f(r[2]), u2f(r[3])))
        elif kind == 'imgsa':
            flags, scale = struct.unpack('<iI', o.read(sp, 8))   # drawImage(int id, int frame, float x, float y, int flags, float scale)
            calls.append('img %d %d %.2f %.2f %d %.3f' % (r[0], r[1], u2f(r[2]), u2f(r[3]), flags, u2f(scale)))
        elif kind == 'type':
            ret = ctype
        elif kind == 'mice':
            ret = mice
        elif kind == 'cat':
            ret = cat[r[0] & 1]
        elif kind == 'team':
            ret = team[r[0] & 1]
        uc.reg_write(UC_ARM_REG_R0, ret)
        uc.reg_write(UC_ARM_REG_PC, uc.reg_read(UC_ARM_REG_LR))

    for a in hooks:
        o.uc.hook_add(UC_HOOK_CODE, hook, begin=a, end=a)
    try:
        o.call(NODE, 0, 0)
    except Exception:
        print('fault pc', hex(o.uc.reg_read(UC_ARM_REG_PC) - BASE), calls[-3:])
        raise
    return calls


if __name__ == '__main__':
    a = [int(x) for x in sys.argv[2:]]
    ctype, mice, c0, c1, t0, t1, dev = (a + [0, 0, 0, 0, 0, 0, 0][len(a):])[:7]
    for c in run(Path(sys.argv[1]), ctype, mice, (c0, c1), (t0, t1), dev):
        print(c)
