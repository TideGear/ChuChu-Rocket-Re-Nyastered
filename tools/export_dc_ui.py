"""Export Dreamcast UI textures (the highest-resolution title logo) into the app's sheet format. usage: export_dc_ui.py <dreamcast prs_png dir> <ret_all output dir> [<dreamcast png dir>]   (the optional third directory supplies the English 'PRESS START BUTTON!' prompt, ENGLISH/PRESSSTART)   (derived data, never committed)"""
import os, struct, sys

LANG = 'ENGLISH'   # disc language folder whose loose PVRs (png/<LANG>__*.png) are used; the 4th argument picks another
def L(name): return f'{LANG}__{name}'
from PIL import Image

def export_player_sheet(prs_png, out, sources, name, transpose=False, gutter=0):
    paths = [os.path.join(prs_png, source) for source in sources]
    if not all(os.path.isfile(path) for path in paths):
        return
    tiles = [Image.open(path).convert('RGBA') for path in paths]
    if transpose:
        tiles = [tile.transpose(Image.Transpose.TRANSPOSE) for tile in tiles]
    width, height = tiles[0].size
    if not all(tile.size == (width, height) for tile in tiles):
        return
    # Power-of-two dimensions also keep frame UVs exactly representable,
    # matching the original separate 32x32 textures at fractional pulse sizes.
    pitch = (1 << (width + 2 * gutter - 1).bit_length()) if gutter else width
    atlas_height = (1 << (height + 2 * gutter - 1).bit_length()) if gutter else height
    atlas = Image.new('RGBA', (4 * pitch, atlas_height))
    for i, tile in enumerate(tiles):
        x = i * pitch + gutter
        atlas.paste(tile, (x, gutter))
        if gutter:
            # Separate textures in the original; emulate their clamped edges.
            # Linear filtering a fractional-size cursor must never read the
            # first column of the next player's cursor from our shared atlas.
            for dx in range(-gutter, width + gutter):
                for dy in range(-gutter, height + gutter):
                    if 0 <= dx < width and 0 <= dy < height: continue
                    atlas.putpixel((x + dx, gutter + dy), tile.getpixel((max(0, min(width - 1, dx)), max(0, min(height - 1, dy)))))
    with open(os.path.join(out, name + '.tex.bin'), 'wb') as f:
        f.write(struct.pack('<2I', *atlas.size))
        f.write(atlas.tobytes())
    with open(os.path.join(out, name + '.frames.bin'), 'wb') as f:
        f.write(struct.pack('<I', 4))
        for i in range(4):
            f.write(struct.pack('<9f', (i * pitch + gutter) / atlas.width, gutter / atlas.height,
                                (i * pitch + gutter + width) / atlas.width, (gutter + height) / atlas.height, 0, 0, 0, 0, 0))

def export_battle_hud(prs_png, out):
    sources = ['GAMEMENU_' + name for name in
               ('disp01', 'disp02', 'disp03', 'time_num', 'rocket01', 'rocket02')]
    sources += [f'PLAYERCLEAR_winno{i}' for i in range(10)] + ['PLAYERCLEAR_namecpu']
    sources += [f'PLAYERCLEAR_ranking{i:02}' for i in range(1, 5)]
    sources += [f'PLAYERCLEAR_player{i}' for i in range(1, 5)]
    paths = [os.path.join(prs_png, name + '.png') for name in sources]
    if not all(os.path.isfile(path) for path in paths):
        return
    images = [Image.open(path).convert('RGBA') for path in paths]
    scores, timer_panel, column, clock, rocket_on, rocket_off, *digits = [
        image.transpose(Image.Transpose.TRANSPOSE) for image in images[:16]]
    # The Battle NJS_TEXANIM table at 0x8c0b9a80 supplies the UV rectangles.
    tiles = [scores.crop((x, y, x + 128, y + 80))
             for y in (0, 80) for x in (0, 128)]
    tiles += [timer_panel.crop((0, 128, 256, 256)),
              column.crop((0, 0, 128, 256)), column.crop((128, 0, 256, 256)),
              rocket_on, rocket_off]
    tiles += [clock.crop((x, y, x + 16, y + 32))
              for y, count in ((0, 8), (32, 3)) for x in range(0, 16 * count, 16)]
    tiles += digits + [images[16]]
    tiles += [image.transpose(Image.Transpose.TRANSPOSE) for image in images[17:21]]
    tiles += images[21:]
    # Team Battle's two bottom panels (Flycast Team Battle frame): the blue and red one is the lower 96 rows of the score sheet, the orange and green one the upper 97 rows of the timer sheet.
    tiles += [scores.crop((0, 160, 256, 256)), timer_panel.crop((0, 0, 256, 97))]
    export_atlas(out, 'dc_battle_hud', tiles)

def export_battle_result(prs_png, out):
    """Round result screens (tasks 0x8c028360 and 0x8c028560): frame order is DcResultFrame in game/app/main.cpp. Square textures are stored transposed."""
    names = [f'PLAYERCLEAR_newwinbox{i}' for i in (1, 3, 5, 7, 2, 4, 6, 8, 11, 21, 31, 41, 12, 22, 32, 42)]
    names += ['PLAYERCLEAR_' + n for n in ('wintitle', 'drowtitle0', 'drowtitle1', 'fukidasi6', 's128_sad3', 'winstar0', 'winstar1')]
    names += [f'PLAYERCLEAR_winno{i}' for i in range(10)] + [f'PLAYERCLEAR_player{i}' for i in range(1, 5)]
    names += ['PLAYERCLEAR_' + n for n in ('s128_lieti1', 's128_lieti2', 'congratulation0', 'congratulation1', 'congratulation2')]
    names += [f'TEAMCLEAR_teamwinbox{i}' for i in range(5, 9)] + [f'EFFECT_smoke{i:02}' for i in range(1, 16)]
    names += ['PLAYERCLEAR_nameita', 'PLAYERCLEAR_namecpu']
    paths = [os.path.join(prs_png, name + '.png') for name in names]
    if not all(os.path.isfile(path) for path in paths):
        return
    tiles = []
    for path in paths:
        tile = Image.open(path).convert('RGBA')
        if 'PLAYERCLEAR_name' in path:   # sprites 0x8c0856f4 show the 128 x 32 plates 256 wide
            tile = tile.resize((256, 32), Image.Resampling.BILINEAR)
        tiles.append(tile.transpose(Image.Transpose.TRANSPOSE) if tile.width == tile.height else tile)
    export_atlas(out, 'dc_battle_result', tiles)

def export_battle_fx(prs_png, out):
    """The words, numbers, fireworks and explosion over a rocket (tasks 0x8c0575f0, 0x8c0577ca, 0x8c0578e0): frame order is DcFxFrame in game/app/main.cpp."""
    names = ['PLAYERCLEAR_' + n for n in ['crush', 'nice', 'hiku'] + [f'crushnum{i:02}' for i in range(10)]]
    names += [f'EFFECT_{color}{i:02}' for color in ('blue', 'green', 'orange') for i in range(1, 9)] + [f'EFFECT_firebomb{i:02}' for i in range(1, 17)]
    paths = [os.path.join(prs_png, name + '.png') for name in names]
    if not all(os.path.isfile(path) for path in paths):
        return
    tiles = [Image.open(path).convert('RGBA') for path in paths]
    export_atlas(out, 'dc_battle_fx', [t.transpose(Image.Transpose.TRANSPOSE) if t.width == t.height else t for t in tiles], gap=2)   # drawn enlarged: no neighbour may show at an edge

def export_atlas(out, name, tiles, gap=0):
    width = max(tile.width for tile in tiles)
    positions = []
    x = y = row_height = 0
    for tile in tiles:
        if x + tile.width > width:
            x = 0
            y += row_height + gap
            row_height = 0
        positions.append((x, y))
        x += tile.width + gap
        row_height = max(row_height, tile.height)
    height = y + row_height
    atlas = Image.new('RGBA', (width, height))
    with open(os.path.join(out, name + '.frames.bin'), 'wb') as f:
        f.write(struct.pack('<I', len(tiles)))
        for tile, (x, y) in zip(tiles, positions):
            atlas.paste(tile, (x, y))
            f.write(struct.pack('<9f', x / width, y / height, (x + tile.width) / width,
                                (y + tile.height) / height, 0, 0, 0, 0, 0))
    with open(os.path.join(out, name + '.tex.bin'), 'wb') as f:
        f.write(struct.pack('<2I', width, height))
        f.write(atlas.tobytes())

