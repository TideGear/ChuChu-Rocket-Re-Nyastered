"""Check HD Battle's timer, voice banks and the port's mixed effects.

Run from the repository root with Unicorn, numpy and soundfile. Captures
isolated effects only, using the supplied HD app as the audio reference.
"""
import argparse
import os
from pathlib import Path
import re
import subprocess
import tempfile

import numpy as np
import soundfile as sf

from ios_screens import Pad


class Clock(Pad):
    def __init__(self):
        self.items = {}
        self.unloaded = []
        super().__init__()
        self.call(0x15188)
        self.hook('BHLib_ChangeResourceLocale', lambda a: 0)
        self.hook('BHLib_ReplaceTexture', lambda a: 0)
        self.hook('_ZN7AppData11loadStringsEv', lambda a: 0)
        self.hook('_Z15BattleCountInith', lambda a: self.banners.append(a(0)))
        self.hook('_Z10BGM_Changeii', lambda a: 0)
        self.hook('_Z21RL_GetRoulette4Statusv', lambda a: self.roulette)

    def hook(self, name, fn):
        # Run the ARM group loader but intercept the actual FMOD file loads.
        if name == '_ZN7AppData12loadSFXGroupEi':
            return
        if name == '_ZN7AppData14unloadSFXGroupEi':
            fn = lambda a: self.unloaded.append(a(1))
        if name == '_ZN7AppData7loadSFXEPK9AudioItem':
            def fn(a):
                item = a(1)
                self.items[self.o.u32(item)] = self.cstr(self.o.u32(item + 8))
        super().hook(name, fn)

    def switch(self, language):
        self.items.clear()
        self.unloaded.clear()
        self.call('_ZN7AppData9setLocaleEi', self.app, language)
        if self.unloaded != [1, 2] or sorted(self.items) != list(range(29, 40)):
            raise ValueError('Expected reload of Ingame and Roulette groups only')
        self.call('_ZN7AppData12loadSFXGroupEi', self.app, 0)
        if self.items[24] != 'sfx/024.ogg':
            raise ValueError('Unexpected HD effect for cue 24')

    def check_network_setup(self):
        # NGI_SetGameTimer with the ordinary one-, two- and three-minute
        # rules. The separate byte override bypasses this branch.
        o = self.o
        o.write(o.u32(0x28094) + 1, b'\0')
        rule = o.u32(o.u32(0x28098)) + 8
        duration = o.u32(o.u32(0x280a0))
        for state, values in [(0, (60, 120, 180)), (0x36, (30, 60, 90))]:
            o.write(self.app + self.STATE, state.to_bytes(4, 'little'))
            for index, units in enumerate(values):
                o.write(rule, index.to_bytes(4, 'little'))
                self.call(0x27ffc)
                bcd = int(f'{units // 60}{units % 60:02}', 16) << 8
                if o.u32(duration) != units or o.u32(o.u32(0x18194) + 8) != bcd:
                    raise ValueError((state, index, 'unexpected initial timer'))
        self.hook('_ZN5Comms17resetSendCountersEv', lambda a: 0)

    def warning(self, seconds, network=False):
        # FB_Exe_GAME has distinct local and network implementations.
        self.banners = []
        self.sounds.clear()
        units = seconds // 2 if network else seconds
        bcd = int(f'{units // 60}{units % 60:02}', 16) << 8
        self.call(0x18124, bcd + 2)
        for tick, self.roulette in enumerate((1, 2, 0, 0, 0)):
            self.call(0x26bb4 if network else 0x1c1b4)
            if tick <= 3 and self.o.u32(self.o.u32(0x18194) + 8) != bcd + min(2, 3 - tick):
                raise ValueError('Unexpected clock value through roulette')
            expected = [] if tick < 3 else [{120: 5, 60: 4, 30: 3}[seconds]]
            if len(self.sounds) != len(expected) or self.banners != expected:
                raise ValueError((seconds, tick, self.banners, self.sounds))
        cue = {120: 29, 60: 30, 30: 31}[seconds]
        if self.sounds != [('sfx', cue)]:
            raise ValueError((seconds, network, self.sounds))
        return self.items[cue]


