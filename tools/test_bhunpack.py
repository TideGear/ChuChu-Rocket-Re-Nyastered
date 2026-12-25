"""tools/bhunpack.py reads whole codes through tables; here made-up streams are compared with a reader that takes one bit at a time, step by step as in the game (iOS 1.1.2 @0x87f4)."""
import random, sys, unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import bhunpack


def plain(data):
    esc, prefix, most, threshold, extra, count = data[4:10]; aux = data[10:10 + count]; at = 8 * (10 + count); out = bytearray()
    def bits(n, start=0):
        nonlocal at
        for _ in range(n): start = start << 1 | data[at >> 3] >> (7 - at % 8) & 1; at += 1
        return start
    def length():
        v = 1
        while v < most and bits(1): v += 1
        return bits(v - 1, 1)
    while True:
        start = bits(prefix)
        if start != esc: out.append(bits(8 - prefix, start)); continue
        n, far = length(), 0
        if n < 2:
            if bits(1):
                if not bits(1): old, esc = esc, bits(prefix); out.append(bits(8 - prefix, old)); continue
                n = length()
                if n >= threshold: n = (bits(9 - most, n) & 255) + (length() - 1) * 256
                k = length(); out += bytes([aux[k - 1] if k < 32 else bits(3, k) & 255]) * (n + 1); continue
        else:
            v = length()
            if v == threshold * 2 - 1: return bytes(out)
            far = bits(extra, v - 1)
        back = far * 256 + 256 - bits(8)
        if back > len(out): raise ValueError('before the start')
        for _ in range(n + 1): out.append(out[-back])


def stream(r):
    """Random codes of every kind, with the end mark."""
    prefix, most, extra = r.randrange(1, 5), r.randrange(6, 9), r.randrange(0, 4); threshold = 1 << (most - 1); esc = first = r.randrange(1 << prefix); text, size = '', 0
    number = lambda v, n: format(v, '0%db' % n) if n else ''
    def length(v):
        n = v.bit_length(); return '1' * (n - 1) + ('0' if n < most else '') + number(v - (1 << n - 1), n - 1)
    for _ in range(r.randrange(20, 200)):
        kind = r.randrange(6) if size > 300 else 0
        if kind < 3:
            b = r.randrange(256)
            if b >> (8 - prefix) != esc: text += number(b, 8)
            else: new = r.randrange(1 << prefix); text += number(esc, prefix) + length(1) + '10' + number(new, prefix) + number(b & (1 << 8 - prefix) - 1, 8 - prefix); esc = new
            size += 1
        elif kind == 3:                                             # one byte repeated
            n = r.randrange(1, 600); text += number(esc, prefix) + length(1) + '11'
            text += length(n) if n < threshold else length(threshold | (n & 255) >> (9 - most)) + number(n & (1 << 9 - most) - 1, 9 - most) + length((n >> 8) + 1)
            k = r.randrange(1, 64); text += length(k) + (number(r.randrange(8), 3) if k > 31 else ''); size += n + 1
        else:                                                       # a copy, also one that overlaps itself
            n = r.randrange(1, 40); far = 0 if n == 1 else r.randrange(min(size // 256, 4 << extra)); back = far * 256 + r.randrange(1, 257 if far == 0 else 45)
            text += number(esc, prefix) + length(n) + ('0' if n == 1 else length((far >> extra) + 1) + number(far & (1 << extra) - 1, extra)) + number(256 - (back - far * 256), 8); size += n + 1
    text += number(esc, prefix) + length(2) + length(threshold * 2 - 1); text += '0' * (-len(text) % 8)
    return bytes([0, 0, 0, 0, first, prefix, most, threshold, extra, 31]) + r.randbytes(31) + int(text, 2).to_bytes(len(text) // 8, 'big')


class Streams(unittest.TestCase):
    def test_same_as_bit_by_bit(self):
        r = random.Random(1); good = 0
        for _ in range(400):
            data = stream(r)
            try: expected = plain(data)
            except (ValueError, IndexError): expected = None
            if expected is None:
                with self.assertRaises((ValueError, IndexError)): bhunpack.unpack(data)
            else: good += 1; self.assertEqual(bhunpack.unpack(data, len(expected)), expected)
        self.assertGreater(good, 300)

    def test_damaged(self):
        r = random.Random(2)
        for _ in range(300):
            data = bytearray(stream(r)); data = data[:len(data) * 3 // 4]
            data[r.randrange(41, len(data))] ^= 1 << r.randrange(8)
            try: expected = plain(data)
            except (ValueError, IndexError): expected = None
            try: got = bhunpack.unpack(bytes(data), 1 << 20)
            except (ValueError, IndexError): got = None
            self.assertEqual(got, expected)


if __name__ == '__main__':
    unittest.main()
