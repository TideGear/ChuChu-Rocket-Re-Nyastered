#!/usr/bin/env python3
"""Export the Dreamcast BIOS ROM glyphs the game uses for run-time text on the Challenge select clocks.

usage: export_dc_bios_font.py <dc_boot.bin> <ret_all directory>

The BIOS image comes from the user; nothing from it is shipped. The game (1ST_READ FUN_8c0229c0) reads 24 x 24 one-bit glyphs
(three bytes per row, most significant bit first) from the ROM font at 0x100000 and thickens them by OR-ing each glyph with
itself shifted one pixel right and then one pixel down. Verified against the Flycast frame at Challenge select (docs/HANDOFF.md):
the full-width zero at ROM offset 0x100000 + 25016 and the colon at + 10832 reproduce the game's texture with 0 differing pixels;
digits 1..9 follow the zero at 72-byte steps. Writes dc_select_clock (11 glyphs of 24 x 24: digits 0..9, then the colon)."""
import os, struct, sys
from PIL import Image

ZERO, COLON, STRIDE = 25016, 10832, 72
ANSI_BASE, ANSI_STEP = 0x20, 36   # 12 x 24 glyphs for characters 0x20..0x7e, rows of 12 bits packed MSB first

def glyph(rom, offset):
    rows = []
    for r in range(24):
        v = int.from_bytes(rom[offset + 3 * r: offset + 3 * r + 3], 'big')
        rows.append([(v >> (23 - c)) & 1 for c in range(24)])
    out = [[rows[r][c] | (rows[r][c - 1] if c else 0) for c in range(24)] for r in range(24)]
    return [[out[r][c] | (out[r - 1][c] if r else 0) for c in range(24)] for r in range(24)]

def ansi_glyph(rom, ch):
    off = ANSI_BASE + (ch - 0x20) * ANSI_STEP
    bits = ''.join(f'{b:08b}' for b in rom[off:off + ANSI_STEP])
    rows = [[int(bits[r * 12 + c]) for c in range(12)] for r in range(24)]
    out = [[rows[r][c] | (rows[r][c - 1] if c else 0) for c in range(12)] for r in range(24)]
    return [[out[r][c] | (out[r - 1][c] if r else 0) for c in range(12)] for r in range(24)]

WIDE = [0x8140, 0x8148, 0x815E] + list(range(0x824F, 0x8259))   # full-width space, ？, ／, ０-９ (the app's frame index for each code, in this order)

def sjis_to_jis(code):
    lead, trail = code >> 8, code & 0xff
    row = (lead - (0x71 if lead < 0xa0 else 0xb1)) * 2 + 1
    if trail > 0x7f: trail -= 1
    if trail >= 0x9e: row += 1; col = trail - 0x7d
    else: col = trail - 0x1f
    return row, col

def wide_offset(code):
    """ROM offset of a full-width glyph: 94 to a row, and the ROM leaves out JIS rows 0x28-0x2f (the kanji follow the kana directly)."""
    row, col = sjis_to_jis(code)
    return 10400 + ((row - (0x21 if row < 0x30 else 0x29)) * 94 + (col - 0x21)) * 72

# Where the game program (1ST_READ.BIN, loaded at 0x8c010000) keeps the texts it prints with this font: Options, the staff roll's unlock lines, Puzzle Edit, the comment keyboards and
# phrases, the F-key page. The port reads the Japanese lines from the player's own file at run time; here only their characters are collected.
PROGRAM_TEXT = ((0x8c082764, 0x8c083420), (0x8c0c01a8, 0x8c0c0560), (0x8c0c844a, 0x8c0cd2d0), (0x8c0d1c2c, 0x8c0d1cf4))

def program_codes(program):
    codes = set()
    for start, end in PROGRAM_TEXT:
        for text in program[start - 0x8c010000:end - 0x8c010000].split(b'\0'):
            i = 0
            while i + 1 < len(text):
                if 0x81 <= text[i] <= 0x9f or 0xe0 <= text[i] <= 0xef:
                    pair = text[i:i + 2]
                    try: known = len(pair.decode('cp932')) == 1
                    except UnicodeDecodeError: known = False
                    if known: codes.add(pair[0] << 8 | pair[1]); i += 2; continue
                i += 1
    return {c for c in codes if c < 0x8540 or c >= 0x889f}   # the ROM font's rows

