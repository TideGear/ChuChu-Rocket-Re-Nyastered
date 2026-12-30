"""Capture offline Network, Homepage and Puzzle Edit from repo root."""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile


def capture(state, name, buttons, frame, *, shorten=False):
    root = Path('private/dcnetwork')
    root.mkdir(exist_ok=True)
    work = Path(tempfile.mkdtemp(dir=root))
    shutil.copytree('local/dcsys', work / 'sys')
    (work / 'save').mkdir()
    env = {k: v for k, v in os.environ.items() if not k.startswith(('FLY_', 'FLYHOST_', 'FLYCAST_'))}
    if shorten:
        # Shorten the battle clock in this isolated Flycast run only.
        env['FLY_POKE_ONCE'] = '3000:1ae8e0=400'
    if state:
        env['FLYHOST_STATE'] = str(Path('local/modecap', state).resolve())
    args = ['build/game/flyhost.exe',
            str(Path('local/handoff-check/flycast-reference/flycast_libretro.dll').resolve()),
            work / 'sys', work / 'save', 'local/dc_ref/disc/ChuChu Rocket! (USA) (En,Ja,Fr,De,Es).cue',
            str(frame + 3), work / name, str(frame), buttons]
    print(name, work)
    with (work / 'log').open('w') as log:
        subprocess.run(args, stdout=log, stderr=subprocess.STDOUT, env=env, check=True, timeout=180)
    (work / f'{name}_{frame:05}.bmp').replace(root / f'{name}.bmp')


if __name__ == '__main__':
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