def export_mode_select(prs_png, png, out):
    if not png:
        return
    back = os.path.join(png, L('MENU.png'))
    parts = [f'MENU_modeback{i}' for i in range(1, 5)]
    parts += ['MENU_bluerocket2', 'MENU_yellowrocket2', 'MENU_modefukidasi', 'MENU_netsousa00',
              'MENU_middleneko0', 'MENU_middleneko1']
    parts += [f'MENU_selectmoji{i}' for i in range(9)]
    parts += [f'MENU_fukidasimoji{i}' for i in range(9)]
    parts += [f'ROCKET_EF_awa{i:02}' for i in range(1, 13)]
    paths = [os.path.join(prs_png, part + '.png') for part in parts]
    if not all(os.path.isfile(path) for path in (back, *paths)):
        return

    tiles = [Image.open(path).convert('RGBA') for path in paths]
    # Compose the five abutting background quads before scaling the menu.
    background = Image.new('RGBA', (640, 512))
    background.paste(Image.open(back).convert('RGBA').transpose(Image.Transpose.TRANSPOSE), (0, 0))
    for i, tile in enumerate(tiles[:4]):
        background.paste(tile.transpose(Image.Transpose.TRANSPOSE), (512, i * 128))
    export_atlas(out, 'dc_mode_select', [background, *tiles[4:]])

def export_challenge_select(prs_png, png, out):
    if not png:
        return
    names = ('stageselecttitle9', 'stargepanel0', 'puzzlefukidasi', 'challengenumber',
             'bluedaen', 'orangedaen', 'check')
    names += tuple(f'challengesetumei{i}' for i in range(6))
    parts = [os.path.join(prs_png, 'CHALLENGE_' + name + '.png') for name in names]
    backs = [os.path.join(prs_png, f'CHALLENGE_selectback{i}.png') for i in range(8)]
    title = os.path.join(png, L('CHALLENGE.png'))
    digits = [os.path.join(prs_png, f'FOURADV_nums{i:02}.png') for i in range(10)]
    if not all(os.path.isfile(path) for path in (title, *parts, *backs, *digits)):
        return

    def read(path):
        return Image.open(path).convert('RGBA')

    background = Image.new('RGBA', (640, 512))
    for part, spot in enumerate(((0, 0), (512, 0), (512, 128), (512, 256), (512, 384),
                                (256, 0), (0, 256), (256, 256))):
        background.paste(read(backs[part]).transpose(Image.Transpose.TRANSPOSE), spot)
    header = Image.new('RGBA', (640, 64))
    tiles = [read(part) for part in parts]
    header.paste(read(title), (0, 0))
    header.paste(tiles[0], (512, 0))
    tiles[3] = tiles[3].transpose(Image.Transpose.TRANSPOSE)
    tiles[6] = tiles[6].transpose(Image.Transpose.TRANSPOSE)   # the cleared-stage mark (Flycast quad 151..183 x 112..144 for C1)
    clock = []
    for digit in digits:
        # White number on an opaque black field. Exclude the black padding.
        ink = read(digit).convert('L').transpose(Image.Transpose.TRANSPOSE)
        clock.append(ink.crop(ink.getbbox()).resize((16, 20), Image.Resampling.BILINEAR).convert('RGBA'))
    export_atlas(out, 'dc_challenge_select', [background, header, *tiles[1:], *clock])

def export_challenge_intro(prs_png, out):
    # CHALLENGEPAUSE contains the localized cards. PUZZLEMENU_A through F
    # contain a separate set, with Japanese text on the USA disc.
    names = [f'c{letter}' for letter in 'abcdef']
    names += [f'odainum{i:02}' for i in range(1, 6)]
    paths = [os.path.join(prs_png, 'CHALLENGEPAUSE_' + name + '.png') for name in names]
    if not all(os.path.isfile(path) for path in paths):
        return
    tiles = [Image.open(path).convert('RGBA') for path in paths]
    export_atlas(out, 'dc_challenge_intro',
                 tiles[:6] + [tile.transpose(Image.Transpose.TRANSPOSE) for tile in tiles[6:]])

def export_win_rockets(prs_png, out):
    """The little rockets over the score boxes, one for each round won (0x8c029806): blue, orange, red and green, then the two teams."""
    paths = [os.path.join(prs_png, f'{name}.png') for name in ('PLAYERCLEAR_rocket_blue', 'PLAYERCLEAR_rocket_yellow', 'PLAYERCLEAR_rocket_red', 'PLAYERCLEAR_rocket_green', 'TEAMCLEAR_rocket_r_b', 'TEAMCLEAR_rocket_y_g')]
    if all(os.path.isfile(path) for path in paths):
        export_atlas(out, 'dc_win_rockets', [Image.open(path).convert('RGBA').transpose(Image.Transpose.TRANSPOSE) for path in paths])

def export_challenge_score(prs_png, out):
    """The score panels of the versus stages (task 0x8c02a17e): the two halves of "Player | Computer" (draw list 0x8c0bd0b0), of "Mice" (0x8c0bd0c0), then the digits 0-9."""
    paths = [os.path.join(prs_png, name + '.png') for name in ['CHALLENGEMENU_scef', 'CHALLENGEMENU_scd'] + [f'PLAYERCLEAR_winno{i}' for i in range(10)]]
    if not all(os.path.isfile(path) for path in paths):
        return
    both, mice, *digits = [Image.open(path).convert('RGBA').transpose(Image.Transpose.TRANSPOSE) for path in paths]
    # The sprite table 0x8c0bcfc0 gives the halves; the last one is 64 texels shown 80 wide.
    export_atlas(out, 'dc_challenge_score', [both.crop((0, 0, 256, 96)), both.crop((0, 96, 256, 192)), mice.crop((0, 0, 256, 96)), mice.crop((0, 96, 64, 192))] + digits)

def export_challenge_failure(prs_png, out):
    names = ['yellowrocket', 'bluerocket', 'challengemiss', 'rocketmoji24',
             'rocketmoji26', 'netsousa00', 'titleline0', 'titleline1']
    names += ['new' + letter for letter in 'abcde'] + ['new' + str(i) for i in range(1, 6)]
    names += ['newfin']
    paths = [os.path.join(prs_png, 'CHALLENGECLEAR_' + name + '.png') for name in names]
    if not all(os.path.isfile(path) for path in paths):
        return
    tiles = [Image.open(path).convert('RGBA') for path in paths]
    for i in (7, *range(8, len(tiles))):
        tiles[i] = tiles[i].transpose(Image.Transpose.TRANSPOSE)
    # These screen quads use packed UV endpoints 255/256 (frame 4250).
    # Bake their bilinear sampling into each tile before packing the atlas.
    tiles = [tile.transform(tile.size, Image.Transform.AFFINE,
                            (255 / 256, 0, 0, 0, 255 / 256, 0),
                            Image.Resampling.BILINEAR) for tile in tiles]
    export_atlas(out, 'dc_challenge_failure', tiles)

def export_challenge_result(prs_png, out):
    names = ['challengeclear', 'fukidasi7', 'challengepanel0', 'challengepanel1',
             'challengepanel2', 'puzzlesetumei0']
    paths = [os.path.join(prs_png, 'CHALLENGECLEAR_' + name + '.png') for name in names]
    if not all(os.path.isfile(path) for path in paths):
        return
    tiles = [Image.open(path).convert('RGBA') for path in paths]
    tiles = [tile.transform(tile.size, Image.Transform.AFFINE,
                            (255 / 256, 0, 0, 0, 255 / 256, 0),
                            Image.Resampling.BILINEAR) for tile in tiles]
    export_atlas(out, 'dc_challenge_result', tiles)

def export_puzzle_result(prs_png, out):
    # Live Normal 01 clear: s00320.state, packets 0x19bd53b..0x19bd99b.
    names = ['puzzleclear', 'titleline0', 'titleline1', 'puzzlesetumei0']
    names += ['new' + str(i) for i in range(10)]
    names += ['normal', 'hard', 'special', 'mania', 'original', 'challengeboard', 'excellent']   # excellent: panels left over (sprite 0x8c0bd9b8 at (96, 232))
    paths = [os.path.join(prs_png, 'PUZZLECLEAR_' + n + '.png') for n in names]
    if not all(os.path.isfile(p) for p in paths): return
    tiles = [Image.open(p).convert('RGBA') for p in paths]
    for i in (2, *range(4, 14)):
        tiles[i] = tiles[i].transpose(Image.Transpose.TRANSPOSE)
    for i in (0, 1, 2, *range(4, 14), 20):
        tile = tiles[i]
        tiles[i] = tile.transform(tile.size, Image.Transform.AFFINE,
                                 (255 / 256, 0, 0, 0, 255 / 256, 0), Image.Resampling.BILINEAR)
    export_atlas(out, 'dc_puzzle_result', tiles)
    # The stage intro draws the banner (left 254 texels of the 512 x 64 sheet at 1.5 x) and the two digits at 1.5 x straight from the textures (Flycast, Normal 02 after Next), so it takes the raw tiles: frame 0 the banner sheet, frames 1-10 the digits 0-9.
    raw = [Image.open(p).convert('RGBA') for p in paths]
    export_atlas(out, 'dc_puzzle_intro', [raw[0]] + [raw[4 + i].transpose(Image.Transpose.TRANSPOSE) for i in range(10)])
    # s00320.state packet 0x19be17b uses full 0..1 UVs, unlike the
    # banner's 0..255/256 range. Preserve the full texture coordinate range.
    saved = Image.open(os.path.join(prs_png, 'PUZZLECLEAR_saving.png')).convert('RGBA')
    # Flycast ta_vtx.cpp: intensity 1 * face white -> 255*255/256 =
    # 254 in the vertex RGB, then fragment texture modulation rounds.
    r, g, b, alpha = saved.split()
    saved = Image.merge('RGBA', tuple(c.point(lambda v: round(v * 254 / 255)) for c in (r, g, b)) + (alpha,))
    export_atlas(out, 'dc_puzzle_saved', [saved])

