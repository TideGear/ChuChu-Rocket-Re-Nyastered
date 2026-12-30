"""Capture the disc's offline Network and Homepage entry points from repo root."""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile


def capture(state, name, buttons, frame):
    root = Path('private/dcnetwork')
    root.mkdir(exist_ok=True)
    work = Path(tempfile.mkdtemp(dir=root))
    shutil.copytree('local/dcsys', work / 'sys')
    (work / 'save').mkdir()
    env = {k: v for k, v in os.environ.items() if not k.startswith(('FLY_', 'FLYHOST_', 'FLYCAST_'))}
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
    # Mode 9 (8c034ffe). Confirm the player count only. Never confirm a dial attempt.
    capture('d5/m_02250.state', 'connect', 'B@15-19', 65)
    # Mode 10 (8c04ffc0) hands off to Dream Passport. Exit the VM prompt
    # to view the local DPWWW/INDEX.HTM movie. Leave Enter untouched.
    capture('d6/m_02290.state', 'vm', '', 180)
    capture('d6/m_02290.state', 'homepage', 'A@30-34', 180)
