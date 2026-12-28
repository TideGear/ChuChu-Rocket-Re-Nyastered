"""Compare Puzzle and Challenge loading screens with HD 1.0 and Retina 1.1.2."""
import argparse
import os
from pathlib import Path
import re
import subprocess
import tempfile

from ios_screens import Pad, Retina


def original(d, challenge, costume):
    hd = isinstance(d, Pad)
    d.o.write(d.app + (0x4f if hd else 0x4b), bytes([costume]))
    d.sounds.clear()
    s = d.screen('ChallengeGameScreen' if challenge else 'PuzzleGameScreen')
    d.init(s)
    state = d.o.u32(d.app + d.STATE)
    frames = []
    for tick in range(1, 130):
        d.process(s)
        phase = d.o.u32(d.app + d.STATE) - state
        if phase == 2:
            if tick != len(frames) + 32 or (not challenge and ('song', 9) not in d.sounds):
                raise ValueError((tick, len(frames), d.sounds))
            return frames
        calls = d.render(s)
        if d.sounds or (phase == 1 and calls):
            raise ValueError((phase, calls, d.sounds))
        if phase == 0:
            if [c[0] for c in calls] != ['fill', 'text', 'quad', 'quad']:
                raise ValueError(calls)
            if [c[2] for c in calls[2:]] != [tick % 20, tick % 11]:
                raise ValueError(('animation', tick, calls[2:]))
            frames.append(calls)
    raise ValueError('loading never finished')


def log_lines(calls, hd, ja):
    _, text, cat, mouse = calls
    if hd:
        yield b'black 255'
        label = bytearray()
        for ch in text[2]:
            g = ord(ch)
            if g == 10:
                label.append(124)
            elif ja:
                label.extend([1 + g // 128, 128 + g % 128])
            else:
                label.append(g)
        yield b'PS %s %.1f %.1f %.3f %d' % (bytes(label), *text[3:5], *text[9:11])
    else:
        label = ''.join('|' if ch == '\n' else ch if ord(ch) < 128 else f'<{ord(ch):x}>' for ch in text[2])
        yield ('text %d %s %.2f %.2f %d %d %d %d %.3f %d' % (text[1], label, *text[3:11])).encode()
    for c in (cat, mouse):
        if c[7:] != (255, 255, 255, 255, 0., 1., 1., ''):
            raise ValueError(c)
        if hd:
            yield b'RT %d %d %.4f %.4f %d %d' % (int(c[1], 16), *c[2:7])
        else:
            yield ('quad %s %d %.2f %.2f %.2f %.2f %d %d %d %d' % c[1:11]).encode()


def compare(args, d, challenge, costume):
    hd = isinstance(d, Pad)
    frames = original(d, challenge, costume)
    mode = 'CHALLENGE_SELECT' if challenge else 'STAGES'
    layout = 'pad' if hd else 'phone'
    name = f'{layout}-{mode}-{d.lang}-{costume}'
    print(name, len(frames), 'original updates')
    ticks = [42, len(frames)] if costume or d.lang == 'ja' else [1, 11, 20, 42, len(frames)]
    if not challenge and not costume:
        ticks += [len(frames) + 31, len(frames) + 32]
    for t in ticks:
        with tempfile.TemporaryDirectory(dir=args.out) as tmp:
            shot = args.out / f'{name}-{t}.bmp'
            env = {k: v for k, v in os.environ.items() if not k.startswith('CCR_')}
            env.update(CCR_TEST_SAVE_DIR=tmp, CCR_SHOT=str(shot), CCR_HEADLESS='1',
                       CCR_LAYOUT=layout, CCR_SIZE='1024x768' if hd else '960x640',
                       CCR_LANG=d.lang, CCR_PRESENTATION='mobile', CCR_NO_INTRO='1',
                       CCR_CHARACTER_STYLE=str((0, 2, 1)[costume]), CCR_UILOG='1',
                       CCR_TICKS=str(62 + t), CCR_CLICKS='31:600,450', CCR_AUDIO_TEST='1',
                       SDL_AUDIODRIVER='dummy')
            run = subprocess.run([args.exe, args.assets, mode], env=env,
                                 capture_output=True, check=True, timeout=90)
            if not shot.is_file():
                raise ValueError(name)
            songs = re.findall(rb'tick (\d+): (?:song (\d+)|music stopped)', run.stdout)
            expected = [(b'0', b''), (b'30', b'5'), (b'61', b'')]
            if t == len(frames) + 32:
                expected.append((str(61 + t).encode(), b'9'))
            if songs != expected:
                raise ValueError((name, t, songs, expected))
            if t <= len(frames):
                lines = [line.rstrip() for line in run.stdout.splitlines()
                         if line.startswith((b'black ', b'PS ', b'RT ', b'text ', b'quad '))]
                ref = list(log_lines(frames[t-1], hd, d.lang == 'ja'))
                if ref != lines:
                    raise ValueError((name, t, ref, lines[:5]))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('exe', type=Path)
    parser.add_argument('assets', type=Path)
    parser.add_argument('out', type=Path)
    args = parser.parse_args()
    args.out = args.out.resolve()
    args.out.mkdir(parents=True, exist_ok=True)
    for cls in (Pad, Retina):
        for language in (0, 5):
            d = cls(language)
            for challenge in (False, True):
                for costume in (range(3) if language == 0 else [0]):
                    compare(args, d, challenge, costume)
