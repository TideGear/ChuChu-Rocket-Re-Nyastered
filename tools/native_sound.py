"""Plays the Dreamcast sound effects' register writes on the game program's own copy of the sound chip's voices (game/setup/sound_render.hpp).

tools/dc_sfx_render.py works out the writes with the disc's sound driver; its Python voices are the reference and are used for every cue that this
module does not return: where the program is missing or old, or for a format it refuses. tools/test_sound_render.py compares both bit for bit.
"""
import os
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
MAGIC = b'CCRSND1\0'
WRITE, ADVANCE, STOP_IF_SILENT = 0, 1, 2
DRIVER_AREA = 0x14000        # the driver's own program and state lie below; the bank tables and the samples above never change while a cue plays


class Recorder:
    """Stands in for VoiceEngine: notes what would be played."""
    def __init__(self, sound_ram, registers, lfo_phase=0):
        if lfo_phase:
            raise ValueError('Only the power-on LFO phase is recorded')
        self.ram, self.before, self.registers = sound_ram, bytes(sound_ram[DRIVER_AREA:]), bytes(registers)
        self.events, self.position = [], 0

    def write(self, at, size, value):
        self.events.append((WRITE, at, size, value))

    def render(self, count):
        self.position += count
        self.events.append((ADVANCE, self.position, 0, 0))
        return ()

    def audible(self):
        self.events.append((STOP_IF_SILENT, 0, 0, 0))
        return True


def program():
    """The game program beside this tools folder (a package), or in the source checkout's build folder."""
    name = 'ccr.exe' if os.name == 'nt' else 'ccr'
    return next((p for p in (HERE.parent / name, HERE.parent / 'build' / 'game' / name) if p.is_file()), None)


def play(source, target):
    if hasattr(sys, 'getandroidapilevel'):                   # setup runs inside the app: its library is loaded, and the call lets other threads run
        import ctypes
        run = ctypes.CDLL('libmain.so').ccr_render_sounds
        run.argtypes, run.restype = (ctypes.c_char_p, ctypes.c_char_p), ctypes.c_int
        return run(os.fsencode(source), os.fsencode(target)) == 0
    exe = program()
    if exe is None:
        return False
    env = dict(os.environ, CCR_HEADLESS='1', CCR_TICKS='1')  # a program from before this switch must not open its window
    return subprocess.run([str(exe), '--render-sound', source, target], env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                          stdin=subprocess.DEVNULL, timeout=600).returncode == 0


def render_cues(renderer, driver, mlt, cold, cues):
    """{cue: (16-bit stereo bytes, info)} for the cues that the program could play."""
    if not hasattr(sys, 'getandroidapilevel') and program() is None:
        return {}
    jobs, ram = [], None
    for cue in cues:
        made = []
        def record(*args):
            made.append(Recorder(*args))
            return made[0]
        try:
            frames, info = renderer.render_cue(driver, mlt, cue, cold, engine_type=record)
        except (NotImplementedError, ValueError):
            continue                                         # the Python voices may have ended the cue before this point
        if frames is None:
            continue
        rec = made[0]
        if bytes(rec.ram[DRIVER_AREA:]) != rec.before or (ram is not None and rec.before != ram):
            continue
        ram = rec.before
        jobs.append((cue, info, rec))
    if not jobs:
        return {}
    result = {}
    try:
        with tempfile.TemporaryDirectory(prefix='ccr-sound-') as folder:
            source, target = os.path.join(folder, 'writes.bin'), os.path.join(folder, 'sound.bin')
            with open(source, 'wb') as f:
                f.write(MAGIC + struct.pack('<I', len(jobs)) + bytes(DRIVER_AREA) + ram)
                for _, _, rec in jobs:
                    f.write(rec.registers + struct.pack('<I', len(rec.events)) + b''.join(struct.pack('<4I', *e) for e in rec.events))
            if not play(source, target):
                return {}
            data = Path(target).read_bytes()
    except (OSError, subprocess.SubprocessError, AttributeError):
        return {}
    at = len(MAGIC)
    if data[:at] != MAGIC:
        return {}
    for cue, info, rec in jobs:
        used, size = struct.unpack_from('<iI', data, at)
        pcm = data[at + 8:at + 8 + size]
        at += 8 + size
        if used < 0 or len(pcm) != size:
            continue
        kinds = [e[0] for e in rec.events[:used]]
        ticks = kinds.count(ADVANCE)
        info = dict(info, ticks=ticks, writes=kinds.count(WRITE), frames=size // 4, capped=ticks == info['ticks'])
        result[cue] = pcm, info
    return result
