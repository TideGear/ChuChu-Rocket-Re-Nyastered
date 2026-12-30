"""Capture offline Network, Homepage and VMU puzzles from repo root."""
import os
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile


def install_pack(work, pack):
    # Both retail packs occupy CHU_CHU__D00 (8c0219ac). Only edit the
    # fresh system copy made by capture. Leave all allocated blocks alone.
    src = Path('Original Game Files/Dreamcast/DLC') / pack
    payload = src.with_suffix('.VMS').read_bytes()
    name = src.with_suffix('.VMI').read_bytes()[88:100]
    if name != b'CHU_CHU__D00' or len(payload) != 75 * 512:
        raise ValueError(f'Unexpected VMU pack: {pack}')
    card = work / 'sys/dc/vmu_save_A1.bin'
    data = bytearray(card.read_bytes())
    if len(data) != 256 * 512 or struct.unpack_from('<6H', data, 255*512+70) != (254, 1, 253, 13, 5, 200):
        raise ValueError('Expected a standard 200-block VMU')
    entries = [block*512+i for block in range(253, 240, -1) for i in range(0, 512, 32)]
    if any(data[i] and data[i+4:i+16] == name for i in entries):
        raise ValueError('Download slot already occupied')
    slot = next(i for i in entries if not data[i])
    fat = 254 * 512
    free = [i for i in range(199, -1, -1) if struct.unpack_from('<H', data, fat+2*i)[0] == 0xfffc]
    if len(free) < 75:
        raise ValueError('Insufficient free VMU blocks')
    for index, block in enumerate(free[:75]):
        data[block*512:(block+1)*512] = payload[index*512:(index+1)*512]
        struct.pack_into('<H', data, fat+2*block, free[index+1] if index < 74 else 0xfffa)
    struct.pack_into('<BBH12s8sHHI', data, slot, 0x33, 0, free[0], name, data[-464:-456], 75, 0, 0)
    card.write_bytes(data)


def capture(state, name, buttons, frame, *, shorten=False, pack=None, unlock_at=None):
    root = Path('private/dcnetwork')
    root.mkdir(exist_ok=True)
    work = Path(tempfile.mkdtemp(dir=root))
    shutil.copytree('local/dcsys', work / 'sys')
    if pack:
        install_pack(work, pack)
    (work / 'save').mkdir()
    env = {k: v for k, v in os.environ.items() if not k.startswith(('FLY_', 'FLYHOST_', 'FLYCAST_'))}
    if shorten:
        # Shorten the battle clock in this isolated Flycast run only.
        env['FLY_POKE_ONCE'] = '3000:1ae8e0=400'
    if unlock_at is not None:
        # 8c02b508 reads the low 24 clear bits. Only change isolated RAM after E4.
        env['FLY_POKE_ONCE'] = f'{unlock_at}:22d824=ffffff'
    if state:
        env['FLYHOST_STATE'] = str(Path('local/modecap', state).resolve())
    shots = {frame: name} if isinstance(frame, int) else frame
    if 'VMU read' in shots.values():
        shots = {t: output for t, output in shots.items() if output != 'VMU read'}
        shots.update({t: 'VMU read' for t in range(3171, 3331, 4)})
    args = ['build/game/flyhost.exe',
            str(Path('local/handoff-check/flycast-reference/flycast_libretro.dll').resolve()),
            work / 'sys', work / 'save', 'local/dc_ref/disc/ChuChu Rocket! (USA) (En,Ja,Fr,De,Es).cue',
            str(max(shots) + 3), work / name, ','.join(map(str, sorted(shots))), buttons]
    print(name, work)
    with (work / 'log').open('w') as log:
        subprocess.run(args, stdout=log, stderr=subprocess.STDOUT, env=env, check=True, timeout=180)
    waiting = 'VMU read' in shots.values()
    for tick, output in shots.items():
        image = work / f'{name}_{tick:05}.bmp'
        if output == 'VMU read':
            # Card timing varies. Require the orange loading dialog over the grid.
            if not waiting:
                continue
            from PIL import Image
            with Image.open(image) as frame_image:
                r, g, b = frame_image.getpixel((52, 220))[:3]
            if not (r > 230 and 140 < g < 220 and b < 40):
                continue
            waiting = False
        prefix = 'pack_' if pack else ''
        shutil.copyfile(image, root / f'{prefix}{output}.bmp')
    if waiting:
        raise RuntimeError('Missed VMU read dialog')


def pack_frames(pack):
    shots = {3840: pack, 3940: pack+' intro', 4180: pack+' planning'}
    if pack == 'PuzzleP':
        shots = {1770: 'Pack prompt', 1990: 'Pack extraction', 3210: 'VMU read', **shots}
    return shots


