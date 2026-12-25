"""Port of BHLib_UnpackData (ChuChu Rocket mobile engine) -- from iOS v1.1.2 decompile @0x87f4.
Stream header: bytes 0..3 (unused/size), 4=escape symbol, 5=literal-prefix bits, 6=max unary len,
7=run threshold, 8=offset extra bits, 9=N aux table bytes (aux[0..N-1] at 10), data at 10+N.
Bits are read from the top of each byte. tools/test_bhunpack.py compares this with a bit-by-bit reader."""
import functools


@functools.lru_cache(None)
def lengths(most):
    """Every start of a length code -> (value, bits used). v - 1 ones and a zero (no zero for the longest, v = most), then v - 1 more bits under a leading one."""
    width = 2 * (most - 1)
    table = []
    for word in range(1 << width):
        v = 1
        while v < most and word >> (width - v) & 1: v += 1
        used = v if v < most else most - 1
        table.append((1 << (v - 1) | word >> (width - used - (v - 1)) & (1 << (v - 1)) - 1, used + v - 1))
    return table


def unpack(data, expected=None):
    esc, pbits, maxun, thresh, offbits, naux = data[4], data[5], data[6], data[7], data[8], data[9]
    if pbits > 8 or offbits > 8 or not 2 <= maxun <= 9: raise ValueError('header')
    aux = data[10:10 + naux]
    d = bytes(data) + b'\0\0\0\0'                 # so that a read near the end stays inside; a stream that really needs these bytes is refused
    at, end = 8 * (10 + naux), 8 * len(data)     # in bits
    out = bytearray(); append = out.append
    limit = float('inf') if expected is None else expected + 4096
    rest = 8 - pbits
    table, width = lengths(maxun), 2 * (maxun - 1); shift, mask = 24 - width, (1 << width) - 1

    def bits(n):
        nonlocal at
        p = at >> 3
        value = (d[p] << 16 | d[p + 1] << 8 | d[p + 2]) >> (24 - (at & 7) - n) & (1 << n) - 1
        at += n
        return value

    while True:
        p = at >> 3
        byte = (d[p] << 8 | d[p + 1]) >> (8 - (at & 7)) & 255
        if byte >> rest != esc:                   # a plain byte: its first bits are not the escape symbol
            append(byte); at += 8
            continue
        if len(out) > limit: raise ValueError('overrun')
        if at > end: raise ValueError('short')
        at += pbits; p = at >> 3
        L, used = table[(d[p] << 16 | d[p + 1] << 8 | d[p + 2]) >> (shift - (at & 7)) & mask]; at += used
        off_hi = 0
        if L < 2:
            if bits(1):
                if not bits(1):                   # a byte that starts like the escape symbol, and a new symbol
                    old, esc = esc, bits(pbits)
                    append((old << rest | bits(rest)) & 0xFF)
                    continue
                p = at >> 3; L, used = table[(d[p] << 16 | d[p + 1] << 8 | d[p + 2]) >> (shift - (at & 7)) & mask]; at += used
                if thresh <= L:
                    low = (L << (9 - maxun) | bits(9 - maxun)) & 0xFF
                    p = at >> 3; k, used = table[(d[p] << 16 | d[p + 1] << 8 | d[p + 2]) >> (shift - (at & 7)) & mask]; at += used
                    L = low + (k - 1) * 256
                p = at >> 3; k, used = table[(d[p] << 16 | d[p + 1] << 8 | d[p + 2]) >> (shift - (at & 7)) & mask]; at += used
                out += bytes((aux[k - 1] if k < 0x20 else (k << 3 | bits(3)) & 0xFF,)) * (L + 1)
                continue
            # else: a copy from nearby
        else:
            p = at >> 3; v, used = table[(d[p] << 16 | d[p + 1] << 8 | d[p + 2]) >> (shift - (at & 7)) & mask]; at += used
            if v == thresh * 2 - 1:
                if at > end: raise ValueError('short')
                return bytes(out)
            off_hi = v - 1 << offbits | bits(offbits)
        distance = off_hi * 256 + 256 - bits(8)
        L += 1
        start = len(out) - distance
        if start < 0: raise ValueError('copy from before the start')
        if distance >= L: out += out[start:start + L]
        else: out += (out[start:] * (L // distance + 1))[:L]
