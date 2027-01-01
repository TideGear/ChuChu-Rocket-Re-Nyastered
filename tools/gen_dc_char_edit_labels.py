"""Generate game/app/dc_char_edit_labels.hpp from tools/fonts/DejaVuSans*.ttf.

Renders every Dreamcast-look Character Editor label at 4x supersampling, then
downsamples with LANCZOS to 2x resolution so edges stay silky smooth on HD and
tablet displays. Shelf-packs the single-channel alpha atlas and RLE-encodes it
inside a self-contained C++ header (no setup re-run or Device Pack rebuild).
"""
import os
import numpy as np
from PIL import Image, ImageDraw, ImageFont

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FONTS_DIR = os.path.join(ROOT, 'tools', 'fonts')
OUT_PATH = os.path.join(ROOT, 'game', 'app', 'dc_char_edit_labels.hpp')

FONT_FILES = {
    'reg': 'DejaVuSans.ttf',
    'bold': 'DejaVuSans-Bold.ttf',
    'cond': 'DejaVuSansCondensed.ttf',
    'cbold': 'DejaVuSansCondensed-Bold.ttf',
}

# (enum_name, text, font_key, size_1x)
LABELS = [
    ('Start',         'START',          'bold',  17.5),
    ('Exit',          'Exit',           'reg',   24.0),
    ('LR',            'L / R',          'bold',  17.5),
    ('Switch',        'SWITCH',         'cond',  19.0),
    ('ToolFile',      'File',           'bold',  22.5),
    ('ToolWrite',     'Write',          'bold',  22.5),
    ('ToolColor',     'Color',          'bold',  22.5),
    ('ToolAnimation', 'Animation',      'cbold', 17.5),
    ('ToolCopy',      'Copy',           'bold',  22.5),
    ('Box1',          'Box 1',          'reg',   21.5),
    ('Box2',          'Box 2',          'reg',   21.5),
    ('Box3',          'Box 3',          'reg',   21.5),
    ('Box4',          'Box 4',          'reg',   21.5),
    ('HeaderColor',   'Color',          'reg',   21.5),
    ('Forward',       'Forward',        'reg',   19.5),
    ('Change',        'Change',         'reg',   18.0),
    ('ChangeColor',   'Color',          'reg',   18.0),
    ('WalkDirection', 'Walk direction', 'cbold', 14.2),
    ('ChanR',         'R',              'reg',   21.5),
    ('ChanG',         'G',              'reg',   21.5),
    ('ChanB',         'B',              'reg',   21.5),
    ('CreateNew',     'Create New',     'reg',   21.0),
    ('Delete',        'Delete',         'reg',   23.5),
    ('Load',          'Load',           'reg',   23.5),
    ('Save',          'Save',           'reg',   23.5),
    ('BtnWrite',      'Write',          'reg',   23.5),
    ('Increase',      'Increase',       'reg',   22.0),
    ('Decrease',      'Decrease',       'reg',   22.0),
    ('PasteBox',      'Paste Box',      'reg',   22.0),
    ('CopyBox',       'Copy Box',       'reg',   22.0),
    ('CopyPreview',   'Copy',           'reg',   23.5),
    ('SelectPaint',   'Select Paint',   'reg',   22.0),
    ('AutomaticPlay', 'Automatic Play', 'reg',   23.5),
    # Create a Stage in the same lettering
    ('ToolPlay',      'Play',           'bold',  22.5),
    ('ToolWalls',     'Walls',          'bold',  22.5),
    ('ToolMice',      'Mice',           'bold',  22.5),
    ('ToolCats',      'Cats',           'bold',  22.5),
    ('ToolSolution',  'Solution',       'bold',  22.5),
    ('ToolRockets',   'Rockets',        'bold',  22.5),
    ('ToolHatch',     'Hatch',          'bold',  22.5),
    ('ToolPits',      'Pits',           'bold',  22.5),
    ('Facing',        'Facing',         'reg',   20.0),
    ('BtnPlay',       'Play',           'reg',   23.5),
    ('BtnFast',       'Fast',           'reg',   23.5),
    ('BtnNormal',     'Normal',         'reg',   23.5),
    ('BtnStop',       'Stop',           'reg',   23.5),
    ('BtnSet',        'Set',            'reg',   23.5),
    ('BtnBlue',       'Blue',           'reg',   23.5),
    ('BtnRed',        'Red',            'reg',   23.5),
    ('BtnYellow',     'Yellow',         'reg',   23.5),
    ('BtnGreen',      'Green',          'reg',   23.5),
    ('BtnBlueRed',    'Blue/Red',       'reg',   23.5),
    ('BtnYellowGreen', 'Yellow/Green',  'reg',   23.5),
    ('SaveOk',        'SaveOK',         'reg',   23.5),
    # the words on the disc's button plates, where its own pictures say something else
    ('PlateCreate',   'Create',         'reg',   17.5),
    ('PlateNew',      'New',            'reg',   17.5),
    ('PlateBlue',     'Blue/',          'reg',   17.5),
    ('PlateRed',      'Red',            'reg',   17.5),
    ('PlateYellow',   'Yellow/',        'reg',   17.5),
    ('PlateGreen',    'Green',          'reg',   17.5),
]

