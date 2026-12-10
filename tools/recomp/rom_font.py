#!/usr/bin/env python3
"""Substitute Dreamcast ROM font in the BIOS ROM layout, drawn from the port's bundled fonts (tools/fonts); used when no RC_BIOS is given.

Layout (physical ROM 0x00100000, read by the game through the pointer the BIOS font call returns, 0xa0100020; see tools/export_dc_bios_font.py):
  ANSI    12 x 24, rows of 12 bits packed MSB first (36 bytes), char c at +0x20 + (c-0x20)*36, c in 0x20..0x7e
  wide    24 x 24, rows of 3 bytes MSB first (72 bytes), JIS (row,col) at +10400 + (r*94 + (col-0x21))*72, r = row-0x21 for rows 0x21-0x27, row-0x29 from 0x30
          (the ROM leaves out JIS rows 0x28-0x2f: the kanji rows follow the symbol/kana rows directly)
The game thickens each glyph (OR with itself shifted one pixel right, then down), so the glyphs are eroded one pixel first.
Writes nothing but the returned 1 MiB image; boot.py caches it under local/recomp/."""
import os
from PIL import Image, ImageDraw, ImageFont
FONTS = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'fonts')

def _render_ansi(font, ch):
    # the port's own fallback rendering (export_dc_ui.export_dc_fallback_fonts): Roboto Mono 47 pt, baseline at row 40 of 48, 0.6 em advance squeezed to
    # 24 x 48 and boosted 1.3x; here halved to the 12 x 24 ROM cell, then thresholded and eroded (the game thickens ROM glyphs itself)
    wide = Image.new('L', (40, 48), 0)
    ImageDraw.Draw(wide).text((0, 40), ch, font=font, fill=255, anchor='ls')
    im = wide.crop((0, 0, 28, 48)).resize((12, 24), Image.Resampling.BOX).point(lambda v: min(255, int(v * 1.3)))
    return _thin(im, 12, 24, 128)

def _render(font, ch, w, h, base):
    im = Image.new('L', (w, h), 0)
    ImageDraw.Draw(im).text((w // 2, base), ch, font=font, fill=255, anchor='ms')
    return _thin(im, w, h, 140)

def _thin(im, w, h, thr):
    px = im.load()
    rows = [[1 if px[c, r] >= thr else 0 for c in range(w)] for r in range(h)]
    # 2x2 erosion undoes most of the game's thickening (output = OR of a pixel with its left, upper and upper-left neighbours); a stroke the
    # erosion would remove entirely (1-2 px wide) keeps its lit pixels, so thin glyph parts survive.
    er = [[rows[r][c] and (c + 1 < w and rows[r][c + 1]) and (r + 1 < h and rows[r + 1][c]) and rows[r + 1][c + 1] if (c + 1 < w and r + 1 < h) else 0 for c in range(w)] for r in range(h)]
    out = [[er[r][c] for c in range(w)] for r in range(h)]
    for r in range(h):
        for c in range(w):
            if rows[r][c] and not any(out[rr][cc] for rr in range(max(0, r - 1), min(h - 1, r + 1) + 1) for cc in range(max(0, c - 1), min(w - 1, c + 1) + 1)):
                out[r][c] = 1
    return out

def _pack(rows, bytes_per_row=None):
    bits = ''.join(str(int(v)) for row in rows for v in row)
    bits += '0' * (-len(bits) % 8)
    return int(bits, 2).to_bytes(len(bits) // 8, 'big')

def build():
    rom = bytearray(0x100000)
    mono = ImageFont.truetype(os.path.join(FONTS, 'RobotoMono.ttf'), 47)
    try: mono.set_variation_by_axes([400 if a['name'] in (b'Weight', 'Weight') else a['default'] for a in mono.get_variation_axes()])
    except (OSError, AttributeError, KeyError): pass
    for c in range(0x20, 0x7f):
        rom[0x20 + (c - 0x20) * 36:0x20 + (c - 0x20) * 36 + 36] = _pack(_render_ansi(mono, chr(c)))
    wide = ImageFont.truetype(os.path.join(FONTS, 'MPLUSRounded1c-Regular.ttf'), 22)
    for row in [*range(0x21, 0x28), *range(0x30, 0x7f)]:
        for col in range(0x21, 0x7f):
            try: ch = bytes([0x1b, 0x24, 0x42, row, col, 0x1b, 0x28, 0x42]).decode('iso2022_jp')
            except UnicodeDecodeError: continue
            if ch.isspace() and ch != '　': continue
            off = 10400 + ((row - (0x21 if row < 0x30 else 0x29)) * 94 + (col - 0x21)) * 72
            rom[off:off + 72] = _pack(_render(wide, ch, 24, 24, 20))
    return bytes(rom)

def cached(path):
    if not os.path.exists(path):
        os.makedirs(os.path.dirname(path), exist_ok=True)
        data = build()
        open(path, 'wb').write(data)
    return open(path, 'rb').read()

if __name__ == '__main__':
    import sys
    d = cached(sys.argv[1] if len(sys.argv) > 1 else 'local/recomp/rom_font.bin')
    print(len(d), 'bytes,', sum(1 for i in range(0x20, 0x20 + 95 * 36, 36) if any(d[i:i + 36])), 'ANSI glyphs')
