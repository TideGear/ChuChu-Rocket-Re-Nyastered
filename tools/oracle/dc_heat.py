"""Differential test of the Dreamcast heat-map builder (0x8C01EBC6 in 1ST_READ.BIN: clears the map, then for each entry of the object list 0x8C1D3A14
(24 bytes: +0 task pointer, +4 kind byte 1 cat / 2 mouse) adds -100 or the mouse value 0x8C076AD4[task +8] (1, 50, 25, 0) at the task's cell (+16, +18)
and spreads it through 0x8C01E9D0 / 0x8C01EACA), run unmodified in the SH-4 interpreter, against the port's Sim::buildHeat.
Collision words 0x8C1AE6FC (int32 per cell), heat map 0x8C1D393C (int16 per cell). Input: game/tests/heat_dc_gen.cpp. usage: dc_heat.py <cases.txt>"""
import os, sys
sys.path.insert(0, os.path.dirname(__file__))
from sh4 import SH4
root = os.path.join(os.path.dirname(__file__), '../..')
d = open(os.path.join(root, 'local/cache/assets/dreamcast/files/1ST_READ.BIN'), 'rb').read()
TASKS = 0x8c7e0000
m = SH4(); m.load(0x8C010000, d); n = bad = 0; nonzero = 0
for line in open(sys.argv[1]):
    a, b = line.split('|'); v = [int(x) for x in a.split()]; want = [int(x) for x in b.split()]
    coll = v[:108]; k = v[108]; objs = [v[109 + 4 * i:113 + 4 * i] for i in range(k)]
    for i, w in enumerate(coll): m.wr32(0x8c1ae6fc + 4 * i, w)
    for i in range(0x6000 // 4): m.wr32(0x8c1d3a14 + 4 * i, 0)
    for i, (kind, gx, gy, ty) in enumerate(objs):
        t = TASKS + 0x40 * i; m.wr32(t + 8, ty); m.wr16(t + 16, gx & 0xffff); m.wr16(t + 18, gy & 0xffff)
        e = 0x8c1d3a14 + 24 * i; m.wr32(e, t); m.wr8(e + 4, kind)
    m.call(0x8c01ebc6, 0)
    got = [m.rd16(0x8c1d393c + 2 * i) for i in range(108)]; got = [g - 0x10000 if g & 0x8000 else g for g in got]
    n += 1; nonzero += any(want)
    if got != want:
        bad += 1
        if bad <= 3: print('case %d differs at cells %s' % (n, [(i, got[i], want[i]) for i in range(108) if got[i] != want[i]][:8]))
print('%d cases (%d with a non-empty map), %d differ' % (n, nonzero, bad))
