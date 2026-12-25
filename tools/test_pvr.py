"""tools/pvr2png.py decodes a whole picture at a time through lookup tables; here every format is compared with the plain rules, pixel by pixel. Also tools/prs.py's cache and the choice between files of one name."""
import os, random, struct, sys, tempfile, unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import prs, pvr2png
from PIL import Image


def twiddle(x, y):
    """The order of tools/pvr2png.py: the bits of x and y alternate, x lowest. The console has y lowest, so square pictures come out sideways; the export tools turn them."""
    return sum(((x >> i) & 1) << (2 * i) | ((y >> i) & 1) << (2 * i + 1) for i in range(10))


def small_book(kind, w):
    """Codes in the small book. EFFECT.PRS shows it: its 64 x 64 fireworks (kind 0x10) are 128 codes, 1024 indexes and 16 spare bytes long."""
    return {0x10: {8: 16, 16: 16, 32: 32, 64: 128}, 0x11: {8: 16, 16: 16, 32: 64, 64: 256}}[kind][w]


def plain(data):
    pf, kind, _, w, h = struct.unpack('<BBHHH', data[8:16]); body = data[16:]
    word = lambda at: struct.unpack_from('<H', body, at)[0]
    pixels = {}
    if kind in (1, 2):
        start = 0 if kind == 1 else 2 + sum(2 * (w >> i) ** 2 for i in range(1, w.bit_length()))      # smaller copies first
        for y in range(h):
            for x in range(w): pixels[x, y] = word(start + 2 * twiddle(x, y))
    elif kind in (7, 9, 0x0D):
        for y in range(h):
            for x in range(w): pixels[x, y] = word(2 * (y * w + x))
    else:
        codes = 256 if kind < 0x10 else small_book(kind, w)
        start = codes * 8
        if kind in (4, 0x11): start += 1 + sum(max(1, (w >> i + 1) ** 2) for i in range(1, w.bit_length()))
        for y in range(h):
            for x in range(w):
                pixels[x, y] = word(8 * body[start + twiddle(x // 2, y // 2)] + 2 * (y % 2 + 2 * (x % 2)))
    image = Image.new('RGBA', (w, h))
    for at, value in pixels.items(): image.putpixel(at, pvr2png.px(value, pf))
    return image


def sample(kind, pf, w, h, seed=1):
    r = random.Random(seed); codes = 16 if kind >= 0x10 else 32
    body = r.randbytes(2048) + bytes(r.randrange(codes) for _ in range(4 * w * h + 64)) if kind in (3, 4, 0x10, 0x11) else r.randbytes(4 * w * h + 64)
    if kind in (0x10, 0x11): body = body[2048 - 8 * small_book(kind, w):]
    return b'PVRT' + struct.pack('<IBBHHH', 8 + len(body), pf, kind, 0, w, h) + body


class Pictures(unittest.TestCase):
    def test_every_format(self):
        for kind in (1, 2, 3, 4, 7, 9, 0x0D, 0x10, 0x11):
            for pf in (0, 1, 2):
                for size in (8, 16, 32, 64):
                    data = sample(kind, pf, size, size, size + pf); got = pvr2png.decode(data)
                    self.assertEqual(got.tobytes(), plain(data).tobytes(), (kind, pf, size))
        data = sample(9, 1, 24, 10); self.assertEqual(pvr2png.decode(data).tobytes(), plain(data).tobytes())
        self.assertIsNone(pvr2png.decode(b'nothing'))

    def test_folder(self):
        """Damaged files are counted, equal files give equal pictures, and of X.PRS and X.PVR the later one counts."""
        with tempfile.TemporaryDirectory() as folder:
            src, dst = Path(folder, 'src'), Path(folder, 'dst'); (src / 'FR').mkdir(parents=True)
            one, two = sample(1, 1, 8, 8, 5), sample(1, 1, 8, 8, 6)
            packed = b''.join(b'\xff' + two[i:i + 8] for i in range(0, len(two), 8))       # PRS: eight plain bytes after each control byte
            self.assertEqual(prs.unpack(packed), two)
            (src / 'A.PVR').write_bytes(one); (src / 'FR' / 'A.PVR').write_bytes(one); (src / 'BAD.PVR').write_bytes(one[:40])
            (src / 'B.PRS').write_bytes(packed); (src / 'B.PVR').write_bytes(one)
            good, bad = pvr2png.convert(str(src), str(dst))
            self.assertEqual(bad, 1); self.assertEqual(sorted(os.listdir(dst)), ['A.png', 'B.png', 'FR__A.png'])
            last = {'B.PRS': two, 'B.PVR': one}[[f for f in next(os.walk(src))[2] if f.startswith('B.')][-1]]
            for name, data in (('A.png', one), ('FR__A.png', one), ('B.png', last)):
                self.assertEqual(Image.open(dst / name).convert('RGBA').tobytes(), plain(data).tobytes(), name)


if __name__ == '__main__':
    unittest.main()