def is_bios(data):
    """True for a 2 MiB image whose ROM font holds the verified full-width zero (116 lit pixels after thickening)."""
    return len(data) == 2097152 and sum(map(sum, glyph(data[0x100000:0x200000], ZERO))) == 116

def sheet_codes(assets):
    """The Shift-JIS codes of the dc_bios_sjis sheet, in frame order."""
    codes = set()
    if assets:
        import glob
        for path in glob.glob(os.path.join(assets, 'dreamcast_titles_*.bin')):
            data = open(path, 'rb').read()
            for k in range(0, len(data), 32):
                t = data[k:k + 32]; i = 0
                while i < len(t) and t[i]:
                    if 0x81 <= t[i] <= 0x9f or 0xe0 <= t[i] <= 0xef:
                        if i + 1 < len(t): codes.add(t[i] << 8 | t[i + 1])
                        i += 2
                    else: i += 1
        program = os.path.join(assets, 'dreamcast', 'files', '1ST_READ.BIN')
        if os.path.isfile(program):
            with open(program, 'rb') as f: codes |= program_codes(f.read())
    # The Puzzle Edit comment keyboard's key glyphs (1ST_READ 0x8c0cc0a4 pages 0-1: full-width digits, letters and symbols; DcEditMode::kKbShown).
    codes |= set(range(0x824f, 0x8259)) | set(range(0x8260, 0x827a)) | set(range(0x8281, 0x829b))
    codes |= {0x814d, 0x817c, 0x8181, 0x815f, 0x816d, 0x816e, 0x8147, 0x8166, 0x815e, 0x8148, 0x8143, 0x8144, 0x8160, 0x8149, 0x8197, 0x8194, 0x8190, 0x8193,
              0x814f, 0x8195, 0x8196, 0x8169, 0x816a, 0x8151, 0x817b, 0x8162, 0x816f, 0x8170, 0x8146, 0x8168, 0x8183, 0x8184}
    # Every character the GBA's puzzle titles can use (gba_stages.py), for those titles and imported packs.
    from gba_stages import KANA
    codes |= {int.from_bytes(c.encode('cp932'), 'big') for c in KANA.values()} | {0x83ca}
    # PuzzleP slot 13 uses this kanji in addition to the existing kana.
    codes.add(0x90ed)
    def known(code):   # a title can end in half a character
        try: return len(code.to_bytes(2, 'big').decode('cp932')) == 1
        except UnicodeDecodeError: return False
    return sorted(filter(known, codes))

