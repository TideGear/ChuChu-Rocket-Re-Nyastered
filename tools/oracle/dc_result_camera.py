"""The Dreamcast's round-result camera (task 0x8c027620) and the parade rockets (0x8c013580, 0x8c01368a), run in the user's own executable and compared with game/core/result_camera.hpp.
usage: dc_result_camera.py <RAM dump of a battle> <result_camera_test program>"""
import struct, subprocess, sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent))
from sh4 import SH4, u2f

TASK, LEADER, ROCKET, RAND = 0x8C006000, 0x8C1863CC, 0x8C006100, 0x8C0D2184   # tasks in unused RAM; 0x8c1863cc holds the camera task's address


def machine(ram):
    m = SH4(); m.ram[:] = ram
    for a in range(TASK, TASK + 0x200, 4): m.wr32(a, 0)
    m.hooks[0x8C0E784C & 0x1FFFFFFF] = m.hooks[0x8C0E768C & 0x1FFFFFFF] = m.hooks[0x8C0E7AF8 & 0x1FFFFFFF] = m.hooks[0x8C0E75A4 & 0x1FFFFFFF] = lambda m: None   # the view matrix is not part of the state
    m.hooks[0x8C013840 & 0x1FFFFFFF] = lambda m: None                                    # the parade's rockets are created below, one at a time
    return m


def point(m, a): return [u2f(m.rd32(a + 4 * i)) for i in range(3)]


def main():
    ram = Path(sys.argv[1]).read_bytes(); lines = [l.split() for l in subprocess.run([sys.argv[2], '--trace'], capture_output=True, text=True, check=True).stdout.splitlines()]
    worst = 0.0; ticks = 0
    for seed in sorted({l[1] for l in lines if l[0] == 'cam'}, key=int):
        m = machine(ram); m.wr32(RAND, int(seed)); m.wr32(0x8C22D6C0, 0); m.wr32(0x8C22D6CC, 0)
        for l in (l for l in lines if l[0] == 'cam' and l[1] == seed):
            m.call(0x8C027620, TASK); ticks += 1
            want = point(m, TASK + 20) + point(m, TASK + 44); got = [float(x) for x in l[3:9]]
            if m.rd32(TASK + 4) != int(l[2]): sys.exit('timer differs: seed %s tick %d: original %d, port %s' % (seed, ticks, m.rd32(TASK + 4), l[2]))
            worst = max(worst, max(abs(a - b) for a, b in zip(want, got)))
    m = machine(ram); m.wr32(0x8C22D6C0, 2); m.wr32(0x8C22D6CC, 1); m.call(0x8C027620, TASK); print('match over: eye %s, looks at %s' % (point(m, TASK + 20), point(m, TASK + 44)))
    m.wr32(LEADER, TASK)
    for l in (l for l in lines if l[0] == 'rocket'):
        for a in range(ROCKET, ROCKET + 0x80, 4): m.wr32(a, 0)
        m.wr32(ROCKET + 8, int(l[1])); m.hooks[0x8C01FABA & 0x1FFFFFFF] = m.hooks[0x8C016C12 & 0x1FFFFFFF] = lambda m: m.r.__setitem__(0, 0x8C006200)
        m.call(0x8C013580, ROCKET); want = point(m, ROCKET + 20) + point(m, ROCKET + 48); got = [float(x) for x in l[2:8]]
        gap = max(abs(a - b) for a, b in zip(want, got)); worst = max(worst, gap); print('rocket %s: original %s' % (l[1], ['%.3f' % v for v in want]))
    print('%d ticks, largest difference %.4f units' % (ticks, worst)); sys.exit(worst > 0.05)


if __name__ == '__main__': main()
