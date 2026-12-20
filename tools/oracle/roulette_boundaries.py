"""Emit roulette_test inputs from the Android selector at every cumulative boundary.

Run from the repository root with a private output path. The four timer values
straddle both BCD cutoffs. Each threshold is repeated across all 128 slots.
"""
import struct
import sys

from roulette_diff import BASE, RS, TI, f32, o, rows, score_arr, step


def generate(out):
    print('SEED 1', file=out)
    o.write(BASE + RS + 0xc, struct.pack('<ii', -1, -1))
    for bcd, bucket in ((0x2fff, 'A'), (0x3000, 'B'), (0xffff, 'B'), (0x10000, 'C')):
        o.write(BASE + TI + 8, struct.pack('<ii', bcd, 0))
        for rank, weights in enumerate(rows[bucket]):
            o.write(score_arr + 16, struct.pack('<i', rank))
            cumulative = f32(0)
            for index, weight in enumerate(weights[:7]):
                cumulative = f32(cumulative + f32(weight))
                bits, = struct.unpack('<I', struct.pack('<f', cumulative))
                for delta in (-1, 0, 1):
                    threshold = bits + delta
                    o.write(BASE + RS + 0x20, struct.pack('<I', threshold) * 128)
                    result = step('selector', 0x3c2bc, 0, 0xffffffff)
                    assert result == index + (delta > 0), (bcd, rank, index, delta, result)
                    print('T', threshold, file=out)
                    print('Q', rank, -1, bcd, 0, -1, -1, 0, '->', result, file=out)


if __name__ == '__main__':
    with open(sys.argv[1], 'w') as out:
        generate(out)
