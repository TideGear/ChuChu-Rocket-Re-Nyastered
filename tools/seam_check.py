#!/usr/bin/env python3
"""Find one-pixel seams in a screenshot: long thin lines whose pixels differ from BOTH neighbours while the two neighbours agree.

usage: seam_check.py frame.bmp [--min-run 24] [--delta 40] [--png out.png]
A seam is the gap or bleed between two quads that should join: a 1 px column (or row) of at least --min-run consecutive pixels where
|centre - left| and |centre - right| exceed --delta (summed RGB) while |left - right| stays small. Real glyph strokes and borders are
rarely a single pixel for 24+ pixels with identical surroundings; each hit is listed so it can be looked at (never trust the count alone).
Exit code 1 when any seam is found, so tests and CI can gate on it. Reads 24/32-bit BMPs (CCR_SHOT, CCR_OUT) with the standard library only."""
import struct, sys


def load(path):
    d = open(path, 'rb').read()
    off = struct.unpack_from('<I', d, 10)[0]
    w, h = struct.unpack_from('<ii', d, 18)
    bpp = struct.unpack_from('<H', d, 28)[0] // 8
    top_down = h < 0
    h = abs(h)
    rs = (w * bpp + 3) // 4 * 4
    rows = []
    for y in range(h):
        r = off + (y if top_down else h - 1 - y) * rs
        rows.append(d[r:r + w * bpp])
    return w, h, bpp, rows


def find_seams(w, h, bpp, rows, min_run=24, delta=40, tol=24):
    def px(x, y):
        r = rows[y]; i = x * bpp
        return r[i] + r[i + 1] + r[i + 2], (r[i], r[i + 1], r[i + 2])
    hits = []
    # vertical seams: scan each column x for runs of rows where x differs from x-1 and x+1 which agree
    for x in range(1, w - 1):
        run = 0
        for y in range(h):
            c, _ = px(x, y); l, _ = px(x - 1, y); r, _ = px(x + 1, y)
            if abs(c - l) > delta and abs(c - r) > delta and abs(l - r) <= tol:
                run += 1
            else:
                if run >= min_run: hits.append(('vertical', x, y - run, run))
                run = 0
        if run >= min_run: hits.append(('vertical', x, h - run, run))
    for y in range(1, h - 1):
        run = 0
        for x in range(w):
            c, _ = px(x, y); u, _ = px(x, y - 1); d_, _ = px(x, y + 1)
            if abs(c - u) > delta and abs(c - d_) > delta and abs(u - d_) <= tol:
                run += 1
            else:
                if run >= min_run: hits.append(('horizontal', y, x - run, run))
                run = 0
        if run >= min_run: hits.append(('horizontal', y, w - run, run))
    return hits


def main():
    a = sys.argv[1:]
    if not a: print(__doc__); return 2
    opt = lambda f, d: type(d)(a[a.index(f) + 1]) if f in a else d
    w, h, bpp, rows = load(a[0])
    hits = find_seams(w, h, bpp, rows, opt('--min-run', 24), opt('--delta', 40))
    for kind, pos, start, run in hits:
        print(f'{kind} seam at {"x" if kind == "vertical" else "y"}={pos}, {"y" if kind == "vertical" else "x"} {start}..{start + run - 1} ({run} px)')
    print(f'{len(hits)} seam(s) in {a[0]} ({w}x{h})')
    return 1 if hits else 0


if __name__ == '__main__':
    sys.exit(main())