SUPER = 4   # render at 4x
STORE = 2   # store at 2x (smooth on 1920x1200+ screens)
PAD = 2     # transparent padding between packed cells (2x px)
ATLAS_W = 512


def render_label(text: str, font_key: str, size_1x: float) -> tuple[Image.Image, float]:
    fp = os.path.join(FONTS_DIR, FONT_FILES[font_key])
    assert os.path.isfile(fp), f'Missing font: {fp}'
    font = ImageFont.truetype(fp, int(round(size_1x * SUPER)))
    probe = ImageDraw.Draw(Image.new('L', (10, 10), 0))
    bb = probe.textbbox((0, 0), text, font=font)
    margin = 4 * SUPER
    w4 = (bb[2] - bb[0]) + margin * 2
    h4 = (bb[3] - bb[1]) + margin * 2
    # Round up to even dimensions so 4x -> 2x downsampling is exact
    w4 = ((w4 + 1) // 2) * 2
    h4 = ((h4 + 1) // 2) * 2
    im4 = Image.new('L', (w4, h4), 0)
    ImageDraw.Draw(im4).text((margin - bb[0], margin - bb[1]), text, font=font, fill=255)
    im2 = im4.resize((w4 // (SUPER // STORE), h4 // (SUPER // STORE)), Image.Resampling.LANCZOS)
    arr = np.array(im2, dtype=np.uint8)
    # Trim completely empty outer borders while keeping 1px soft halo
    ys, xs = np.where(arr > 0)
    x0 = max(0, int(xs.min()) - 1)
    x1 = min(arr.shape[1], int(xs.max()) + 2)
    y0 = max(0, int(ys.min()) - 1)
    y1 = min(arr.shape[0], int(ys.max()) + 2)
    # How far the tails of g, p and y reach below the line, in 1x pixels (0 without one; the soft edge does not count)
    base = (margin - bb[1] + font.getmetrics()[0]) / (SUPER // STORE)
    drop = (y1 - 1 - base) / STORE
    return Image.fromarray(arr[y0:y1, x0:x1], mode='L'), drop if drop > 2.5 else 0.0


def pack_shelf(items: list[tuple[str, Image.Image]]):
    # Shelf-pack into ATLAS_W wide sheet with PAD transparent gutter
    x, y, shelf_h = PAD, PAD, 0
    rects = []
    placed = []
    for name, im in items:
        w, h = im.size
        if x + w + PAD > ATLAS_W:
            x = PAD
            y += shelf_h + PAD
            shelf_h = 0
        rects.append((name, x, y, w, h))
        placed.append((im, x, y))
        x += w + PAD
        if h > shelf_h:
            shelf_h = h
    atlas_h = y + shelf_h + PAD
    # Round height up to multiple of 4
    atlas_h = ((atlas_h + 3) // 4) * 4
    atlas = Image.new('L', (ATLAS_W, atlas_h), 0)
    for im, px, py in placed:
        atlas.paste(im, (px, py))
    return atlas, rects


def rle_encode(raw: bytes) -> list[int]:
    out = []
    n = len(raw)
    i = 0
    while i < n:
        v = raw[i]
        run = 1
        while i + run < n and raw[i + run] == v and run < 255:
            run += 1
        out.append(run)
        out.append(v)
        i += run
    return out


def main():
    both = [(name, *render_label(text, fk, sz)) for name, text, fk, sz in LABELS]
    rendered = [(name, im) for name, im, _ in both]; drops = {name: d for name, _, d in both}
    atlas, rects = pack_shelf(rendered)
    raw = atlas.tobytes()
    rle = rle_encode(raw)

    # Lossless round-trip check
    dec = bytearray()
    for i in range(0, len(rle), 2):
        dec.extend([rle[i + 1]] * rle[i])
    assert bytes(dec) == raw, 'RLE round-trip failed!'

    lines = [
        '// Generated by tools/gen_dc_char_edit_labels.py from tools/fonts/DejaVuSans*.ttf.',
        '// Smooth 2x alpha atlas (rendered at 4x, downsampled with LANCZOS).',
        '// License: tools/fonts/LICENSE-DejaVu.txt (Bitstream Vera / DejaVu Fonts License).',
        '#pragma once',
        '#include <cstdint>',
        '#include <cstddef>',
        '#include <vector>',
        '',
        f'constexpr int kDcCharEditAtlasW = {atlas.width};',
        f'constexpr int kDcCharEditAtlasH = {atlas.height};',
        '',
        'enum DcCharEditLabel {',
    ]
    for name, _, _, _ in LABELS:
        lines.append(f'    kCedLbl{name},')
    lines += [
        '    kCedLblCount',
        '};',
        '',
        'struct DcCharEditRect { int x, y, w, h; float w1, h1, drop; };   // drop: the part of h1 below the line',
        '',
        'inline constexpr DcCharEditRect kDcCharEditLabelRects[kCedLblCount] = {',
    ]
    for name, x, y, w, h in rects:
        lines.append(f'    {{{x:3d}, {y:3d}, {w:3d}, {h:2d}, {w / STORE:.1f}f, {h / STORE:.1f}f, {drops[name]:.1f}f}}, // {name}')
    lines += [
        '};',
        '',
        f'inline constexpr uint8_t kDcCharEditLabelsRle[{len(rle)}] = {{',
    ]
    for i in range(0, len(rle), 24):
        lines.append('    ' + ', '.join(f'{b}' for b in rle[i : i + 24]) + ',')
    lines += [
        '};',
        '',
        'inline void decodeDcCharEditLabelsRgba(std::vector<uint8_t>& out) {',
        '    constexpr size_t kPixels = (size_t)kDcCharEditAtlasW * (size_t)kDcCharEditAtlasH;',
        '    out.assign(kPixels * 4, 255);',
        '    size_t px = 0;',
        '    for (size_t i = 0; i + 1 < sizeof(kDcCharEditLabelsRle) && px < kPixels; i += 2) {',
        '        const size_t run = kDcCharEditLabelsRle[i];',
        '        const uint8_t alpha = kDcCharEditLabelsRle[i + 1];',
        '        for (size_t k = 0; k < run && px < kPixels; ++k, ++px) {',
        '            out[px * 4 + 3] = alpha;',
        '        }',
        '    }',
        '}',
        '',
    ]
    with open(OUT_PATH, 'w', encoding='utf-8', newline='\n') as f:
        f.write('\n'.join(lines))
    print(f'Wrote {OUT_PATH}: atlas={atlas.width}x{atlas.height}, raw={len(raw)} bytes, rle={len(rle)} bytes ({len(rle)/len(raw)*100:.1f}%)')
    for name, x, y, w, h in rects:
        if name in ('Switch', 'ToolAnimation', 'Box1', 'HeaderColor', 'Forward', 'WalkDirection', 'AutomaticPlay'):
            print(f'  {name:<14s} 2x={w}x{h} (1x={w/STORE:.1f}x{h/STORE:.1f})')


if __name__ == '__main__':
    main()