def capture_packs():
    # Prompt 8c07feb8 and extraction 8c07ff8c delay the menu. Allow the
    # Original page to finish reading the card before advancing to Download.
    buttons = ('START@1350-1360;START@1510-1520;DOWN@1800-1804;DOWN@1840-1844;DOWN@1880-1884;'
               'START@1950-1960;R2@2210-2214;R2@2260-2264;R2@2310-2314;R2@2360-2364;DOWN@2660-2664;'
               'DOWN@2700-2704;DOWN@2740-2744;START@2790-2794;R2@3070-3074;'
               'R2@3120-3124;R2@3170-3174;R2@3500-3504;B@3880-3884')
    for pack in ('PuzzleP', 'DEPuzzle'):
        capture(None, pack, buttons, pack_frames(pack), pack=pack)
    capture_pack_titles(buttons.rsplit(';', 1)[0])


def capture_pack_titles(selector):
    # The 5-column grid moves twelve positions with Down, Down, Right, Right.
    moves = ['DOWN', 'DOWN', 'RIGHT', 'RIGHT'] * 2
    keys = ';'.join(f'{key}@{3880+30*i}-{3884+30*i}' for i,key in enumerate(moves))
    for pack in ('PuzzleP', 'DEPuzzle'):
        capture(None, pack, selector+';'+keys, {3995: pack+' 13', 4160: pack+' 25'}, pack=pack)


def challenge_teams():
    buttons = ('START@1350-1360;START@1510-1520;DOWN@1800-1804;DOWN@1840-1844;START@1950-1960;'
               'RIGHT@2200-2204;RIGHT@2240-2244;RIGHT@2280-2284;RIGHT@2320-2324;'
               'DOWN@2440-2444;DOWN@2560-2564;DOWN@2680-2684;DOWN@2800-2804')
    capture(None, 'teams', buttons, {**{2400+120*i: f'Challenge E{i+1}' for i in range(4)}, 2880: 'Challenge Final'}, unlock_at=2770)


def challenge_objectives():
    # 8c02b508 gates the last cell, 8c01a174 handles Start during play.
    for stage, label in [(1, 'B1'), (2, 'C1'), (3, 'D1'), (4, 'E1'), (24, 'Final')]:
        route = ['RIGHT'] * (stage % 5) + ['DOWN'] * (stage // 5)
        keys = ''.join(f'{key}@{20+40*i}-{24+40*i};' for i, key in enumerate(route))
        keys += 'B@360-364;B@600-604;START@760-764'
        capture('../dc_ref/cs1/p_02100.state', 'objective' + label, keys,
                {510: label+' intro', 750: label+' play', 800: label+' pause'},
                unlock_at=280 if stage == 24 else None)


if __name__ == '__main__':
    challenge_objectives()
    # The saved A1 pause starts on Resume. 8c01a316 moves to Quit on Right.
    capture('../dc_ref/cp1/p_02700.state', 'Challenge quit selected', 'RIGHT@15-19', 36)
    challenge_teams()
    capture_packs()
    start = 'START@1350-1360;START@1510-1520;'
    battle = start + 'B@1820-1824;START@2020-2024;START@2170-2174'
    capture(None, 'round', battle, 2250)
    capture(None, 'countdown', battle, 3080, shorten=True)
    select = start + 'DOWN@1800-1804;DOWN@1840-1844;DOWN@1880-1884;START@1950-1960'
    puzzle = select + ';R2@2210-2214'
    route = select + ';B@2210-2214;UP@2570-2574;UP@2600-2604;UP@2630-2634;LEFT@2650-2654;X@2680-2684'
    capture(None, 'placed', route, 2720)
    capture(None, 'hard', puzzle, 2450)
    capture(None, 'original', puzzle + ';R2@2260-2264', 2610)
    capture(None, 'download', puzzle + ';R2@2260-2264;R2@2310-2314;R2@2360-2364', 2610)

    # Mode 9 (8c034ffe). Confirm the player count only. Never confirm a dial attempt.
    capture('d5/m_02250.state', 'connect', 'B@15-19', 65)
    # Mode 10 (8c04ffc0) hands off to Dream Passport. Exit the VM prompt
    # to view the local DPWWW/INDEX.HTM movie. Leave Enter untouched.
    capture('d6/m_02290.state', 'vm', '', 180)
    capture('d6/m_02290.state', 'homepage', 'A@30-34', 180)

    # A fresh boot keeps the editor's VMU present. Move from (3,3) to (11,8)
    # and toggle south then east (libretro B then A) in FUN_8c031f0a.
    route = Path('local/modecap/wl/keys.txt').read_text().split(';B@2580')[0]
    moves = ['DOWN'] * 5 + ['RIGHT'] * 8 + ['B', 'A']
    keys = ';'.join(f'{b}@{2580+i*20}-{2584+i*20}' for i, b in enumerate(moves))
    capture(None, 'open_edges', route + ';' + keys, 2870)
