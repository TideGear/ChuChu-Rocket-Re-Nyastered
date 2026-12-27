"""Compare HD Challenge Select's full screen loop against a headless port with the same save.

Run from the repository root with the local HD original, Unicorn, and prepared tablet assets.
Only the VMU's challenge fields are transferred, in a fresh temporary save directory.
"""
import argparse
import os
from pathlib import Path
import re
import struct
import subprocess
import tempfile

from ios_screens import Pad


def original(p, stages, taps, ticks):
    # VMU::initChallenge 0x37054, clearChallenge 0x37090. Time remaining is BCD.
    p.call('_ZN3VMU13initChallengeEv')
    for stage in stages:
        remaining = (60 if stage == 24 else 30) - stage - 1
        p.call('_ZN3VMU14clearChallengeEii', stage, (remaining // 10 << 12) | (remaining % 10 << 8))
    # isChallengeCleared reads the mask at +8, getChallengeTime reads 25 words at +12.
    data = p.o.u32(p.o.u32(0x370ec))
    save = bytes(p.o.read(data + 8, 104))
    values = struct.unpack('<26I', save)
    if values[0] != sum(1 << stage for stage in stages) or values[1:] != tuple(
            i + 1 if i in stages else 0 for i in range(25)):
        raise ValueError('HD VMU fields disagree with the requested progress')
    p.sounds.clear()
    s = p.screen('ChallengeSelectScreen')
    p.init(s)
    for tick in range(ticks):
        if tick in taps:
            for kind in (0, 2):
                p.touch(s, *taps[tick], kind)
        p.process(s)
        # HD writes the preview hit box at +0x1438 during render, not init.
        calls = p.render(s)
    expected = []
    for call in calls:
        if call[0] == 'quad':
            _, image, frame, x, y, w, h, r, g, b, alpha, *rest = call
            if (r, g, b) != (255, 255, 255) or rest != [0., 1., 1., '']:
                raise ValueError(('unexpected tint or transform', call))
            expected.append('RT %.1f %.1f %d %d %d %d %d' % (x, y, w, h, alpha, int(image, 16), frame))
        elif call[0] == 'text':
            expected.append('PS %s %.1f %.1f %d %d %d %d %.3f %d' % call[2:11])
        elif call[0] == 'fill' and call[5:8] == (0, 0, 0):
            expected.append('FR %d %d %d %d %d' % (*call[1:5], call[8]))
        else:
            raise ValueError(call)
    return save, expected, list(p.sounds)


def decode(line):
    # The port stores Japanese font indices in two nonzero bytes (App::hdText16).
    if line.startswith(b'PS ') and line[3] in range(1, 5):
        label, tail = line[3:].split(b' ', 1)
        glyphs = ''.join(chr((label[i] - 1) * 128 + label[i+1] - 128) for i in range(0, len(label), 2))
        return 'PS ' + glyphs + ' ' + tail.decode('ascii')
    return line.decode('latin1')


def compare(args, p, name, stages, taps, ticks):
    save, expected, sounds = original(p, stages, taps, ticks)
    label = p.lang + '-' + name
    with tempfile.TemporaryDirectory() as tmp:
        path = Path(tmp) / 'challenge.bin'
        path.write_bytes(save)
        shot = (args.out or Path(tmp)) / (label + '.bmp')
        env = {k: v for k, v in os.environ.items() if not k.startswith('CCR_')}
        env.update(CCR_SHOT=str(shot), CCR_TEST_SAVE_DIR=tmp, CCR_PRESENTATION='mobile',
                   CCR_LAYOUT='pad', CCR_LANG=p.lang, CCR_NO_INTRO='1', CCR_SIZE='1024x768',
                   CCR_TICKS=str(ticks), CCR_UI_IMAGE_IDS='1', CCR_UILOG='1', CCR_SFX_LOG='1',
                   CCR_AUDIO_TEST='1', SDL_AUDIODRIVER='dummy',
                   CCR_CLICKS=';'.join('%d:%d,%d' % (t, *xy) for t, xy in taps.items()))
        run = subprocess.run([args.exe, args.assets, 'CHALLENGE_SELECT'], env=env,
                             capture_output=True, check=True, timeout=90)
        if not shot.is_file():
            raise ValueError('No screen capture')
        if path.read_bytes() != save:
            raise ValueError('Selection changed the save')
        actual = [decode(line) for line in run.stdout.splitlines() if line.startswith((b'RT ', b'PS ', b'FR '))]
        heard = [('song', int(n)) for n in re.findall(rb'tick \d+: song (\d+)', run.stdout)]
        heard += [('sfx', int(n)) for n in re.findall(rb'sfx cue (\d+)', run.stderr)]
    if actual != expected or sounds != heard:
        print(label, 'HD', len(expected), sounds, 'port', len(actual), heard)
        for i, (a, b) in enumerate(zip(expected, actual)):
            if a != b:
                print('first difference', i, ascii(a), ascii(b))
                break
        return False
    print(label, len(expected), 'calls,', len(stages), 'clears,', sounds)
    return True


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('exe', type=Path)
    parser.add_argument('assets', type=Path)
    parser.add_argument('--out', type=Path)
    args = parser.parse_args()
    if args.out:
        args.out.mkdir(parents=True, exist_ok=True)
    cases = [
        ('fade-in', (), {10: (300, 270)}, 30),
        ('locked', (0, 3, 8, 23), {31: (460, 410)}, 32),
        ('open', range(24), {31: (460, 410)}, 32),
        ('complete', range(25), {}, 31),
        ('preview', range(25), {31: (300, 270), 32: (600, 450)}, 33),
        ('repeat', (2,), {31: (350, 270), 32: (350, 270)}, 40),
        ('fourth', (3,), {31: (400, 270)}, 32),
        ('fifth', (4,), {31: (460, 270)}, 32),
        ('back', (3,), {31: (400, 270), 32: (20, 745)}, 62),
    ]
    failures = 0
    for language in range(6):
        pad = Pad(language)
        for case in (cases if language in (0, 5) else [cases[3]]):
            failures += not compare(args, pad, *case)
    raise SystemExit(bool(failures))
