"""Smoke test of the GBA CPU's view during roulette events, on the real ROM in the title demo (4 CPUs).
At each run of the CPU seeding (0x08008FDC) it reads the cat list count (0x03001690), the mouse list (0x03001694, ids from 0x7F down in 0x03001610)
with each object's type (+0x1B of the 36-byte record at 0x03001740), and the kitten counter (0x03002C60 + 5); after seeding, the seed table (0x03002DE0).
usage (system Python, has unicorn): py -3 gba_cpu_event_smoke.py <rom> <frames> [forced event index; 128 = special Mouse Mania]"""
import os, sys, struct, collections
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gba_oracle import GBA
from gba_session import run
from unicorn import UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_R0

def main(rom, frames, force=None):
    g = GBA(rom); st = {'n': 0, 'kitFrames': 0, 'maxKit': 0, 'mouseTypes': collections.Counter(), 'posWithKitOnly': 0, 'catsMax': 0, 'seedMin': 0, 'seedMax': 0}
    snap = {}
    def entry(uc, addr, size, ud):
        if force is not None: uc.mem_write(uc.reg_read(UC_ARM_REG_R0) + 0x19, bytes([force & 0x7F])); uc.mem_write(0x03002CC8, bytes([force >> 7]))   # 0x80 = special Mouse Mania (index 0, flag 0x03002CC8)
    def seed_in(uc, addr, size, ud):
        m = uc.mem_read(0x03001694, 1)[0]; c = uc.mem_read(0x03001690, 1)[0]; ids = uc.mem_read(0x03001610 + 0x80 - m, m) if m else b''
        types = [uc.mem_read(0x03001740 + 36 * i + 0x1B, 1)[0] for i in ids]
        snap.update(m=m, c=c, types=types, kit=uc.mem_read(0x03002C65, 1)[0], ev=uc.mem_read(0x03002CC4, 1)[0])
    def seed_out(uc, addr, size, ud):
        if not snap or g.frame < 2100: return
        seed = struct.unpack('<108h', bytes(uc.mem_read(0x03002DE0, 216)))
        st['n'] += 1; st['mouseTypes'].update(snap['types'])
        if snap['kit']:
            st['kitFrames'] += 1; st['maxKit'] = max(st['maxKit'], snap['kit']); st['catsMax'] = max(st['catsMax'], snap['c'])
            st['seedMin'] = min(st['seedMin'], min(seed)); st['seedMax'] = max(st['seedMax'], max(seed))
            if snap['m'] == 0 and any(v > 0 for v in seed): st['posWithKitOnly'] += 1
        if 3 in snap['types']: st['golden3Frames'] = st.get('golden3Frames', 0) + 1; st['seedValues'] = sorted(set(st.get('seedValues', [])) | {v for v in seed if v > 0})[:12]
    g.uc.hook_add(UC_HOOK_CODE, entry, begin=0x08007838, end=0x08007838)
    g.uc.hook_add(UC_HOOK_CODE, seed_in, begin=0x08008FDC, end=0x08008FDC)
    g.uc.hook_add(UC_HOOK_CODE, seed_out, begin=0x080090D0, end=0x080090D0)
    run(g, 600, {420: 'A', 520: 'A'})
    while g.frame < frames: g.run_frames(min(60, frames - g.frame), 0)
    st['mouseTypes'] = dict(st['mouseTypes']); print(st)

if __name__ == '__main__':
    v = sys.argv; main(v[1], int(v[2]), int(v[3]) if len(v) > 3 else None)
