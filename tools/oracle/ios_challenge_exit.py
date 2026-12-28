"""Compare Challenge Select music requests across the original screen switch and the port."""
import argparse
import os
from pathlib import Path
import re
import struct
import subprocess
import tempfile

from ios_screens import Pad, Retina


def original(d, tap, back):
    hd = isinstance(d, Pad)
    current = 0xb if hd else 0xc
    destination = (4 if back else 0x12) if hd else (5 if back else 0x13)
    screen = d.screen('ChallengeSelectScreen')
    d.init(screen)
    slot = d.app + d.STATE - 24
    d.o.write(slot, struct.pack('<III', screen, current, current))
    events = []
    for tick in range(62):
        if tick == 31:
            for kind in (0, 2):
                d.touch(screen, *tap, kind)
        d.process(screen)
        d.render(screen)
        if d.o.u32(slot + 8) != (current if tick < 61 else destination):
            raise ValueError(('wrong destination', tick, d.o.u32(slot + 8)))
        if tick == 61:
            # Execute drawView's switch check, virtual destructor and pointer clear.
            # Stop before the switch table constructs the next screen.
            begin, end = (0x9390, 0x93c4) if hd else (0x4f84e, 0x4f88e)
            d.uc.emu_start(begin | 1, end, count=10000)
            if d.o.u32(slot):
                raise ValueError('drawView did not clear the current screen')
        events.extend((tick, *event) for event in d.sounds)
        d.sounds.clear()
    if events != [(30, 'song', 5), (31, 'sfx', 3 if back else 2), (61, 'stop')]:
        raise ValueError(events)
    return [event for event in events if event[1] != 'sfx']


def compare(args, layout, back):
    pad = layout == 'pad'
    tap = ((20, 745) if pad else (20, 600)) if back else (600, 450)
    expected = original(Pad() if pad else Retina(), tap, back)
    label = layout + ('-back' if back else '-start')
    with tempfile.TemporaryDirectory(dir=args.out) as tmp:
        shot = args.out / (label + '.bmp')
        env = {k: v for k, v in os.environ.items() if not k.startswith('CCR_')}
        env.update(CCR_TEST_SAVE_DIR=tmp, CCR_SHOT=str(shot), CCR_HEADLESS='1',
                   CCR_LAYOUT=layout, CCR_SIZE='1024x768' if pad else '960x640',
                   CCR_PRESENTATION='mobile', CCR_NO_INTRO='1', CCR_TICKS='80',
                   CCR_CLICKS='31:%d,%d' % tap, CCR_AUDIO_TEST='1', SDL_AUDIODRIVER='dummy')
        run = subprocess.run([args.exe, args.assets, 'CHALLENGE_SELECT'], env=env,
                             capture_output=True, check=True, timeout=90)
        changes = re.findall(rb'tick (\d+): (?:song (\d+)|music stopped)', run.stdout)
        events = [(int(t), 'song', int(n)) if n else (int(t), 'stop')
                  for t, n in changes if t != b'0' or n]
        print(label, 'original', expected, 'port', events)
        return shot.is_file() and expected == events


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('exe', type=Path)
    parser.add_argument('assets', type=Path)
    parser.add_argument('out', type=Path)
    args = parser.parse_args()
    args.out = args.out.resolve()
    args.out.mkdir(parents=True, exist_ok=True)
    results = [compare(args, layout, back) for layout in ('pad', 'phone') for back in (False, True)]
    raise SystemExit(not all(results))
