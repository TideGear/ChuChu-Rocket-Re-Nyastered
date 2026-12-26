"""Ground truth for ChallengeSelectScreen (iPad branch, flag +0xa18): constructor 0x3aadc, init 0x39090, render 0x393a8.
state(selected, cleared mask, per-stage times, fade, game state) -> low-level draw calls (RenderTexture, RenderFilledRect, PrintString)."""
import os, struct, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hd_env
from unicorn import UC_HOOK_CODE
from unicorn.arm_const import *
env = hd_env.make(os.environ.get('HD_LANG', 'en')); o = env.o
st = {'mask': 0, 'times': [0] * 25}
def stub(uc, addr, size, user):
    a = addr & ~1
    if a == 0x37074: s = uc.reg_read(UC_ARM_REG_R0); r = (st['mask'] >> s) & 1                       # VMU::isChallengeCleared(stage)
    elif a == 0x37144: r = st['times'][uc.reg_read(UC_ARM_REG_R0)]                                     # VMU::getChallengeTime(stage)
    elif a == 0x370f0: r = 1 if (st['mask'] & 0xffffff) == 0xffffff else 0                            # VMU::isChallengeFinalAvailable
    elif a in (0x15928, 0xcff0, 0x19c94): r = 1                                                         # FI_LoadAllMap, putTextureIntoTSpace, createPlayfieldPreview
    elif a in (0xead68, 0xead6c): r = 0                                                                 # SjLj unwind register / unregister
    else: return
    uc.reg_write(UC_ARM_REG_R0, r); uc.reg_write(UC_ARM_REG_PC, uc.reg_read(UC_ARM_REG_LR))
for a in (0x37074, 0x37144, 0x370f0, 0x15928, 0xcff0, 0x19c94, 0xead68, 0xead6c): o.uc.hook_add(UC_HOOK_CODE, stub, begin=a, end=a + 2)
STATE = env.appdata + 0x668
scr = None
def build(mask=0, times=None):
    global scr
    st['mask'] = mask; st['times'] = list(times or [0] * 25)
    scr = env.alloc(0x1500); o.call(0x3aadc, scr); o.call(0x39090, scr); return scr
def render(sel=0, mask=0, times=None, fade=0.0, state=0x29):
    if scr is None or st['times'] != list(times or [0] * 25) or st['mask'] != mask: build(mask, times)
    st['mask'] = mask
    o.write(scr + 0xa24, struct.pack('<i', sel)); o.write(scr + 0xa14, struct.pack('<f', fade)); o.write(STATE, struct.pack('<i', state))
    del env.log[:]; o.call(0x393a8, scr); return list(env.log)
if __name__ == '__main__':
    for l in render(3, 0x155, [i * 7 for i in range(25)]): print(l[:7] if l[0] != 'PrintString' else l[:4] + l[8:])
