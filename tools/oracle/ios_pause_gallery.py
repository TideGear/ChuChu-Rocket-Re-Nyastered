"""Replay iPad and Retina pause selection with the original screen routines, offline."""
from pathlib import Path

from ios_lobby_gallery import Packed, Tablet


def game(device, name):
    d = device()
    if device is Packed:
        d.call('_Z11FI_LoadMapsv', n=50000000)
        d.call('_Z18FI_loadPuzzleLevelibP11PzStageData', 0, 1, 0, n=50000000)
    else:
        d.call(next(k for k in d.syms if 'FI_LoadAllMap' in k), 0, n=50000000)
    d.call('_Z16NGI_GameInfoInitv')
    d.call('_Z9StarsConsv')
    d.ptr = d.screen(name + 'GameScreen', 0x20000)
    d.init(d.ptr)
    return d


def objectives(device):
    for stage, label in [(1, 'B1'), (2, 'C1'), (3, 'D1'), (4, 'E1'), (24, 'Final')]:
        d = game(device, 'Challenge')
        d.folder = Path('private/ios_objectives')
        d.folder.mkdir(parents=True, exist_ok=True)
        # ChallengeInit resets the active stage. Pass the selector's value to
        # LevelSelect at HD 383ae / Retina 3c592. No earned unlock.
        field, getter = (('current_level', '_Z17GA_GetStageNumberv') if device is Tablet
                         else ('_ZN4Core13current_stageE', '_Z14GA_GetStageNumv'))
        d.o.write(d.sym(field), stage.to_bytes(4, 'little'))
        # The render pass normally clears the list (HD 19de0, Retina 18c1c).
        # Do that on skipped frames so the intro cannot persist under pause.
        clear = next(k for k in d.syms if 'clearRendernodeList' in k)
        paused = next(k for k in d.syms if 'PA_IsPaused' in k)
        # Take Final just after the 108-frame countdown, before the
        # 3D effects that the software renderer cannot reproduce.
        stop = 470 if stage == 24 else 600
        for frame in range(stop + 51):
            if frame in (340, 342):
                d.touch(d.ptr, 450, 350, frame-340)
            if frame in (stop, stop+2):
                d.touch(d.ptr, 30, 610 if device is Packed else 708, frame-stop)
            d.process(d.ptr)
            if frame == stop+50:
                assert d.call(getter) == stage, (device.version, label)
                assert d.call(paused) == 1, (device.version, label)
                d.shot(label + ' pause')
            elif frame in (300, stop-10):
                d.shot(label + (' intro' if frame == 300 else ' play'))
            else:
                d.call(clear)
        print(device.version, label, flush=True)


def pause(device, name, offset):
    # HD handleInput at 12e68 and 384d4. The screen owns the selection
    # byte, the shared pause controller owns the simulation freeze.
    # Retina 109f4 and 3c72c use the same flags 16 bytes later.
    if device is Packed:
        offset += 16
    d = game(device, name)
    d.wait(140)
    paused = next(k for k in d.syms if 'PA_IsPaused' in k)

    def check(resume, frozen):
        assert d.o.read(d.ptr + offset, 1) == bytes([resume])
        assert d.call(paused) == frozen

    def tap(x, y):
        d.tap(x, y)
        d.wait(33)

    pause_y = 610 if device is Packed else 708
    check(1, 0)
    if device is Packed:
        d.wait(190)
        if name == 'Puzzle':
            tap(42, 35)
            d.wait(48)
        else:
            tap(450, 350)
            d.wait(205)
    elif name == 'Puzzle':
        d.wait(130)
        tap(48, 42)
        d.wait(22)
    else:
        tap(470, 320)
        d.wait(147)
    check(1, 0)
    tap(30, pause_y)
    check(1, 1)
    tap(700, 350)
    check(0, 1)
    d.shot(name + ' quit selected')
    tap(240, 350)
    check(1, 1)
    tap(240, 350)
    check(1, 0)
    tap(30, pause_y)
    check(1, 1)
    tap(700, 350)
    check(0, 1)
    tap(700, 350)
    check(0, 0)
    print(d.version, name, 'pause, select, resume, reopen and quit passed')


if __name__ == '__main__':
    Tablet.folder.mkdir(parents=True, exist_ok=True)
    for device in (Packed, Tablet):
        objectives(device)
        pause(device, 'Puzzle', 0xa21)
        pause(device, 'Challenge', 0xa20)
