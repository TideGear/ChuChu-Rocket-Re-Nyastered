"""Compare game/app/gba_sound.hpp with the GBA's own sound code, frame by frame: the 33 tone registers and both halves of the 176-sample mix.
usage: gba_sound_check.py <sound.bin> <gba_sound_dump.exe> <work folder> [frames] [song ...]"""
import os, struct, subprocess, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gba_oracle import GBA, STOPADDR
from gba_session import ROM
from unicorn.arm_const import *
INIT, MAIN, START, INFO, SONGS = 0x08024894, 0x08024920, 0x08024930, 0x03007ff0, 0x08029858


def call(g, address, r0=0):
    uc = g.uc; uc.reg_write(UC_ARM_REG_CPSR, 0x1f); uc.reg_write(UC_ARM_REG_SP, 0x03007c00); uc.reg_write(UC_ARM_REG_LR, STOPADDR); uc.reg_write(UC_ARM_REG_R0, r0)
    uc.emu_start(address | 1, 0xfffffff0, count=5_000_000)


def original(song, frames):
    g = GBA(ROM); g.run_frames(30, 0); g.uc.mem_write(0x04000060, bytes(0x22)); g.uc.mem_write(0x02000000 + 0x3f000, b'')
    call(g, INIT); g.uc.mem_write(0x04000060, bytes(0x22)); info = g.r32(INFO); out = []; call(g, START, song)
    for _ in range(frames):
        g.uc.mem_write(info + 4, b'\0'); call(g, MAIN)   # the counter at 0: the mix goes to the start of the buffer
        out.append((bytes(g.uc.mem_read(0x04000060, 0x22)), bytes(g.uc.mem_read(info + 0x350, 176)) + bytes(g.uc.mem_read(info + 0x350 + 0x630, 176))))
    return out


def main(bank, exe, work, frames=600, songs=None):
    exe = os.path.abspath(exe)
    rom = open(ROM, 'rb').read(); bad = 0
    for n in songs or range(83):
        head = struct.unpack_from('<I', rom, SONGS - 0x08000000 + 8 * n)[0] - 0x08000000
        if not rom[head]: continue
        path = os.path.join(work, 'song%d.bin' % n); r = subprocess.run([exe, bank, str(n), str(frames), path])
        if r.returncode: print(n, 'player failed', r.returncode); bad += 1; continue
        ours = open(path, 'rb').read(); size = 0x22 + 352; ref = original(n, frames); tone = mix = None; close = 0
        for f, (regs, pcm) in enumerate(ref):
            o = ours[f * size:(f + 1) * size]; mine = o[:0x22]
            used = [i for i in range(0x22) if i != 0x20 and not (0x06 <= i < 8 or i in (1, 0xa, 0xb, 0xe, 0xf, 0x11, 0x16, 0x17, 0x1a, 0x1b, 0x1e, 0x1f))]
            if tone is None and any(regs[i] != mine[i] for i in used): tone = (f, [(hex(0x60 + i), regs[i], mine[i]) for i in used if regs[i] != mine[i]][:4])
            if pcm != o[0x22:]:
                close += 1
                if mix is None: k = next(k for k in range(352) if pcm[k] != o[0x22 + k]); mix = (f, k, pcm[k], o[0x22 + k])
        ok = tone is None and mix is None; bad += not ok
        print(n, 'same' if ok else 'different', 'tone registers first differ at', tone, 'mix', mix, 'frames with a different mix', close) if not ok else print(n, 'same')
    print('songs that differ:', bad); return 1 if bad else 0


if __name__ == '__main__': sys.exit(main(sys.argv[1], sys.argv[2], sys.argv[3], int(sys.argv[4]) if len(sys.argv) > 4 else 600, [int(x) for x in sys.argv[5:]] or None))