def export_puzzle_select(prs_png, out):
    # Normal 01, real result -> selector route, a00249.state packets
    # 0x19bd59b..0x19bee9b. Same tiled backing arrangement as Challenge.
    read = lambda name: Image.open(os.path.join(prs_png, 'PUZZLE_' + name + '.png')).convert('RGBA')
    names = ['stageselecttitle6', 'stageselecttitle7', 'selectsetumei2', 'puzzleselect',
             'puzzlefukidasi', 'puzzlenumber', 'bluedaen', 'orangedaen', 'check',
             'normal', 'hard', 'special', 'mania', 'star',   # star: cleared with panels to spare (0x8c0240f4)
             'nashi', 'original']   # the page of the player's own puzzles, and "None" for its empty places (0x8c025040)
    if not all(os.path.isfile(os.path.join(prs_png, 'PUZZLE_' + n + '.png')) for n in names + [f'selectback{i}' for i in range(8)]): return
    background = Image.new('RGBA', (640, 512))
    for i, at in enumerate(((0, 0), (512, 0), (512, 128), (512, 256), (512, 384), (256, 0), (0, 256), (256, 256))):
        background.paste(read(f'selectback{i}').transpose(Image.Transpose.TRANSPOSE), at)
    if os.path.isfile(os.path.join(prs_png, 'PUZZLE_download.png')): names.append('download')   # the pages of the two download packs
    tiles = [read(n) for n in names]
    for i in (5, 8, 13, 14): tiles[i] = tiles[i].transpose(Image.Transpose.TRANSPOSE)
    for i in (6, 7, 8, 13):
        tile = tiles[i]
        tiles[i] = tile.transform(tile.size, Image.Transform.AFFINE,
                                 (255 / 256, 0, 0, 0, 255 / 256, 0), Image.Resampling.BILINEAR)
    export_atlas(out, 'dc_puzzle_select', [background, *tiles])

