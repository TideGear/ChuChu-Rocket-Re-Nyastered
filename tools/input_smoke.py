#!/usr/bin/env python3
"""Keyboard reachability smoke test for the Dreamcast screens: does each screen react to Down, Right and Enter at all?

usage: input_smoke.py <assets dir> [--exe build/game/ccr.exe] [--only NAME]
For every screen it renders a headless frame after N ticks with no input and again after the keys, and reports screens whose frame did not
change (a screen that ignores the keyboard is the failure the user reported on 2026-12-01). Uses the CCR_KEYS / CCR_KEY_TICK / CCR_SHOT test
hooks (never opens a visible window or audio). A changed frame proves the key was handled, not that it did the right thing: read the frames
(local/input-smoke/) and compare the behaviour with the original's input handler before calling a screen done."""
import os, subprocess, sys
from PIL import Image, ImageChops

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SCREENS = [  # name, ticks, key sequences to try (CCR_KEYS letters: D U L R down/up/left/right, E enter, T tab, others literal)
    ('MENU', 300, ['D', 'R', 'DD', 'E']),
    ('HELP', 300, ['D', 'R', 'E']),
    ('OPTIONS', 300, ['D', 'R', 'E']),
    ('CHALLENGE_SELECT', 300, ['D', 'R', 'L', 'E']),
    ('STAGES', 300, ['D', 'R', 'L', 'E']),
    ('BATTLE', 300, ['D', 'R', 'E', 'T']),
    ('TEAM_BATTLE', 300, ['D', 'R', 'E', 'T']),
    ('DC_EDIT', 300, ['D', 'R', 'E']),
    ('DC_VMU_SELECT', 300, ['D', 'E']),
    ('PUZZLE', 300, ['R', 'D', 'a', 'E']),
    ('CHALLENGE', 1000, ['R', 'D', 'a', 'w']),
]


def render(exe, assets, name, ticks, keys, out):
    env = dict(os.environ, CCR_PRESENTATION='dreamcast', CCR_SHOT=out, CCR_TICKS=str(ticks), SDL_AUDIODRIVER='dummy', CCR_SIZE='640x480', CCR_GPU='1')
    if keys:
        env['CCR_KEYS'] = keys; env['CCR_KEY_TICK'] = str(max(1, ticks // 2))
    subprocess.run([exe, assets, name], env=env, capture_output=True, timeout=300)
    return Image.open(out).convert('RGB') if os.path.exists(out) else None


def main():
    a = sys.argv[1:]
    if not a: print(__doc__); return 2
    assets = a[0]
    exe = a[a.index('--exe') + 1] if '--exe' in a else os.path.join(ROOT, 'build/game/ccr.exe')
    only = a[a.index('--only') + 1] if '--only' in a else ''
    outdir = os.path.join(ROOT, 'local', 'input-smoke'); os.makedirs(outdir, exist_ok=True)
    dead = 0
    for name, ticks, seqs in SCREENS:
        if only and only not in name: continue
        base = render(exe, assets, name, ticks, '', os.path.join(outdir, f'{name}_base.bmp'))
        if base is None: print(f'{name:18} could not render'); continue
        reacted = []
        for seq in seqs:
            img = render(exe, assets, name, ticks, seq, os.path.join(outdir, f'{name}_{seq}.bmp'))
            if img is not None and ImageChops.difference(base, img).getbbox(): reacted.append(seq)
        status = 'reacts to ' + ', '.join(reacted) if reacted else 'IGNORES ALL KEYS TRIED'
        if not reacted: dead += 1
        print(f'{name:18} {status}   (tried {", ".join(seqs)})')
    print(f'{dead} screen(s) ignored every key')
    return 1 if dead else 0


if __name__ == '__main__':
    sys.exit(main())
