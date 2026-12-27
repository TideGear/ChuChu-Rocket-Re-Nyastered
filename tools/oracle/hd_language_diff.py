"""Compare the five visible HD language labels through the Options touch route.

The port also offers Japanese. Report the extra row separately and test
that the supplied HD program ignores touches there in all six locales.
"""
import argparse
import os
from pathlib import Path
import re
import subprocess
import tempfile

from hd_challenge_save_diff import decode
from ios_screens import Pad


def compare(args, language):
    pad = Pad(language)
    screen = pad.screen('HelpOptionsScreen')
    pad.init(screen)
    for tick in range(104):
        if tick in (40, 72):
            for kind in (0, 2):
                pad.touch(screen, 400, 375, kind)
        pad.process(screen)
        calls = pad.render(screen)
    if pad.o.u32(screen + 0xa28) != 2 or pad.o.read(screen + 0xf4, 1) != b'\x01':
        raise ValueError('HD did not enter the expected language menu')
    expected = ['PS %s %.1f %.1f %.3f %d' % (c[2], c[3], c[4], c[9], c[10])
                for c in calls if c[0] == 'text']
    if len(expected) != 5 or pad.sounds != [('song', 5), ('sfx', 0), ('sfx', 2)]:
        raise ValueError('Unexpected label count or entry cues')
    selected = pad.o.u32(screen + 0xa08)
    for _ in range(2):
        for kind in (0, 2):
            pad.touch(screen, 700, 640, kind)
        for _ in range(32):
            pad.process(screen)
            pad.render(screen)
    if pad.o.u32(screen + 0xa08) != selected or pad.o.u32(pad.app + pad.LANGUAGE) != language or len(pad.sounds) != 3:
        raise ValueError('HD responded to the hidden sixth row')
    with tempfile.TemporaryDirectory() as tmp:
        shot = (args.out or Path(tmp)) / (pad.lang + '-language.bmp')
        env = {k: v for k, v in os.environ.items() if not k.startswith('CCR_')}
        env.update(CCR_SHOT=str(shot), CCR_TEST_SAVE_DIR=tmp, CCR_PRESENTATION='mobile',
                   CCR_LAYOUT='pad', CCR_LANG=pad.lang, CCR_NO_INTRO='1', CCR_SIZE='1024x768',
                   CCR_TICKS='104', CCR_UILOG='1', CCR_SFX_LOG='1', CCR_AUDIO_TEST='1',
                   SDL_AUDIODRIVER='dummy', CCR_CLICKS='40:400,375;72:400,375')
        run = subprocess.run([args.exe, args.assets, 'OPTIONS'], env=env,
                             capture_output=True, check=True, timeout=90)
        actual = [decode(line) for line in run.stdout.splitlines() if line.startswith(b'PS ')]
        if not shot.is_file() or actual[:5] != expected:
            raise ValueError(ascii((pad.lang, expected, actual)))
        if re.findall(rb'sfx cue (\d+) at globalTime (\d+)', run.stderr) != [(b'0', b'40'), (b'2', b'72')]:
            raise ValueError('Port menu entry cues differ')
        extra = b'RT 545.0 613.0 335 60' in run.stdout
        print(pad.lang, 'five labels and both tap cues match, port sixth bar:', extra)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('exe', type=Path)
    parser.add_argument('assets', type=Path)
    parser.add_argument('--out', type=Path)
    args = parser.parse_args()
    if args.out:
        args.out.mkdir(parents=True, exist_ok=True)
    for language in range(6):
        compare(args, language)