def check_clip(args, env, cue, path, tmp):
    capture = tmp / 'effect.raw'
    subprocess.run([args.exe, args.assets, 'battle', '0', '1'], check=True, timeout=40,
                   env=dict(env, CCR_PLAY_SFX=str(cue), CCR_AUDIO_CAPTURE=str(capture)), capture_output=True)
    app, = Path('analysis/extracted/ios_hd10/Payload').glob('*.app')
    # Four samples of 126.ogg exceed full scale. libsndfile's direct
    # int16 conversion wraps them, whereas the game's decoder saturates.
    raw, rate = sf.read(app / path)
    if rate != 44100 or raw.ndim != 1:
        raise ValueError(f'Unexpected reference format for {path}')
    mixed = np.fromfile(capture, dtype='<i2').reshape(-1, 2)
    if not np.array_equal(mixed[:, 0], mixed[:, 1]):
        raise ValueError('Mono effect differs between channels')
    # Each callback writes 1024 stereo frames. Check the entire recording,
    # allowing silent callbacks on either side and decoder rounding.
    pcm = np.clip(np.rint(raw * 32768), -32768, 32767)
    expected = np.trunc(pcm * (100 / 255)).astype(np.int32)
    actual = mixed[:, 0].astype(np.int32)
    start = int(np.argmax(abs(actual) > 512)) - int(np.argmax(abs(expected) > 512))
    if start < 0 or start % 1024 or start + len(expected) > len(actual):
        raise ValueError(f'{path}: missing or misaligned audio')
    actual[start:start + len(expected)] -= expected
    peak = abs(actual).max()
    if peak > 2:
        raise ValueError(f'{path}: peak PCM error {peak}')
    print(path, len(expected), 'frames, peak PCM error', peak)


def main(args):
    clock = Clock()
    network = Clock()
    network.check_network_setup()
    with tempfile.TemporaryDirectory() as folder:
        tmp = Path(folder)
        env = {k: v for k, v in os.environ.items() if not k.startswith('CCR_')}
        env.update(CCR_TEST_SAVE_DIR=folder, CCR_SOUND_SOURCE='mobile', CCR_PRESENTATION='mobile',
                   CCR_NO_INTRO='1', CCR_AUDIO_TEST='1', CCR_SFX_LOG='1', SDL_AUDIODRIVER='dummy',
                   CCR_SHOT=str(tmp / 'battle.bmp'), CCR_TICKS='185')
        for language, code in [(5, 'ja'), (0, 'en')]:
            clock.switch(language)
            network.switch(language)
            env['CCR_LANG'] = code
            for seconds, look, layout in [(120, 'mobile', 'pad'), (60, 'mobile', 'phone'), (30, 'dreamcast', 'pad')]:
                path = clock.warning(seconds)
                if network.warning(seconds, network=True) != path:
                    raise ValueError('HD local and network warning files disagree')
                cue = int(Path(path).stem.lstrip('J'))
                env.update(CCR_PRESENTATION=look, CCR_LAYOUT=layout)
                if args.out:
                    env['CCR_SHOT'] = str(args.out / f'{look}-{layout}-{code}.bmp')
                # Leave a second after the 120-frame intro for START to clear.
                env['CCR_ROUND_FRAMES'] = str(seconds * 60 + 62)
                run = subprocess.run([args.exe, args.assets, 'battle', '0', '1'], env=env,
                                     capture_output=True, check=True, timeout=40)
                heard = re.findall(rb'sfx cue (12[567]) at globalTime (\d+)', run.stderr)
                if heard != [(str(cue).encode(), b'181')]:
                    raise ValueError((seconds, code, heard, run.stderr[-180:]))
                check_clip(args, env, cue, path, tmp)
            check_clip(args, env, 24, clock.items[24], tmp)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('exe', type=Path)
    parser.add_argument('assets', type=Path)
    parser.add_argument('--out', type=Path)
    args = parser.parse_args()
    if args.out:
        args.out.mkdir(parents=True, exist_ok=True)
    main(args)