def write_sheet(out, name, cells, w, h, per_row=None):
    """Write equal cells (RGBA images) as <name>.tex.bin and .frames.bin."""
    per_row = per_row or len(cells)
    sheet = Image.new('RGBA', (w * per_row, h * ((len(cells) + per_row - 1) // per_row)))
    for k, cell in enumerate(cells): sheet.paste(cell, (w * (k % per_row), h * (k // per_row)))
    with open(os.path.join(out, name + '.tex.bin'), 'wb') as f:
        f.write(struct.pack('<2I', sheet.width, sheet.height)); f.write(sheet.tobytes())
    with open(os.path.join(out, name + '.frames.bin'), 'wb') as f:
        f.write(struct.pack('<I', len(cells)))
        for k in range(len(cells)):
            x, y = w * (k % per_row), h * (k // per_row)
            f.write(struct.pack('<9f', x / sheet.width, y / sheet.height, (x + w) / sheet.width, (y + h) / sheet.height, 0, 0, 0, 0, 0))
    print('%s %dx%d' % (name, sheet.width, sheet.height))

def write_codes(out, codes):
    with open(os.path.join(out, 'dc_bios_sjis.codes.bin'), 'wb') as f:
        f.write(struct.pack('<H', len(codes))); f.write(struct.pack('<%dH' % len(codes), *codes))

def fallback(out, assets):
    """Look-alikes for a setup without a BIOS: the full-width sheets from M PLUS Rounded 1c and the accented letters from Roboto Mono (tools/fonts), at twice the size like
    export_dc_ui.export_dc_fallback_fonts, which draws the plain letters."""
    from PIL import ImageDraw, ImageFont
    here = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'fonts')
    if not all(os.path.isfile(os.path.join(here, n)) for n in ('MPLUSRounded1c-Regular.ttf', 'RobotoMono.ttf')): return
    wide = ImageFont.truetype(os.path.join(here, 'MPLUSRounded1c-Regular.ttf'), 44)
    mono = ImageFont.truetype(os.path.join(here, 'RobotoMono.ttf'), 47)
    try: mono.set_variation_by_axes([400 if a['name'] in (b'Weight', 'Weight') else a['default'] for a in mono.get_variation_axes()])
    except (OSError, AttributeError, KeyError): pass
    def white(mask):
        cell = Image.new('RGBA', mask.size, (255, 255, 255, 0)); cell.putalpha(mask.point(lambda v: min(255, int(v * 1.3)))); return cell
    def full(code):
        mask = Image.new('L', (48, 48), 0); ImageDraw.Draw(mask).text((24, 40), code.to_bytes(2, 'big').decode('cp932'), font=wide, fill=255, anchor='ms'); return white(mask)
    def half(ch):
        mask = Image.new('L', (40, 56), 0); ImageDraw.Draw(mask).text((0, 40), chr(ch), font=mono, fill=255, anchor='ls')
        return white(mask.crop((0, 0, 28, 56)).resize((24, 56), Image.Resampling.BOX))   # whole tails, as the plain letters
    write_sheet(out, 'dc_bios_wide', [full(c) for c in WIDE], 48, 48)
    write_sheet(out, 'dc_bios_latin', [half(c) for c in range(0xa0, 0x100)], 24, 56)
    codes = sheet_codes(assets)
    write_sheet(out, 'dc_bios_sjis', [full(c) for c in codes], 48, 48, 40); write_codes(out, codes)

def main(bios, out, assets=None):
    data = open(bios, 'rb').read()
    if not is_bios(data):
        raise SystemExit('Not a Dreamcast BIOS image with the expected ROM font')
    rom = data[0x100000:0x200000]
    sheet = Image.new('RGBA', (24 * 11, 24))
    for index, offset in enumerate([ZERO + STRIDE * k for k in range(10)] + [COLON]):
        px = glyph(rom, offset)
        cell = Image.new('RGBA', (24, 24))
        cell.putdata([(255, 255, 255, 255) if px[r][c] else (0, 0, 0, 0) for r in range(24) for c in range(24)])
        sheet.paste(cell, (24 * index, 0))
    with open(os.path.join(out, 'dc_select_clock.tex.bin'), 'wb') as f:
        f.write(struct.pack('<2I', sheet.width, sheet.height)); f.write(sheet.tobytes())
    with open(os.path.join(out, 'dc_select_clock.frames.bin'), 'wb') as f:
        f.write(struct.pack('<I', 11))
        for i in range(11): f.write(struct.pack('<9f', 24 * i / 264, 0, 24 * (i + 1) / 264, 1, 0, 0, 0, 0, 0))
    print('dc_select_clock 264x24')
    # Verified in the Puzzle hint bubble (Flycast frame 2390): "Where to go?" is these glyphs at a 12 px advance, 0 differing pixels.
    atlas = Image.new('RGBA', (12 * 95, 24))
    for k in range(95):
        px = ansi_glyph(rom, 0x20 + k)
        cell = Image.new('RGBA', (12, 24))
        cell.putdata([(255, 255, 255, 255) if px[r][c] else (0, 0, 0, 0) for r in range(24) for c in range(12)])
        atlas.paste(cell, (12 * k, 0))
    with open(os.path.join(out, 'dc_bios_ansi.tex.bin'), 'wb') as f:
        f.write(struct.pack('<2I', atlas.width, atlas.height)); f.write(atlas.tobytes())
    with open(os.path.join(out, 'dc_bios_ansi.frames.bin'), 'wb') as f:
        f.write(struct.pack('<I', 95))
        for i in range(95): f.write(struct.pack('<9f', 12 * i / 1140, 0, 12 * (i + 1) / 1140, 1, 0, 0, 0, 0, 0))
    print('dc_bios_ansi 1140x24')
    # The same glyphs without the thickening: Puzzle Edit's save slot list (0x8c04d354) prints its CHU_CHU__Enn names thin (Flycast local/kbcap/out save2_01380).
    thin = Image.new('RGBA', (12 * 95, 24))
    for k in range(95):
        off = ANSI_BASE + k * ANSI_STEP; bits = ''.join(f'{b:08b}' for b in rom[off:off + ANSI_STEP])
        cell = Image.new('RGBA', (12, 24)); cell.putdata([(255, 255, 255, 255) if bits[r * 12 + c] == '1' else (0, 0, 0, 0) for r in range(24) for c in range(12)])
        thin.paste(cell, (12 * k, 0))
    with open(os.path.join(out, 'dc_bios_ansi_thin.tex.bin'), 'wb') as f:
        f.write(struct.pack('<2I', thin.width, thin.height)); f.write(thin.tobytes())
    with open(os.path.join(out, 'dc_bios_ansi_thin.frames.bin'), 'wb') as f:
        f.write(struct.pack('<I', 95))
        for i in range(95): f.write(struct.pack('<9f', 12 * i / 1140, 0, 12 * (i + 1) / 1140, 1, 0, 0, 0, 0, 0))
    print('dc_bios_ansi_thin 1140x24')
    # Full-width Shift-JIS glyphs used by the Options strings at 0x8c083060 (e.g. "Monaural ^  Stereo", "< OO >"): JIS row/column from the
    # Shift-JIS code, ROM offset 10400 + ((row - 0x21) * 94 + (col - 0x21)) * 72 (gives the verified zero 25016 and colon 10832). Order: WIDE below.
    wide = Image.new('RGBA', (24 * len(WIDE), 24))
    for k, code in enumerate(WIDE):
        px = glyph(rom, wide_offset(code))
        cell = Image.new('RGBA', (24, 24))
        cell.putdata([(255, 255, 255, 255) if px[r][c] else (0, 0, 0, 0) for r in range(24) for c in range(24)])
        wide.paste(cell, (24 * k, 0))
    with open(os.path.join(out, 'dc_bios_wide.tex.bin'), 'wb') as f:
        f.write(struct.pack('<2I', wide.width, wide.height)); f.write(wide.tobytes())
    with open(os.path.join(out, 'dc_bios_wide.frames.bin'), 'wb') as f:
        f.write(struct.pack('<I', len(WIDE)))
        for i in range(len(WIDE)): f.write(struct.pack('<9f', 24 * i / wide.width, 0, 24 * (i + 1) / wide.width, 1, 0, 0, 0, 0, 0))
    print('dc_bios_wide %dx24' % wide.width)
    # The accented letters (Latin-1 0xa0-0xff) follow the ANSI ones: 0x8c0229c0's 12 x 24 glyphs, 96 to a set, the French, German and Spanish keyboards and phrases use them.
    cells = []
    for ch in range(0xa0, 0x100):
        px = ansi_glyph(rom, ch - 0x20)
        cell = Image.new('RGBA', (12, 24)); cell.putdata([(255, 255, 255, 255) if px[r][c] else (0, 0, 0, 0) for r in range(24) for c in range(12)]); cells.append(cell)
    write_sheet(out, 'dc_bios_latin', cells, 12, 24)
    # Every full-width glyph the per-language stage titles use (assets/dreamcast_titles_<xx>.bin from extract_all.py), for the Japanese Puzzle hint text:
    # dc_bios_sjis sheet plus dc_bios_sjis.codes.bin (uint16 count, then the Shift-JIS codes in frame order).
    codes = sheet_codes(assets)
    if codes:
        sj = Image.new('RGBA', (24 * 64, 24 * ((len(codes) + 63) // 64)))
        for k, code in enumerate(codes):
            px = glyph(rom, wide_offset(code))
            cell = Image.new('RGBA', (24, 24))
            cell.putdata([(255, 255, 255, 255) if px[r][c] else (0, 0, 0, 0) for r in range(24) for c in range(24)])
            sj.paste(cell, (24 * (k % 64), 24 * (k // 64)))
        with open(os.path.join(out, 'dc_bios_sjis.tex.bin'), 'wb') as f:
            f.write(struct.pack('<2I', sj.width, sj.height)); f.write(sj.tobytes())
        with open(os.path.join(out, 'dc_bios_sjis.frames.bin'), 'wb') as f:
            f.write(struct.pack('<I', len(codes)))
            for k in range(len(codes)):
                x, y = 24 * (k % 64), 24 * (k // 64)
                f.write(struct.pack('<9f', x / sj.width, y / sj.height, (x + 24) / sj.width, (y + 24) / sj.height, 0, 0, 0, 0, 0))
        write_codes(out, codes)
        print('dc_bios_sjis %d glyphs' % len(codes))

if __name__ == '__main__':
    if len(sys.argv) not in (3, 4): raise SystemExit(__doc__)
    main(sys.argv[1], sys.argv[2], sys.argv[3] if len(sys.argv) > 3 else None)
