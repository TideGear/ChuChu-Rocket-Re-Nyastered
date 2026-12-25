"""Sega PRS (LZ77 variant) decompressor and PVM archive unpacker.
usage: prs.py <file.PRS> <outdir>   -> decompressed blob (<name>.bin) and, for PVMH archives, one .pvr per texture."""
import hashlib, os, struct, sys

def prs_decompress(src):
    out = bytearray(); p = 0; size = len(src)
    ctrl = 1                                             # the control byte's unread bits under a 1; 1 alone: read the next one
    while p < size:
        if ctrl == 1: ctrl = src[p] | 0x100; p += 1
        bit = ctrl & 1; ctrl >>= 1
        if bit: out.append(src[p]); p += 1; continue
        if ctrl == 1: ctrl = src[p] | 0x100; p += 1
        bit = ctrl & 1; ctrl >>= 1
        if bit:
            if p + 1 >= size: break
            a = src[p]; back = 0x2000 - (src[p + 1] << 5 | a >> 3); p += 2
            if back == 0x2000: break
            n = (a & 7) + 2
            if n == 2:
                n = src[p] + 1; p += 1
        else:
            if ctrl == 1: ctrl = src[p] | 0x100; p += 1
            n = (ctrl & 1) << 1; ctrl >>= 1
            if ctrl == 1: ctrl = src[p] | 0x100; p += 1
            n += (ctrl & 1) + 2; ctrl >>= 1
            back = 0x100 - src[p]; p += 1
        at = len(out) - back
        if at < 0:
            for _ in range(n): out.append(out[len(out) - back])   # damaged data
        elif back >= n: out += out[at:at + n]
        else: out += (out[at:] * (n // back + 1))[:n]             # the copy repeats itself
    return bytes(out)

_cache, CACHE_BYTES = {}, 96 << 20   # unpacked archives by SHA-256: setup meets most of them several times (whole disc, then per language)

def unpack(src):
    key = hashlib.sha256(src).digest()
    if key not in _cache:
        d = prs_decompress(src)
        if sum(map(len, _cache.values())) + len(d) > CACHE_BYTES: _cache.clear()
        _cache[key] = d
    return _cache[key]

def forget(): _cache.clear()

def unpack_pvm(d):
    """PVMH: u32 magic 'PVMH', u32 size, u16 flags, u16 count, then count x (u16 index, char[28] name, u32 attr?, u32 dim) depending on flags; then PVRT blobs"""
    flags, count = struct.unpack_from('<HH', d, 8)
    esz = 2 + (28 if flags & 1 else 0) + (4 if flags & 2 else 0) + (4 if flags & 4 else 0) + (4 if flags & 8 else 0)
    names = []; o = 12
    for i in range(count):
        e = d[o:o + esz]; q = 2
        nm = ''
        if flags & 1: nm = e[q:q + 28].split(b'\0')[0].decode('latin1'); q += 28
        names.append(nm); o += esz
    # textures: scan for GBIX/PVRT in order
    blobs = []; pos = o
    while True:
        g = d.find(b'GBIX', pos); r = d.find(b'PVRT', pos)
        if r < 0: break
        start = g if (g >= 0 and g < r and r - g <= 16) else r
        size = struct.unpack_from('<I', d, r + 4)[0] + 8
        blobs.append(d[start:r + size]); pos = r + size
    return list(zip(names, blobs))

def main(path, out):
    os.makedirs(out, exist_ok=True)
    raw = open(path, 'rb').read(); d = unpack(raw)
    base = os.path.splitext(os.path.basename(path))[0]
    open(os.path.join(out, base + '.bin'), 'wb').write(d)
    kind = d[:4].decode('latin1')
    n = 0
    if d[:4] == b'PVMH':
        for nm, b in unpack_pvm(d):
            open(os.path.join(out, '%s_%s.pvr' % (base, nm or n)), 'wb').write(b); n += 1
    print(base, len(raw), '->', len(d), kind, n, 'textures')

if __name__ == '__main__': main(sys.argv[1], sys.argv[2])