def export_dc_startup(prs_png, png, out):
    """Dreamcast SEGA logo, Sonic Team bubble and Title screen art, laid out from Flycast frames 600/800/1200 (docs/HANDOFF.md).
    Frames: 0 SEGA canvas 768 x 512 (SEGALOGO tiles, stored transposed, 3 x 2 grid, drawn at (-64, 0)); 1 Sonic Team bubble 256 x 256 (LOGO, transposed, at (193, 160));
    2 Title background 640 x 480 (TITLE_titlegamen0..7 at (0,0) (512,0) (0,256) (512,256) (0,384) (512,384) (0,448) (512,448); tile 3 is transposed);
    3 Title logo 512 x 256 (at (16, 64)); 4 Title PRESS START (176,360);
    5 flying rocket; 6 logo edge shadow; 7 disc PRESSSTART for the demo (176,220); 8 transposed logo-tail shadow (340,320)."""
    seg = [os.path.join(prs_png, f'SEGALOGO_segalogo{i}.png') for i in range(6)]
    logo = os.path.join(png, L('LOGO.png')) if png else ''
    title = [os.path.join(prs_png, f'TITLE_titlegamen{i}.png') for i in range(8)]
    title_logo = os.path.join(prs_png, 'TITLE_newtitle0.png')
    title_prompt = os.path.join(prs_png, 'TITLE_pressstart.png')
    title_rocket = os.path.join(prs_png, 'TITLE_titlerocket.png')
    logo_edge_shadow = os.path.join(prs_png, 'TITLE_newtitle1.png')
    logo_tail_shadow = os.path.join(prs_png, 'TITLE_newtittle2.png')
    if not (png and all(os.path.isfile(f) for f in seg + title + [logo, title_logo, title_prompt, title_rocket, logo_edge_shadow, logo_tail_shadow])):
        return
    def read(path): return Image.open(path).convert('RGBA')
    sega = Image.new('RGBA', (768, 512), (255, 255, 255, 255))
    for i, f in enumerate(seg):
        sega.alpha_composite(read(f).transpose(Image.Transpose.TRANSPOSE), ((i % 3) * 256, (i // 3) * 256))
    bg = Image.new('RGBA', (640, 480))
    for i, (f, at) in enumerate(zip(title, ((0, 0), (512, 0), (0, 256), (512, 256), (0, 384), (512, 384), (0, 448), (512, 448)))):
        tile = read(f)
        bg.alpha_composite(tile.transpose(Image.Transpose.TRANSPOSE) if i == 3 else tile, at)
    export_atlas(out, 'dc_startup', [sega, read(logo).transpose(Image.Transpose.TRANSPOSE), bg, read(title_logo), read(title_prompt), read(title_rocket), read(logo_edge_shadow), read(os.path.join(png, L('PRESSSTART.png'))), read(logo_tail_shadow).transpose(Image.Transpose.TRANSPOSE)])   # frame 5: flying rocket; frame 6: 8 x 32 right-edge shadow at (528,152); frame 8: transposed 32 x 32 logo-tail shadow at (340,320)

def export_dc_vmu_select(prs_png, out):
    """Dreamcast post-Title VMU picker (mode 3): the transposed full-screen TITLE_vmback01 plus its four right-edge tiles, pad and VMU icons."""
    names = [f'TITLE_vmback{i:02}.png' for i in range(1, 6)] + ['TITLE_pad.png', 'TITLE_vm.png']
    paths = [os.path.join(prs_png, name) for name in names]
    if not all(os.path.isfile(path) for path in paths):
        return
    read = lambda path: Image.open(path).convert('RGBA')
    background = Image.new('RGBA', (640, 512))
    background.paste(read(paths[0]).transpose(Image.Transpose.TRANSPOSE), (0, 0))
    for i, path in enumerate(paths[1:5]):
        background.paste(read(path).transpose(Image.Transpose.TRANSPOSE), (512, i * 128))
    export_atlas(out, 'dc_vmu_select', [background,
        read(paths[5]).transpose(Image.Transpose.TRANSPOSE),
        read(paths[6]).transpose(Image.Transpose.TRANSPOSE)])

def export_dc_battle_setup(prs_png, out):
    """Dreamcast 4P Battle 'Select Players' and 'Stage Select' art (Flycast frames 1900/2300, packets matched to disc textures with 0 differing values).
    Frames: 0 players background 640 x 512 (BATTLE_playerselect0..7, stored transposed); 1 stage background 640 x 480 (BATTLE_stargeselect0..7, tile 3 transposed);
    2-3 header 4P Battle (stageselecttitle2/3), 4-5 header Team Battle (stageselecttitle4/5), 6 'Select Players' strip, 7 Human, 8 Computer, 9 plate, 10 white button, 11 orange button,
    12-17 Weak, Hates cats, Loves mice, Tough, Random, None, 18 orange capsule, 19 blue capsule, 20 stage numbers 256 x 256 (transposed), 21 point-match panel, 22 info strip, 23-27 point digits 1-5 (transposed), 28 type list, 29 list frame, 30 the "? Random" picture over the preview of stage "?" (BATTLE_textr, transposed; 256 x 256 at (372, 264))."""
    def path(n): return os.path.join(prs_png, n + '.png')
    names = [f'BATTLE_playerselect{i}' for i in range(8)] + [f'BATTLE_stargeselect{i}' for i in range(8)] + [
        'BATTLE_stageselecttitle2', 'BATTLE_stageselecttitle3', 'BATTLE_stageselecttitle4', 'BATTLE_stageselecttitle5', 'BATTLE_titletuketasi',
        'BATTLE_ningen', 'BATTLE_cpu', 'BATTLE_panel1', 'BATTLE_panel2', 'BATTLE_panel3', 'BATTLE_yowai', 'BATTLE_kirai', 'BATTLE_suki', 'BATTLE_tuyoi',
        'BATTLE_randamu', 'BATTLE_nasi', 'BATTLE_orangedaen', 'BATTLE_bluedaen', 'BATTLE_playernumber', 'BATTLEPOINT_battleselect', 'BATTLEPOINT_selectsetumei3'] + [
        f'BATTLEPOINT_battle{i}' for i in range(1, 6)] + ['BATTLE_panel0', 'BATTLE_waku', 'BATTLE_textr']
    if not all(os.path.isfile(path(n)) for n in names): return
    def read(n): return Image.open(path(n)).convert('RGBA')
    T = Image.Transpose.TRANSPOSE
    players = Image.new('RGBA', (640, 512))
    for i, at in enumerate(((0, 0), (256, 0), (0, 256), (256, 256), (512, 0), (512, 128), (512, 256), (512, 384))):
        players.alpha_composite(read(f'BATTLE_playerselect{i}').transpose(T), at)
    stage = Image.new('RGBA', (640, 480))
    for i, at in enumerate(((0, 0), (512, 0), (0, 256), (512, 256), (0, 384), (512, 384), (0, 448), (512, 448))):
        t = read(f'BATTLE_stargeselect{i}')
        stage.alpha_composite(t.transpose(T) if i == 3 else t, at)
    tiles = [players, stage] + [read(n) for n in names[16:]]
    tiles[20] = tiles[20].transpose(T)
    for k in (*range(23, 28), 30): tiles[k] = tiles[k].transpose(T)
    export_atlas(out, 'dc_battle_setup', tiles)

def export_dc_fallback_fonts(out):
    """No-BIOS look-alikes for the text the Dreamcast draws with its BIOS ROM font (tools/export_dc_bios_font.py overwrites these files when the user supplies a BIOS):
    dc_bios_ansi (95 glyphs, characters 0x20..0x7e, 24 x 52 cells = the BIOS 12 x 24 cell at twice the size and two rows more below it for the tails of g, j, p, q and y, which the game draws past the cell) and dc_select_clock (digits 0-9 and the colon in 48 x 48 cells = 24 x 24 at 2x).
    Text: Roboto Mono (SIL OFL); clock digits: M PLUS Rounded 1c Regular (OFL); both bundled unmodified in tools/fonts/. Chosen by scoring 20 free fonts against the BIOS glyph bitmaps and by eye;
    Roboto Mono has the single-storey g and open t of the BIOS font, and M PLUS Rounded's digits are the closest in curve and weight to its plain oval zero and base-less 1. Glyphs are anti-aliased at 2x so the port's 1.6x layout is a smooth down-scale."""
    from PIL import ImageDraw, ImageFont
    here = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'fonts')
    def load(name, size, weight):
        path = os.path.join(here, name)
        if not os.path.isfile(path): return None
        font = ImageFont.truetype(path, size)
        try: font.set_variation_by_axes([weight if a['name'] in (b'Weight', 'Weight') else a['default'] for a in font.get_variation_axes()])
        except (OSError, AttributeError, KeyError): pass
        return font
    text_font, digit_font = load('RobotoMono.ttf', 47, 400), load('MPLUSRounded1c-Regular.ttf', 200, 400)
    if not text_font or not digit_font: return
    def sheet_files(name, cells, w, h):
        atlas = Image.new('RGBA', (w * len(cells), h))
        for k, cell in enumerate(cells): atlas.paste(cell, (w * k, 0))
        with open(os.path.join(out, name + '.tex.bin'), 'wb') as f:
            f.write(struct.pack('<2I', atlas.width, atlas.height)); f.write(atlas.tobytes())
        with open(os.path.join(out, name + '.frames.bin'), 'wb') as f:
            f.write(struct.pack('<I', len(cells)))
            for k in range(len(cells)): f.write(struct.pack('<9f', w * k / atlas.width, 0, w * (k + 1) / atlas.width, 1, 0, 0, 0, 0, 0))
        print(name, '%dx%d' % atlas.size, '(fallback)')
    def white(mask):
        cell = Image.new('RGBA', mask.size, (255, 255, 255, 0)); cell.putalpha(mask); return cell
    glyphs = []
    for c in range(0x20, 0x7f):
        wide = Image.new('L', (40, 52), 0)
        ImageDraw.Draw(wide).text((0, 40), chr(c), font=text_font, fill=255, anchor='ls')   # baseline at row 40 of 48 (20 of 24, like the BIOS cell). The BIOS letters have short whole tails; these are longer and go on below the cell
        mask = wide.crop((0, 0, 28, 52)).resize((24, 52), Image.Resampling.BOX)            # squeeze the 0.6 em mono advance to the BIOS cell's narrow, tall proportions
        glyphs.append(white(mask.point(lambda v: min(255, int(v * 1.3)))))
    sheet_files('dc_bios_ansi', glyphs, 24, 52)
    cells = []
    for d in '0123456789':
        mask = Image.new('L', (300, 340), 0)
        ImageDraw.Draw(mask).text((20, 260), d, font=digit_font, fill=255, anchor='ls'); box = mask.getbbox()
        width = 32 if d != '1' else round((box[2] - box[0]) * 40 / (box[3] - box[1]))   # 16 x 20 digits at 1x like the BIOS ovals (the 1 keeps its natural width)
        ink = mask.crop(box).resize((width, 40), Image.Resampling.BOX).point(lambda v: min(255, int(v * 1.5)))   # a little bolder, like the BIOS strokes
        cell = Image.new('L', (48, 48), 0); cell.paste(ink, ((48 - width) // 2, 2)); cells.append(white(cell))   # rows 1-20 at 1x, like the BIOS digits
    colon = Image.new('L', (48, 48), 0); dr = ImageDraw.Draw(colon)
    for top in (10, 30): dr.rectangle((22, top, 25, top + 7), fill=255)
    cells.append(white(colon))
    sheet_files('dc_select_clock', cells, 48, 48)

def export_dc_help(prs_png, out):
    """Dreamcast Help Menu art (Flycast frame 2000): 0 title bar 512 x 32 at (16,48), 1 'Select a mode.' 512 x 64 at (104,88), 2 entry list 256 x 256 (stored transposed) at (280,160),
    3 controls strip 128 x 128 (transposed) at (16,320). Frame word z order: all .333; the red arrow cursor is drawn by the game (a 30 x 22 triangle), not a texture."""
    names = ['HELP1_helptop01', 'HELP1_helptop02', 'HELP1_helptop03', 'HELP1_helptop04']
    paths = [os.path.join(prs_png, n + '.png') for n in names]
    if not all(os.path.isfile(x) for x in paths): return
    T = Image.Transpose.TRANSPOSE
    tiles = [Image.open(x).convert('RGBA') for x in paths]
    tiles[2] = tiles[2].transpose(T); tiles[3] = tiles[3].transpose(T)
    export_atlas(out, 'dc_help', [uv_span(t) for t in tiles])

def export_dc_options(prs_png, out):
    """Dreamcast Options menu art (Flycast mode 11): 0 background 640 x 512 (OPTION_optionback0 at (0,0) and optionback1..4 at (512, 128k), all stored transposed),
    1 Menu button 256 x 64 at (16,88), 2 controls strip OPTION_newsousa2 512 x 64 at (16,407) (pixel-identical to the Flycast crop)."""
    names = ['OPTION_optionback%d' % i for i in range(5)] + ['OPTION_menu', 'OPTION_newsousa2']
    paths = [os.path.join(prs_png, n + '.png') for n in names]
    if not all(os.path.isfile(x) for x in paths): return
    T = Image.Transpose.TRANSPOSE
    bg = Image.new('RGBA', (640, 512))
    bg.alpha_composite(Image.open(paths[0]).convert('RGBA').transpose(T), (0, 0))
    for k in range(4): bg.alpha_composite(Image.open(paths[k + 1]).convert('RGBA').transpose(T), (512, 128 * k))
    extra = ['OPTION_language', 'OPTION_allmode', 'OPTION_4pbattle', 'OPTION_record', 'OPTION_fkey', 'OPTION_newsousa1']
    tiles = [bg, Image.open(paths[5]).convert('RGBA'), Image.open(paths[6]).convert('RGBA')]
    tiles += [Image.open(os.path.join(prs_png, n + '.png')).convert('RGBA') for n in extra]
    # Frame 9: the Language page's first row, 'nihongo' (three 24 x 24 kanji, white). The BIOS ROM draws them; this look-alike uses M PLUS Rounded 1c (OFL, tools/fonts).
    from PIL import ImageDraw, ImageFont
    kanji = Image.new('RGBA', (72, 24), (255, 255, 255, 0))
    kp = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'fonts', 'MPLUSRounded1c-Regular.ttf')
    if os.path.isfile(kp):
        font = ImageFont.truetype(kp, 22)
        for i, ch in enumerate('日本語'): ImageDraw.Draw(kanji).text((i * 24 + 1, 0), ch, font=font, fill=(255, 255, 255, 255))
    tiles.append(kanji)
    export_atlas(out, 'dc_options', tiles)

def export_dc_help_pages(prs_png, out):
    """Dreamcast Help pages from tools/data/dc_help_layout.json (made by tools/oracle/dc_export_layout.py from Flycast frames): every distinct disc piece goes in one atlas
    (dc_help_pages, stored upright) and dc_help_pages.bin lists, per page, quads (frame, x, y, w, h) in draw order: u32 pages, then per page u32 entry (Help Menu entry 0-8, the digit before '_' in the page key), u32 quads and 5 x f32 per quad."""
    import json
    path = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'data', 'dc_help_layout.json')
    if not os.path.isfile(path): return
    pages = json.load(open(path, encoding='utf-8'))
    pieces = {}
    for quads in pages.values():
        for q in quads: pieces.setdefault((q['png'], q['transposed']), len(pieces))
    tiles = []
    for (name, tr), _ in sorted(pieces.items(), key=lambda kv: kv[1]):
        f = os.path.join(prs_png, name + '.png') if os.path.isfile(os.path.join(prs_png, name + '.png')) else os.path.join(os.path.dirname(prs_png), 'png', name + '.png')
        if not os.path.isfile(f): return
        im = Image.open(f).convert('RGBA')
        t = im.transpose(Image.Transpose.TRANSPOSE) if tr else im; tiles.append(t if min(t.size) < 16 else uv_span(t))   # the 8-px border strips are stretched hugely; resampling them only smears their edge
    export_atlas(out, 'dc_help_pages', tiles)
    with open(os.path.join(out, 'dc_help_pages.bin'), 'wb') as f:
        f.write(struct.pack('<I', len(pages)))
        for name in sorted(pages, key=lambda k: (int(k.split('_')[0]), int(k.split('_')[1]))):
            f.write(struct.pack('<2I', int(name.split('_')[0]), len(pages[name])))
            for q in pages[name]: f.write(struct.pack('<5f', pieces[(q['png'], q['transposed'])], q['x'], q['y'], q['w'], q['h']))

def export_dc_staffroll(prs_png, out):
    """Dreamcast staff roll (mode 17): STUFFROLL1-3 strips sr01-sr22, the 'Thank you!' card chu_end and the fire frame, transposed upright (the decoder's
    axes are swapped relative to the Ninja UVs) into dc_staffroll, 8 tiles per row: frames 0-21 = sr01-sr22, 22 = chu_end, 23 = fire."""
    names = [f'STUFFROLL{1 if i <= 10 else 2 if i <= 19 else 3}_sr{i:02}.png' for i in range(1, 23)] + ['STUFFROLL2_chu_end.png', 'STUFFROLL1_fire.png']
    paths = [os.path.join(prs_png, n) for n in names]
    if not all(os.path.isfile(q) for q in paths): return
    tiles = [Image.open(q).convert('RGBA').transpose(Image.Transpose.TRANSPOSE) for q in paths]
    cols, cw, ch = 8, 256, 256
    rows = (len(tiles) + cols - 1) // cols
    atlas = Image.new('RGBA', (cols * cw, rows * ch))
    with open(os.path.join(out, 'dc_staffroll.frames.bin'), 'wb') as f:
        f.write(struct.pack('<I', len(tiles)))
        for k, t in enumerate(tiles):
            x, y = (k % cols) * cw, (k // cols) * ch
            atlas.paste(t, (x, y))
            f.write(struct.pack('<9f', x / atlas.width, y / atlas.height, (x + t.width) / atlas.width, (y + t.height) / atlas.height, 0, 0, 0, 0, 0))
    with open(os.path.join(out, 'dc_staffroll.tex.bin'), 'wb') as f:
        f.write(struct.pack('<2I', atlas.width, atlas.height)); f.write(atlas.tobytes())

def export_dc_editor_files(prs_png, out):
    """Puzzle Edit's empty VMU file screen: the four-row netbackgray background, the split Enter badge, and its original layout."""
    names = [f'EDITOR2_netbackgray{i}.png' for i in range(8)]
    paths = [os.path.join(prs_png, name) for name in names]
    info = os.path.join(prs_png, 'EDITOR1_pzinfo06k.png')
    if not all(os.path.isfile(path) for path in paths) or not os.path.isfile(info):
        return
    background = Image.new('RGBA', (640, 480))
    y = 0
    for row in range(4):
        left = Image.open(paths[row * 2]).convert('RGBA')
        right = Image.open(paths[row * 2 + 1]).convert('RGBA')
        # netbackgray3 is the square, twiddled right tile (loader 0x8c039428).
        if row == 1:
            right = right.transpose(Image.Transpose.TRANSPOSE)
        if left.height != right.height or left.width + right.width != 640 or y + left.height > 480:
            return
        background.alpha_composite(left, (0, y))
        background.alpha_composite(right, (left.width, y))
        y += left.height
    if y != 480:
        return
    # The 64x64 texture is transposed and stores the 64x32 label above a
    # 20x32 tail, which goes on where the label stops: the e is cut in two.
    badge_src = Image.open(info).convert('RGBA').transpose(Image.Transpose.TRANSPOSE)
    badge = Image.new('RGBA', (84, 32))
    badge.alpha_composite(badge_src.crop((0, 0, 64, 32)), (0, 0))
    badge.alpha_composite(badge_src.crop((0, 32, 20, 64)), (64, 0))
    tiles = [background, badge]
    # Frames 2-10 (asset version 21): the slot list's Select / Enter / Cancel legend (EDITOR1_pzinfo01, transposed upright) and the 8 x 8 cyan window
    # pieces drawn by 0x8c04e594 in texanim order 9-16: top, bottom, left, right, corners c01-c04 (texlist 0x8c0bfb4c).
    extra = ['EDITOR1_pzinfo01.png'] + [f'EDITOR2_{n}.png' for n in ('top', 'bottom', 'left', 'right', 'c01', 'c02', 'c03', 'c04')]
    if all(os.path.isfile(os.path.join(prs_png, n)) for n in extra):
        tiles.append(Image.open(os.path.join(prs_png, extra[0])).convert('RGBA').transpose(Image.Transpose.TRANSPOSE))
        tiles += [Image.open(os.path.join(prs_png, n)).convert('RGBA').transpose(Image.Transpose.TRANSPOSE) for n in extra[1:]]   # stored transposed like the other EDITOR textures
    export_atlas(out, 'dc_editor_files', tiles)

def export_dc_editor_keyboard(prs_png, out):
    """The Dreamcast comment keyboard (Puzzle Edit Save, Flycast local/kbcap): frame 0 the 16 x 6 key bed (EDITOR2_keyboard1), 1 the row-0 label strip
    (moji0: OK! .. See, arrows, Back Space at 28 px per key), 2 the Delete label (moji1), 3 the Space / Enter labels (moji2, transposed upright: Space above Enter),
    4 the button legend (EDITOR1_pzinfo03, transposed), 5-7 the phrase balloon's left cap, body and tail (BALOON_b_kado, b_hara, b_fukida). The key characters are BIOS font glyphs.
    Frames 8-10: the page mark of the Japanese keyboard (A24, A24HIRA, A24KATA); 11: the twelve phrase labels alone, for Options > Keyboard F-key Settings (BALOON_key_mini); 12-23: F1 .. F12,
    which cover the label of a phrase the player wrote (BALOON_key_f1 .. key_f12; sprite 0x8c0d01f4). 24-34: the accents the French, German and Spanish keyboards lay over plain letters (KEYADD_key_m01 .. key_m11; sprite 0x8c0caa3c)."""
    path = os.path.join(prs_png, 'EDITOR2_keyboard1.png')
    if not os.path.isfile(path): return
    keyboard = Image.open(path).convert('RGBA')
    if keyboard.size != (512, 256): return
    tiles = [keyboard]
    parts = [('EDITOR2_moji0.png', False), ('EDITOR2_moji1.png', False), ('EDITOR2_moji2.png', True), ('EDITOR1_pzinfo03.png', True),
             ('BALOON_b_kado.png', False), ('BALOON_b_hara.png', False), ('BALOON_b_fukida.png', False)]
    if all(os.path.isfile(os.path.join(prs_png, n)) for n, _ in parts):
        for n, transpose in parts:
            t = Image.open(os.path.join(prs_png, n)).convert('RGBA')
            tiles.append(t.transpose(Image.Transpose.TRANSPOSE) if transpose else t)
        more = [f'EDITOR2_{n}.png' for n in ('a24', 'a24hira', 'a24kata')] + ['BALOON_key_mini.png'] + [f'BALOON_key_f{i}.png' for i in range(1, 13)] + [f'KEYADD_key_m{i:02}.png' for i in range(1, 12)]
        if all(os.path.isfile(os.path.join(prs_png, n)) for n in more):
            for n in more:
                t = Image.open(os.path.join(prs_png, n)).convert('RGBA'); tiles.append(t.transpose(Image.Transpose.TRANSPOSE) if t.width == t.height else t)
    export_atlas(out, 'dc_editor_keyboard', tiles)


def export_dc_net(prs_png, png, out):
    """The Dreamcast's network screens: frame 0 the "Network" title, 1 "How many players on this Dreamcast?", 2 its Select / Enter / Previous legend, 3-5 the labels "1 player" to "3 players",
    6 the Select / Enter / Cancel legend, 7 the Enter plate of the message window. Square textures are stored transposed, the others upright."""
    if not png: return
    paths = [os.path.join(png, L(n + '.png')) for n in ('NETBATTLETAITLE', 'NEWNETSETUMEI0', 'NETWORKSOUSA0')] + [os.path.join(prs_png, f'NETBATTLE2_newrocketmoji{i}.png') for i in range(3)] + [os.path.join(png, L(n + '.png')) for n in ('PZINFO01', 'PZINFO06')]
    if not all(os.path.isfile(q) for q in paths): return
    tiles = [Image.open(q).convert('RGBA') for q in paths]
    export_atlas(out, 'dc_net', [t.transpose(Image.Transpose.TRANSPOSE) if t.width == t.height else t for t in tiles])

def export_dc_editor(prs_png, out):
    """Puzzle Edit HUD sheets (mode 8), transposed upright like the staff roll strips (the stream's UVs then index them directly): frames 0-4 = EDITOR1_pzedit01a
    (Create / Delete over Load / Save), 01b (Play / Stop over F.F.), 01d (Facing strips), 01e (Set / Delete) and 02 (left panel: Start Exit, L R Functions, tool list),
    one 256 x 256 tile each in a single row."""
    names = ['EDITOR1_pzedit01a.png', 'EDITOR1_pzedit01b.png', 'EDITOR1_pzedit01d.png', 'EDITOR1_pzedit01e.png', 'EDITOR1_pzedit02.png']
    paths = [os.path.join(prs_png, n) for n in names]
    if not all(os.path.isfile(q) for q in paths): return
    info = os.path.join(prs_png, 'EDITOR1_pzinfo02.png')   # frame 5: the 'A / Yes, B / No' box, 128 x 128 transposed, in the top-left of its tile
    if os.path.isfile(info): paths.append(info)
    saveok = os.path.join(prs_png, 'EDITOR1_saveok.png')   # frame 6: the 'Save OK' badge, 64 x 64 transposed
    if os.path.isfile(info) and os.path.isfile(saveok): paths.append(saveok)
    tiles = []
    for q in paths:
        t = Image.open(q).convert('RGBA').transpose(Image.Transpose.TRANSPOSE)
        if t.size != (256, 256): c = Image.new('RGBA', (256, 256)); c.paste(t, (0, 0)); t = c
        tiles.append(t)
    atlas = Image.new('RGBA', (256 * len(tiles), 256))
    with open(os.path.join(out, 'dc_editor.frames.bin'), 'wb') as f:
        f.write(struct.pack('<I', len(tiles)))
        for k, t in enumerate(tiles):
            atlas.paste(t, (256 * k, 0))
            f.write(struct.pack('<9f', 256 * k / atlas.width, 0.0, 256 * (k + 1) / atlas.width, 1.0, 0, 0, 0, 0, 0))
    with open(os.path.join(out, 'dc_editor.tex.bin'), 'wb') as f:
        f.write(struct.pack('<2I', atlas.width, atlas.height)); f.write(atlas.tobytes())

def uv_span(tile, sx=255 / 256, sy=255 / 256):
    """Flycast frame 2390 samples every Puzzle HUD sprite over UV 0..0.99609375 (255/256), the bottom panel halves over 95 of 96 rows; resample the tile the same way."""
    return tile.transform(tile.size, Image.Transform.AFFINE, (sx, 0, 0, 0, sy, 0), Image.Resampling.BILINEAR)

def char_edit_row(prs_png):
    """The Mode Select row "Character Edit" (label, then its bubble line "Make a character!"), which the disc does not have, put together from its own lettering: C, h, a, t and e of
    "Stage Challenge", r of "Network", c of the Puzzle screen's "Special", "Edit" of "Puzzle Edit"; "Make a" and "!" of "Make a puzzle!" and the Help page's "Change characters".
    Always from the ENGLISH folder, as the other European folders hold the same pictures; Japanese has its own (char_edit_row_ja)."""
    if os.path.basename(os.path.normpath(prs_png)) == 'prs_png_ja': return char_edit_row_ja(prs_png)
    folder = os.path.join(os.path.dirname(prs_png), 'prs_png')
    paths = [os.path.join(folder, n + '.png') for n in ('MENU_selectmoji3', 'MENU_selectmoji6', 'MENU_selectmoji5', 'PUZZLE_special', 'MENU_fukidasimoji5', 'HELP3_op01text08')]
    if not all(os.path.isfile(q) for q in paths): return []
    stage, network, edit, special, make, change = (Image.open(q).convert('RGBA') for q in paths)
    white = lambda mask: Image.merge('RGBA', [Image.new('L', mask.size, 255)] * 3 + [mask])
    dark = lambda im: im.convert('L').point(lambda v: 255 - v)
    alpha = lambda im, box: white(im.getchannel('A').crop(box))
    c = white(dark(special).crop((75, 9, 90, 23)).resize((11, 10), Image.Resampling.LANCZOS))        # drawn larger there: brought down to the labels' small letters
    edit = white(edit.getchannel('A').crop((95, 9, 139, 22)).resize((41, 12), Image.Resampling.LANCZOS))
    C, h, a, t, e = (alpha(stage, box) for box in ((88, 4, 100, 16), (101, 4, 113, 16), (114, 4, 127, 16), (33, 4, 43, 16), (140, 4, 152, 16)))
    r = alpha(network, (108, 5, 117, 15))
    label = Image.new('RGBA', (256, 32), (255, 255, 255, 0)); x = 0
    for glyph in (C, h, a, r, a, c, t, e, r):
        label.paste(glyph, (x, 21 - glyph.height)); x += glyph.width + 1
    label.paste(edit, (x + 6, 9))
    ink = (57, 41, 123)                                                                              # the bubble lines' own colour
    word = dark(change).crop((118, 6, 236, 27)).point(lambda v: v * 200 // 239)
    line = Image.new('L', (200, 32)); line.paste(dark(make).crop((7, 0, 73, 32)), (0, 0)); line.paste(word.resize((95, 17), Image.Resampling.LANCZOS), (74, 11)); line.paste(dark(make).crop((142, 0, 147, 32)), (171, 0))
    line = line.crop((0, 0, 176, 32)).resize((152, 32), Image.Resampling.LANCZOS).point(lambda v: min(255, v * 255 // 202))
    bubble = Image.new('RGBA', (256, 32), (255, 255, 255, 0)); bubble.paste((255, 255, 255, 255), (0, 0, 156, 32)); bubble.paste(ink + (255,), (2, 0), line)
    return [label, bubble]

def char_edit_row_ja(prs_png):
    """The same row for the Japanese disc folder, from its own lettering: ki of the Puzzle screen's "Cancel", small ya of "Special", ra of the "Crash!!" sign, ku and the long mark of "Network", ta of "Computer",
    "Edit" of "Puzzle Edit"; its bubble line from "Character" on the Help page and the end of "Make a puzzle!". The letters are narrowed as the disc does in its own long labels."""
    names = ('PUZZLEMENU_pzleft02', 'PUZZLE_special', 'PLAYERCLEAR_crush', 'MENU_selectmoji6', 'PLAYERCLEAR_namecpu', 'MENU_selectmoji5', 'MENU_fukidasimoji5', 'HELP3_op01text08')
    paths = [os.path.join(prs_png, n + '.png') for n in names]
    if not all(os.path.isfile(q) for q in paths): return []
    cancel, special, crash, network, computer, edit, make, change = (Image.open(q).convert('RGBA') for q in paths)
    ink = lambda im, dark, light: im.convert('L').point(lambda v: max(0, min(255, (light - v) * 255 // (light - dark))))
    trim = lambda mask: mask.crop(mask.point(lambda v: 255 if v > 60 else 0).getbbox())
    if cancel.width == cancel.height: cancel = cancel.transpose(Image.Transpose.TRANSPOSE)
    crash = crash.convert('RGB').getchannel('G').point(lambda v: max(0, min(255, (v - 55) * 255 // 90)))
    purple = ink(cancel, 90, 255); computer = ink(computer, 90, 225)
    letters = [(trim(purple.crop((24, 39, 41, 58))), 15, 19, 7), (trim(ink(special, 0, 255).crop((90, 5, 111, 26))), 11, 14, 12), (trim(crash.crop((19, 3, 33, 20))), 14, 18, 8), (network.getchannel('A').crop((103, 7, 123, 27)), 15, 20, 7),
               (trim(computer.crop((76, 4, 95, 24))), 14, 19, 7), (network.getchannel('A').crop((90, 7, 102, 27)), 9, 20, 7)]
    label = Image.new('L', (196, 32)); x = 14
    for mask, w, h, y in letters:
        label.paste(mask.resize((w, h), Image.Resampling.LANCZOS), (x, y)); x += w + 1
    label.paste(edit.getchannel('A').crop((75, 3, 161, 27)).resize((82, 24), Image.Resampling.LANCZOS), (x, 3))
    label = Image.merge('RGBA', [Image.new('L', label.size, 255)] * 3 + [label])
    word = ink(change, 80, 255).crop((16, 4, 174, 29)).resize((82, 21), Image.Resampling.LANCZOS); rest = ink(make, 40, 255)
    line = Image.new('L', (200, 32)); line.paste(word, (2, 8)); line.paste(rest.crop((63, 0, 131, 32)), (86, 0)); line.paste(rest.crop((144, 0, 150, 32)), (156, 0))
    bubble = Image.new('RGBA', (256, 32), (255, 255, 255, 0)); bubble.paste((255, 255, 255, 255), (0, 0, 152, 32)); bubble.paste((57, 41, 123, 255), (0, 0), line.crop((2, 0, 164, 32)).resize((146, 32), Image.Resampling.LANCZOS))
    return [label, bubble]

def export_dc_char_edit(prs_png, png, out):
    """Two small pictures of the disc for Character Edit, which it has no screen for, and its Mode Select row (char_edit_row, frames 2 and 3): frame 0 the pencil (PEN, 32 x 32, its point to the left; no screen of the disc is known to use it),
    enlarged 4 times so that it can be turned cleanly, and frame 1 the exclamation mark of the "Connect to the network?" box (NETSETUMEI5), freed from the box's yellow."""
    pen, box = (os.path.join(png or '', LANG + '__' + n + '.png') for n in ('PEN', 'NETSETUMEI5'))
    if not (os.path.exists(pen) and os.path.exists(box)): return
    pen = Image.open(pen).convert('RGBA'); pen = pen.crop(pen.getbbox())
    pen.putdata([p if p[3] else (255, 255, 255, 0) for p in pen.getdata()])   # no blue in the see-through part, which filtering would mix in
    mark = Image.open(box).convert('RGBA').crop((9, 8, 46, 46))
    mark.putdata([(0, 0, 0, max(0, 255 - p[0] * 255 // 246)) if p[0] - p[2] > 20 else p for p in mark.getdata()])
    export_atlas(out, 'dc_char_edit', [pen.resize((pen.width * 4, pen.height * 4), Image.Resampling.NEAREST), mark, *char_edit_row(prs_png)])

def main(prs_png, out, png=None):
    os.makedirs(out, exist_ok=True)
    export_puzzle_result(prs_png, out)
    export_puzzle_select(prs_png, out)
    export_mode_select(prs_png, png, out)
    # Battle countdown banners (texture list loaded by 0x8c028ee0 in this order: count1-3, ato30, ato1, ato2, start; drawn by task 0x8c028d90 as NJS_SPRITE 0x8c0bc514).
    # The count digits decode transposed like the other twiddled sheets; the rest are upright.
    if png:
        names = ['COUNT1', 'COUNT2', 'COUNT3', 'ATO30', 'ATO1', 'ATO2', 'START']
        paths = [os.path.join(png, L(f'{n}.png')) for n in names]
        if all(os.path.exists(q) for q in paths):
            tiles = [Image.open(q).convert('RGBA') for q in paths]
            export_atlas(out, 'dc_battle_count', [t.transpose(Image.Transpose.TRANSPOSE) if i < 3 else t for i, t in enumerate(tiles)])
        # Battle phrase balloons (texlist 0x8c085f3c: GAMEVOICE vw01..vw22, 64 x 32; drawn by the phrase tasks 0x8c0565e0 / 0x8c056ba4 through texanim 0x8c0d0214)
        vpaths = [os.path.join(prs_png, f'GAMEVOICE_vw{i:02d}.png') for i in range(1, 23)]
        if all(os.path.exists(q) for q in vpaths):
            export_atlas(out, 'dc_gamevoice', [Image.open(q).convert('RGBA') for q in vpaths])
        # Round panel (loader 0x8c0291c0: round.pvr, winno0-9.pvr; task draw 0x8c028fd8): frame 0 "Round" 256 x 64, frames 1-10 the digits 0-9 (32 x 32 PLAYERCLEAR winno textures, stored transposed).
        rpaths = [os.path.join(png, L('ROUND.png'))] + [os.path.join(prs_png, f'PLAYERCLEAR_winno{i}.png') for i in range(10)]   # Flycast tag frame 3050 (VRAM 100c7b00, ARGB4444): the digits are PLAYERCLEAR's winno textures (same name as the loose WINNO PVRs, which differ), exact alpha match
        if all(os.path.exists(q) for q in rpaths):
            tiles = [Image.open(q).convert('RGBA') for q in rpaths]
            export_atlas(out, 'dc_battle_round', [tiles[0]] + [t.transpose(Image.Transpose.TRANSPOSE) for t in tiles[1:]])
    for src, name, src_dir in (
        ('TITLE_newtitle0.png', 'dlogo', prs_png),
        (L('PRESSSTART.png'), 'dpress', png),
        ('PUZZLEMENU_pzleft01.png', 'dc_puzzle_start', prs_png),
        ('PUZZLEMENU_pzleft02.png', 'dc_puzzle_cancel', prs_png),
        ('PUZZLEMENU_pzright.png', 'dc_puzzle_panel', prs_png),
        ('PUZZLEMENU_stage.png', 'dc_puzzle_stage', prs_png),
        ('BATTLEMODELS_s01.png', 'dc_cursor_bracket', prs_png),
        ('BATTLEMODELS_rue729.png', 'dc_roulette', prs_png),   # roulette drum labels, kept whole: game/app/roulette_labels.hpp cuts the faces
    ):
        if not src_dir: continue
        p = os.path.join(src_dir, src)
        if name == 'dlogo' and not os.path.exists(p):
            p = os.path.join(src_dir, '.__' + src)
        if not os.path.exists(p): continue
        im = Image.open(p).convert('RGBA')
        if name in ('dc_puzzle_start', 'dc_puzzle_cancel', 'dc_puzzle_panel'):
            im = im.transpose(Image.Transpose.ROTATE_270).transpose(Image.Transpose.FLIP_LEFT_RIGHT)
        # The bottom panel is two 256 x 96 quads of one texture (rows 0-95 and 96-191), so it keeps its full size.
        # The R/L Trigger panels are full 128 x 128 quads at (5, 32) and (5, 160) of 640 x 480 (Flycast frame 2390), so they keep their whole texture too.
        if name not in ('dc_roulette', 'dc_puzzle_panel', 'dc_puzzle_stage', 'dc_puzzle_start', 'dc_puzzle_cancel'): im = im.crop(im.getbbox())
        # Kept raw: the game samples these over UV 0..255/256 (panel halves 95/96 rows) itself with App::copyTexels, like the PowerVR, instead of a baked resample.
        w, h = im.size
        with open(os.path.join(out, name + '.tex.bin'), 'wb') as f: f.write(struct.pack('<2I', w, h)); f.write(im.tobytes())
        with open(os.path.join(out, name + '.frames.bin'), 'wb') as f: f.write(struct.pack('<I', 1)); f.write(struct.pack('<9f', 0, 0, 1, 1, 0, 0, 0, 0, 0))
        print(name, src, '%dx%d' % (w, h))
    # The Puzzle stage number uses the ten 64 x 64 glyph textures PUZZLECLEAR_new0..9 (stored rotated like the other menu sheets), one per digit.
    digits = [os.path.join(prs_png, f'PUZZLECLEAR_new{i}.png') for i in range(10)]
    if all(os.path.exists(d) for d in digits):
        atlas = Image.new('RGBA', (640, 64))
        for i, d in enumerate(digits):
            g = Image.open(d).convert('RGBA').transpose(Image.Transpose.ROTATE_270).transpose(Image.Transpose.FLIP_LEFT_RIGHT)
            atlas.paste(g, (i * 64, 0))
        with open(os.path.join(out, 'dc_puzzle_digits.tex.bin'), 'wb') as f: f.write(struct.pack('<2I', 640, 64)); f.write(atlas.tobytes())
        with open(os.path.join(out, 'dc_puzzle_digits.frames.bin'), 'wb') as f: f.write(struct.pack('<I', 1)); f.write(struct.pack('<9f', 0, 0, 1, 1, 0, 0, 0, 0, 0))
        print('dc_puzzle_digits 640x64')
    # The Puzzle level plate (the bubble sheet without its tail) and the five 256 x 32 difficulty labels (normal, hard, mania, original, special), stacked.
    def sheet(name, im):
        with open(os.path.join(out, name + '.tex.bin'), 'wb') as f: f.write(struct.pack('<2I', im.width, im.height)); f.write(im.tobytes())
        with open(os.path.join(out, name + '.frames.bin'), 'wb') as f: f.write(struct.pack('<I', 1)); f.write(struct.pack('<9f', 0, 0, 1, 1, 0, 0, 0, 0, 0))
        print(name, '%dx%d' % im.size)
    bubble = os.path.join(prs_png, 'PUZZLE_puzzlefukidasi.png')
    board = os.path.join(prs_png, 'PUZZLECLEAR_challengeboard.png')
    if os.path.exists(board):
        # The Puzzle plate/bubble texture (word 04046c00 in Flycast frame 2390) is this 278 x 42 bar with no tail. It starts at row 0 of the 512 x 64 texture: the Normal plate and the bubble, two quads of this texture, both start 2 rows too low with the bar at row 2 and align with it at row 0 (frame error 3.97 -> 3.04).
        plate = Image.new('RGBA', (512, 44))
        plate.paste(Image.open(board).convert('RGBA').crop((0, 0, 512, 42)), (0, 0))
        sheet('dc_puzzle_plate', plate)   # raw: the game samples it over UV 0..255/256 (version 15), see App::copyTexels
    elif os.path.exists(bubble): sheet('dc_puzzle_plate', Image.open(bubble).convert('RGBA').crop((0, 0, 512, 44)))
    names = [os.path.join(prs_png, f'PUZZLE_{n}.png') for n in ('normal', 'hard', 'mania', 'original', 'special')]
    if all(os.path.exists(n) for n in names):
        labels = Image.new('RGBA', (256, 32 * len(names)))
        for i, n in enumerate(names): labels.paste(Image.open(n).convert('RGBA'), (0, i * 32))   # raw: sampled over UV 0..255/256 at draw time (version 15)
        sheet('dc_puzzle_labels', labels)
    # The Puzzle pause screen (Flycast Puzzle pause frame): the two PAUSED board pieces (the square left one is stored rotated like the other menu sheets), the cat, the two speech bubbles
    # with their tips, and the RESUME and QUIT labels, packed into one 512 x 320 sheet; regions are fixed in main.cpp (dcPauseRegions).
    names = ['pauseboard0', 'pauseboard1', 'yellowneko', 'fukidasi10', 'fukidasi12', 'fukidasi9', 'fukidasi11', 'tudukeru', 'yameru']
    paths = {n: os.path.join(prs_png, f'PUZZLEPAUSE_{n}.png') for n in names}
    if all(os.path.exists(v) for v in paths.values()):
        rot = lambda im: im.transpose(Image.Transpose.ROTATE_270).transpose(Image.Transpose.FLIP_LEFT_RIGHT)
        pl = {n: Image.open(v).convert('RGBA') for n, v in paths.items()}
        atlas = Image.new('RGBA', (512, 512))
        for n, pos in (('pauseboard0', (0, 0)), ('pauseboard1', (256, 0)), ('yellowneko', (384, 0)), ('fukidasi10', (384, 128)), ('fukidasi12', (416, 128)),
                       ('fukidasi9', (0, 256)), ('fukidasi11', (128, 256)), ('tudukeru', (256, 256)), ('yameru', (384, 256))):
            atlas.paste(rot(pl[n]) if n == 'pauseboard0' else pl[n], pos)   # the 128 x 256 right piece is already upright
        # Below the pieces: the "Player 1" plate (PLAYERCLEAR_player1, 256 x 64, drawn when Battle or Challenge is paused) and the six Challenge title lines (256 x 32 each).
        plate = os.path.join(prs_png, 'PLAYERCLEAR_player1.png')
        if os.path.exists(plate): atlas.paste(Image.open(plate).convert('RGBA'), (0, 320))
        for i in range(6):
            t = os.path.join(prs_png, f'PUZZLEPAUSE_challengesetumei{i}.png')
            if os.path.exists(t): atlas.paste(Image.open(t).convert('RGBA'), (256, 320 + 32 * i))
        sheet('dc_pause', atlas)
    # The Battle pause score panels (BATTLEPAUSE_newwinbox1..8): four 128 x 128 panels (stored rotated like the other menu sheets) each followed by a 32 x 128 end piece
    # (upright as exported), in player order blue, orange, red, green, packed in one 640 x 128 sheet (160 px per player).
    boxes = [os.path.join(prs_png, f'BATTLEPAUSE_newwinbox{i}.png') for i in range(1, 9)]
    if all(os.path.exists(b) for b in boxes):
        rot = lambda im: im.transpose(Image.Transpose.ROTATE_270).transpose(Image.Transpose.FLIP_LEFT_RIGHT)
        atlas = Image.new('RGBA', (640, 128))
        for pl in range(4):
            atlas.paste(rot(Image.open(boxes[2 * pl]).convert('RGBA')), (160 * pl, 0))
            atlas.paste(Image.open(boxes[2 * pl + 1]).convert('RGBA'), (160 * pl + 128, 0))
        sheet('dc_pause_boxes', atlas)
    # The Team Battle pause score panels (TEAMPAUSE_teamwinbox1..4, already upright): 256 x 128 and 64 x 128 pieces side by side (blue and red team, then orange and green team).
    tb = [os.path.join(prs_png, f'TEAMPAUSE_teamwinbox{i}.png') for i in range(1, 5)]
    if all(os.path.exists(b) for b in tb):
        atlas = Image.new('RGBA', (640, 128))
        for b, x in zip(tb, (0, 256, 320, 576)): atlas.paste(Image.open(b).convert('RGBA'), (x, 0))
        sheet('dc_pause_team', atlas)
    # The pause win marks (Flycast Battle and Team Battle pause frames): 64 x 64 rockets, white (drawn grey for rounds not yet won) then blue, yellow (the orange player), red, green,
    # blue and red together (team 1) and yellow and green together (team 2), stored rotated like the other menu sheets.
    marks = [os.path.join(prs_png, f'PLAYERCLEAR_s064_lok_{n}.png') for n in ('white', 'blue', 'yellow', 'red', 'green', 'rebl', 'yegr')]
    if all(os.path.exists(m) for m in marks):
        atlas = Image.new('RGBA', (64 * len(marks), 64))
        for i, m in enumerate(marks):
            atlas.paste(Image.open(m).convert('RGBA').transpose(Image.Transpose.ROTATE_270).transpose(Image.Transpose.FLIP_LEFT_RIGHT), (64 * i, 0))
        sheet('dc_pause_marks', atlas)
    export_challenge_select(prs_png, png, out)
    export_dc_startup(prs_png, png, out)
    export_dc_vmu_select(prs_png, out)
    export_dc_battle_setup(prs_png, out)
    export_dc_help(prs_png, out)
    export_dc_options(prs_png, out)
    export_dc_help_pages(prs_png, out)
    export_dc_staffroll(prs_png, out)
    export_dc_editor(prs_png, out)
    export_dc_editor_files(prs_png, out)
    export_dc_editor_keyboard(prs_png, out)
    export_dc_char_edit(prs_png, png, out)
    export_dc_net(prs_png, png, out)
    export_dc_fallback_fonts(out)
    export_challenge_intro(prs_png, out)
    export_challenge_failure(prs_png, out)
    export_challenge_score(prs_png, out)
    export_win_rockets(prs_png, out)
    export_challenge_result(prs_png, out)
    export_player_sheet(prs_png, out, [f'YAJIRUSI_yp{i:02}.png' for i in range(1, 5)], 'dc_arrows')
    export_player_sheet(prs_png, out, [f'BATTLEMODELS_newk{i}.png' for i in range(1, 5)], 'dc_cursors', gutter=1)
    # The cursor trail quad at 0x8c013f7e maps U down and V across the board.
    export_player_sheet(prs_png, out, [f'BATTLEMODELS_newk{i}s.png' for i in range(1, 5)],
                        'dc_cursor_trail', transpose=True, gutter=1)
    export_battle_hud(prs_png, out)
    export_battle_result(prs_png, out)
    export_battle_fx(prs_png, out)

if __name__ == '__main__':
    if len(sys.argv) > 4: LANG = sys.argv[4]
    main(sys.argv[1], sys.argv[2], sys.argv[3] if len(sys.argv) > 3 else None)
