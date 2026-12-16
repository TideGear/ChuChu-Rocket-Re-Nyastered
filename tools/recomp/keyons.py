"""Compares the sound effects two AICA register traces start: the settings of every key-on (register 0: bit 14 = key on, bit 15 = only the "execute" strobe).
Channel numbers are left out: the driver allocates them, so they differ between runs.
usage: keyons.py <recomp RC_SFX_BUS csv> <Flycast FLYCAST_AICA_BUS_TRACE csv> [first recomp sample] [first Flycast sample]"""
import csv, os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__))); sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import aica_voices

class KeyOns(aica_voices.VoiceBank):
    def __init__(self): super().__init__(None); self.on = set(); self.log = []; self.t = 0
    def kyonex(self):
        for ch in range(64):
            w = self.words(ch)
            if not w[0] & 0x4000: self.on.discard(ch)
            elif ch not in self.on:
                self.on.add(ch)
                self.log.append((self.t, 'sa=%06x fmt=%d loop=%d le=%04x pitch=%04x TL=%02x dipan=%02x disdl=%x dsp=%02x' % ((w[0] & 127) << 16 | w[1] & 0xffff, w[0] >> 7 & 3, w[0] >> 9 & 1, w[3] & 0xffff, w[6] & 0xffff, w[10] >> 8 & 255, w[9] & 31, w[9] >> 8 & 15, w[8] & 0xff)))

def load(path):
    """Both trace formats -> (sample, channel, offset, size, value)."""
    with open(path, newline='') as f:
        rows = list(csv.reader(f))
    if rows and rows[0][0] == 'sample':
        for s, _, op, adr, width, value in rows[1:]:
            a = int(adr, 16)
            if op == 'W' and a < 0x2000: yield int(s), a >> 7, a & 0x7f, min(int(width), 2), int(value, 16)   # registers are 16 bits wide; Flycast logs 32-bit stores
    else:
        for r in rows: yield tuple(int(x) for x in r[:5])

def keyons(path, first=0):
    k = KeyOns()
    for s, ch, off, size, value in load(path): k.t = s; k.write(ch, off, size, value)
    return [(t, v) for t, v in k.log if t >= first]

if __name__ == '__main__':
    a = keyons(sys.argv[1], int(sys.argv[3]) if len(sys.argv) > 3 else 0); b = keyons(sys.argv[2], int(sys.argv[4]) if len(sys.argv) > 4 else 0)
    sa, sb = {v for _, v in a}, {v for _, v in b}
    print('key-ons: recomp %d (%d distinct), Flycast %d (%d distinct), common %d' % (len(a), len(sa), len(b), len(sb), len(sa & sb)))
    for name, rows, other in (('recomp only', a, sb), ('Flycast only', b, sa)):
        done = set()
        for t, v in rows:
            if v not in other and v not in done: done.add(v); print('%s: first at sample %d  %s' % (name, t, v))
