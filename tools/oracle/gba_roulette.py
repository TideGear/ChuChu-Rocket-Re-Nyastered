"""GBA battle roulette in the title demo (CPU battles; no link cable or menu route needed): passes the language screen, waits for the demo and logs the event handler.
The handler is the task function 0x08007838 (called through a pointer from the task loop, return address 0x0800096A); its record was 0x03001AA0 in the first run:
+0x19 = event index, +0x1a = countdown. usage (system Python, has unicorn): py -3 gba_roulette.py <rom> [frames] [forced index 0..11] [png prefix]"""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gba_oracle import GBA
from gba_session import run
from unicorn import UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R1
HANDLERS = (0x0800796C, 0x080079B4, 0x080079D0, 0x080079E4, 0x080079F8, 0x08007A60, 0x08007ADC, 0x08007AF8, 0x08007B34, 0x08007B44, 0x08007B6C, 0x08007B88)

def main(rom, frames=5100, force=None, png=None):
    g = GBA(rom); last = [None]; hits = []
    def entry(uc, addr, size, ud):
        rec = uc.reg_read(UC_ARM_REG_R0)
        if force is not None: uc.mem_write(rec + 0x19, bytes([force]))
        state = (rec, uc.mem_read(rec + 0x19, 1)[0])
        if state != last[0]: last[0] = state; print('frame %d: record 0x%08x index %d countdown %d' % (g.frame, rec, state[1], uc.mem_read(rec + 0x1a, 1)[0]), flush=True)
    cur = [None]
    def effect(uc, addr, size, ud): cur[0] = HANDLERS.index(addr); hits.append((g.frame, cur[0])); print('frame %d: effect handler %d (0x%08x)' % (g.frame, cur[0], addr), flush=True)
    def sound(uc, addr, size, ud):                        # bl 0x08024930: r0 = sound id (first argument)
        print('frame %d: handler %s sound r0=%d r1=%d' % (g.frame, cur[0], uc.reg_read(UC_ARM_REG_R0), uc.reg_read(UC_ARM_REG_R1)), flush=True)
    g.uc.hook_add(UC_HOOK_CODE, entry, begin=0x08007838, end=0x08007838)
    for h in HANDLERS: g.uc.hook_add(UC_HOOK_CODE, effect, begin=h, end=h)
    g.uc.hook_add(UC_HOOK_CODE, sound, begin=0x08024930, end=0x08024930)
    run(g, 600, {420: 'A', 520: 'A'})                      # language, then the save notice; the title demo battle starts around frame 2100
    while g.frame < frames:
        g.run_frames(min(60, frames - g.frame), 0)
        if png and g.frame >= 2460:
            from gba_render import render
            render(g).save('%s_%05d.png' % (png, g.frame))
    return hits

if __name__ == '__main__':
    v = sys.argv; main(v[1], int(v[2]) if len(v) > 2 else 5100, int(v[3]) if len(v) > 3 and v[3] != '-' else None, v[4] if len(v) > 4 else None)
