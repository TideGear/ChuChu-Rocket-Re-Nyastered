"""Compare HD Options labels after language selection and a portable restart.

The original selects its initial language from the system and hides row 5.
For Japanese compare the port's extra choice against HD starting in Japanese.
All writes go to a temporary portable installation.
"""
import argparse
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile

from hd_challenge_save_diff import decode
from ios_screens import LANGS, Pad


def original(target, taps, initial):
    pad = Pad(initial)
    switches = []

    def change(a):
        pad.lang = LANGS[pad.o.u32(pad.app + pad.LANGUAGE)]
        if a(1) != pad.sym('ccrpad0_' + pad.lang):
            raise ValueError('Unexpected ARM pack selection')
        pad.raw.clear()
        switches.append(pad.lang)

    pad.hook('BHLib_ChangeResourceLocale', change)
    pad.hook('BHLib_ReplaceTexture', lambda a: 0)
    screen = pad.screen('HelpOptionsScreen')
    pad.init(screen)
    cues = []
    for tick in range(168):
        if target != 5 and tick in taps:
            for kind in (0, 2):
                pad.touch(screen, *taps[tick], kind)
        pad.process(screen)
        calls = pad.render(screen)
        cues.extend((tick, cue) for kind, cue in pad.sounds if kind == 'sfx')
        pad.sounds.clear()
    if switches != ([] if target == initial else [LANGS[target]]) or pad.o.u32(screen + 0xa28) != 0:
        raise ValueError((target, switches))
    labels = ['PS %s %.1f %.1f %.3f %d' % (c[2], c[3], c[4], c[9], c[10])
              for c in calls if c[0] == 'text']
    if len(labels) != 6:
        raise ValueError('Unexpected number of Options labels')
    return labels, cues


def compare(args, target, reselect=False):
    row = (312 + 80 * target, 203 + 90 * target)
    taps = {40: (400, 375), 72: (400, 375), 104: row, 136: row, 160: (25, 748)}
    labels, expected = original(target, taps, target if reselect else 5)
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        exe = root / args.exe.name
        shutil.copy2(args.exe, exe)
        data = root / 'data'
        data.mkdir()
        options = data / 'options.bin'
        start = target if reselect else (0 if target == 5 else 5)
        options.write_bytes(bytes([start, 90, 110]))
        env = {k: v for k, v in os.environ.items() if not k.startswith('CCR_')}
        env.update(CCR_PORTABLE='1', CCR_USERDATA_TEST='1', CCR_PRESENTATION='mobile',
                   CCR_LAYOUT='tablet', CCR_NO_INTRO='1', CCR_SIZE='1024x768', CCR_UILOG='1',
                   CCR_SFX_LOG='1', CCR_AUDIO_TEST='1', SDL_AUDIODRIVER='dummy',
                   CCR_CLICKS=';'.join('%d:%d,%d' % (t, *xy) for t, xy in taps.items()))
        for step in ('switch', 'restart'):
            prefix = 'reselect-' if reselect else ''
            shot = (args.out or root) / (prefix + LANGS[target] + '-' + step + '.bmp')
            if step == 'restart':
                del env['CCR_CLICKS']
            env.update(CCR_TICKS='168' if step == 'switch' else '40', CCR_SHOT=str(shot))
            run = subprocess.run([exe, args.assets, 'OPTIONS'], cwd=root, env=env,
                                 capture_output=True, timeout=60, check=True)
            if not shot.is_file() or options.read_bytes() != bytes([target, 90, 110]):
                raise ValueError((step, target, 'capture or saved language and volumes'))
            actual = [decode(line) for line in run.stdout.splitlines() if line.startswith(b'PS ')]
            if len(actual) != 6 or not actual[3].startswith('PS Settings '):
                raise ValueError((step, target, 'missing labels'))
            for index in (0, 1, 2, 4, 5):  # Settings occupies the iPod player row.
                if actual[index] != labels[index]:
                    raise ValueError(ascii((step, target, index, actual[index], labels[index])))
            cues = [(int(t), int(n)) for n, t in re.findall(rb'sfx cue (\d+) at globalTime (\d+)', run.stderr)]
            if (step == 'restart' and cues) or (step == 'switch' and target != 5 and cues != expected):
                raise ValueError((step, target, cues, expected))
        print(LANGS[target], 'reselect' if reselect else 'switch', 'and restart match')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('exe', type=Path)
    parser.add_argument('assets', type=Path)
    parser.add_argument('--out', type=Path)
    args = parser.parse_args()
    args.assets = args.assets.resolve()
    if args.out:
        args.out = args.out.resolve()
        args.out.mkdir(parents=True, exist_ok=True)
    for target in range(6):
        compare(args, target)
        if target != 5:  # HD has no Japanese row to select again.
            compare(args, target, reselect=True)
