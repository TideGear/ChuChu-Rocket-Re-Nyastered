"""Exercise both scrolling Challenge Select implementations and compare Retina with the port.

The HD machine mismatch is simulated on a tablet framebuffer. Its text positions,
font indices and preview bounds differ from Retina. Never reuse Retina verdicts for HD.
"""
import argparse
import os
from pathlib import Path
import re
import subprocess
import tempfile

from ios_screens import Pad, Retina, u2f


def trace(d, case, distance):
    # HD handleInput 0x38cc0, Retina 0x3d4ec. Only moves feed the scroll accumulator.
    hd = d.device == -3
    off = 0 if hd else 12
    s = d.screen('ChallengeSelectScreen')
    d.sounds.clear()
    d.init(s)
    x, y = (100, 150) if hd else (200, 300)
    buttons = {'back': (20, 745 if hd else 600),
               'ok': (1000, 745) if hd else (920, 600),
               'preview': (300, 160) if hd else (600, 320)}
    clicks = []
    for tick in range(33):
        if tick == 31:
            dest = y - distance
            d.touch(s, x, y, 0)
            d.touch(s, x, dest, 1)
            d.touch(s, x, dest, 2)
            clicks.append(f'31:{x},{y}>{x},{dest}')
        if tick == 32 and case in buttons:
            bx, by = buttons[case]
            for kind in (0, 2):
                d.touch(s, bx, by, kind)
            clicks.append(f'32:{bx},{by}')
        d.process(s)
        calls = d.render(s)
    selected = d.o.u32(s + 0xa24)
    scroll = u2f(d.o.u32(s + off + 0xa60))
    state = d.o.u32(d.app + d.STATE)
    text = [c for c in calls if c[0] == 'text']
    print(d.device, d.lang, case, 'row', selected, 'offset', scroll, hex(state), d.sounds)
    active = 0x29 if hd else 0x2c
    if len(text) != 32 or state != active + int(case in buttons):
        raise ValueError((case, len(text), state))
    return ';'.join(clicks), text, list(d.sounds)


def port(args, lang, case, clicks, text, sounds, mode='CHALLENGE_SELECT', column=None):
    with tempfile.TemporaryDirectory(dir=args.out) as tmp:
        shot = args.out / f'{lang}-{case}.bmp'
        env = {k: v for k, v in os.environ.items() if not k.startswith('CCR_')}
        env.update(CCR_TEST_SAVE_DIR=tmp, CCR_SHOT=str(shot), CCR_HEADLESS='1',
                   CCR_LAYOUT='phone', CCR_SIZE='960x640', CCR_LANG=lang,
                   CCR_PRESENTATION='mobile', CCR_NO_INTRO='1', CCR_TICKS='33',
                   CCR_UILOG='1', CCR_CLICKS=clicks, CCR_AUDIO_TEST='1',
                   CCR_SFX_LOG='1', SDL_AUDIODRIVER='dummy')
        if column is not None:
            env['CCR_TICKS'] = '243'
        if mode == 'OPTIONS':
            env['CCR_CHARACTER_STYLE'] = '0'
        r = subprocess.run([args.exe, args.assets, mode], env=env,
                           capture_output=True, check=True, timeout=90)
        actual = [line.decode('ascii') for line in r.stdout.splitlines() if line.startswith(b'text ')]
        if column is not None:
            actual = [line for line in actual if line.startswith('text 1 ') and
                      line.rsplit(' ', 8)[1] == f'{column:.2f}' and line.endswith(' 1')]
        heard = [('song', int(n)) for n in re.findall(rb'tick \d+: song (\d+)', r.stdout)]
        heard += [('sfx', int(n)) for n in re.findall(rb'sfx cue (\d+)', r.stderr)]
        expected = []
        for c in text:
            label = ''.join(ch if ord(ch) < 128 else f'<{ord(ch):x}>' for ch in c[2])
            expected.append('text %d %s %.2f %.2f %d %d %d %d %.3f %d' % (c[1], label, *c[3:11]))
        if expected != actual or (sounds is not None and heard != sounds) or not shot.is_file():
            print('port', len(actual), heard, 'original', len(expected), sounds)
            print(next(((a, b) for a, b in zip(expected, actual) if a != b), ''))
            return False
        return True


def other_lists(args):
    # 1.1.2 StageSelectScreen 0xdc68, HelpOptionsScreen 0x24bf0 and
    # PlayerSelectScreen::handleSettingsPaneInput 0x35860 use the same float snap.
    failures = 0
    for screen, mode, entry, x, count in [
            ('StageSelectScreen', 'STAGES', None, 106, 25),
            ('HelpOptionsScreen', 'OPTIONS', (500, 480), 96, 3),
            ('PlayerSelectScreen', 'BATTLE', (920, 600), 96, 25)]:
        d = Retina(5, cleared=mode == 'OPTIONS')
        s = d.screen(screen)
        d.init(s)
        clicks = []
        for tick in range(243):
            if tick == 180 and entry:
                for kind in (0, 2):
                    d.touch(s, *entry, kind)
                clicks.append(f'180:{entry[0]},{entry[1]}')
            if tick == 240:
                d.touch(s, 200, 300, 0)
                d.touch(s, 200, 249, 1)
                d.touch(s, 200, 249, 2)
                clicks.append('240:200,300>200,249')
            d.process(s)
            calls = d.render(s)
        rows = [c for c in calls if c[0] == 'text' and c[1] == 1 and c[3] == x and c[10] == 1]
        if len(rows) != count:
            raise ValueError((screen, len(rows)))
        print(screen, 'row two', rows[1][4])
        failures += not port(args, 'ja', mode, ';'.join(clicks), rows, None, mode, x)
    return failures


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('exe', type=Path)
    parser.add_argument('assets', type=Path)
    parser.add_argument('out', type=Path)
    args = parser.parse_args()
    args.out = args.out.resolve()
    args.out.mkdir(parents=True, exist_ok=True)
    failures = other_lists(args)
    for lang in (0, 5):
        hd_cues = {}
        for d in (Pad(lang, unknown=True), Retina(lang)):
            hd = d.device == -3
            threshold = (9 if hd else 26) if lang else (12 if hd else 24)
            step = 100 if hd else 200
            for name, distance in [('below', threshold - 1), ('half', threshold),
                                   ('locked', step * 6), ('back', 0), ('ok', step),
                                   ('preview', step)]:
                result = trace(d, name, distance)
                if hd:
                    hd_cues[name] = result[2]
                else:
                    if hd_cues[name] != result[2]:
                        raise ValueError((name, hd_cues[name], result[2]))
                    failures += not port(args, d.lang, name, *result)
    return bool(failures)


if __name__ == '__main__':
    raise SystemExit(main())
