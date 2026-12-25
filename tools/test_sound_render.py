"""The game program's sound chip voices (game/setup/sound_render.hpp) must play register writes exactly like the Python voices (tools/dc_sfx_render.py, tools/aica_pcm.py), which are the reference.
usage: test_sound_render.py <ccr program>. Uses made-up samples and writes, so no game files are needed; with the disc's files under local/ it also compares some of the game's own sounds."""
import random, struct, sys, unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import dc_sfx_render as R
import native_sound as N

ROOT = Path(__file__).resolve().parents[1]
PROGRAM = Path(sys.argv.pop(1)) if len(sys.argv) > 1 and Path(sys.argv[1]).is_file() else N.program()
DISC = next(iter(sorted(ROOT.glob('local/*/assets/dreamcast/files/ENGLISH'))), None)


def script(seed):
    """Random writes to a few voices: all three sample formats, loops, envelopes, filter, vibrato, tremolo, panning, key on/off, rewrites while playing."""
    r = random.Random(seed); events = []; now = 0
    def voice(v, on):
        kind = r.randrange(4); start = r.choice((0, r.randrange(200))); end = start + r.randrange(8, 3000)
        control = (0xc000 if on else 0x8000) | kind << 7 | r.choice((0, 0x200)) | (0x14 + r.randrange(8))
        if on and kind == 3: control &= ~0x80                                        # long-stream voices are refused at key-on
        words = {4: r.randrange(65536), 8: start, 0xc: end, 0x10: r.randrange(65536) | r.choice((0, 31)), 0x14: r.randrange(0x8000),
                 0x18: r.randrange(1024) | r.choice((14, 15, 0, 1, 2)) << 11, 0x1c: r.randrange(32) << 10 | r.randrange(3) << 8 | r.randrange(8) << 5 | r.randrange(3) << 3 | r.randrange(8) | r.choice((0, 0x8000)),
                 0x20: r.randrange(16) << 4, 0x24: r.randrange(16) << 8 | r.randrange(32), 0x28: r.randrange(64) << 8 | r.choice((0, 0x20, 0x40)) | r.randrange(32)}
        words.update({0x2c + 4 * i: r.choice((0x1ff8, r.randrange(0x2000))) for i in range(5)}); words.update({0x40: r.randrange(0x2000), 0x44: r.randrange(0x2000)})
        for at, value in words.items(): events.append((N.WRITE, v * 128 + at, r.choice((2, 4)), value))
        events.append((N.WRITE, v * 128, 4, control))
    for _ in range(14):
        v = r.randrange(4)
        action = r.randrange(4)
        if action < 2: voice(v, True)
        elif action == 2: events.append((N.WRITE, v * 128, 4, 0x8000 | r.randrange(0x400) & 0x37f))
        else:
            at, size = r.choice(((0x18, 2), (0x24, 1), (0x25, 1), (0x29, 1), (0x1c, 2), (0x14, 2), (0x34, 2)))
            events.append((N.WRITE, v * 128 + at, size, r.randrange(0x1000) & (1 << 8 * size) - 1 & ~0x300 if at == 0x1c else r.randrange(1 << (8 * size - 1))))
        if r.randrange(3): now += r.randrange(1, 900); events.append((N.ADVANCE, now, 0, 0))
    now += 500; events.append((N.ADVANCE, now, 0, 0))
    return events


def reference(ram, registers, events):
    engine, frames = R.VoiceEngine(ram, registers), []
    for kind, at, size, value in events:
        if kind == N.WRITE: engine.write(at, size, value)
        elif kind == N.ADVANCE: frames += engine.render(at - len(frames))
        elif not engine.audible(): break
    return b''.join(struct.pack('<hh', *(max(-32768, min(32767, v)) for v in pair)) for pair in frames)


class Voices(unittest.TestCase):
    def test_random_writes(self):
        import subprocess, tempfile
        r = random.Random(7); ram = bytearray(0x200000)
        ram[0x140000:0x1c0000] = r.randbytes(0x80000)
        jobs = [script(seed) for seed in range(120)]
        with tempfile.TemporaryDirectory(prefix='ccr-é-') as folder:                    # a folder name outside plain ASCII
            source, target = Path(folder, 'in.bin'), Path(folder, 'out.bin')
            source.write_bytes(N.MAGIC + struct.pack('<I', len(jobs)) + ram + b''.join(bytes(0x8000) + struct.pack('<I', len(j)) + b''.join(struct.pack('<4I', *e) for e in j) for j in jobs))
            self.assertEqual(subprocess.run([str(PROGRAM), '--render-sound', str(source), str(target)], timeout=60).returncode, 0)
            data = target.read_bytes()
            source.write_bytes(source.read_bytes()[:-5])                             # a cut file is refused
            self.assertNotEqual(subprocess.run([str(PROGRAM), '--render-sound', str(source), str(target)], timeout=60).returncode, 0)
        at, refused, loud = 8, 0, 0
        for seed, job in enumerate(jobs):
            used, size = struct.unpack_from('<iI', data, at); pcm = data[at + 8:at + 8 + size]; at += 8 + size
            try: expected = reference(ram, bytes(0x8000), job)
            except (ValueError, NotImplementedError): expected = None; refused += 1
            self.assertEqual(used, -1 if expected is None else len(job), seed)
            if expected is not None: self.assertTrue(pcm == expected, 'seed %d differs' % seed); loud += any(expected)
        self.assertGreater(loud, 60)

    @unittest.skipUnless(DISC and (DISC / 'CHU2_SE.MLT').is_file(), 'needs the extracted disc')
    def test_game_sounds(self):
        driver, mlt = (DISC / 'MANATEE.DRV').read_bytes(), (DISC / 'CHU2_SE.MLT').read_bytes(); cold = R.cold_state(driver, mlt); cues = [1, 7, 24, 60, 100]
        real, N.program = N.program, lambda: PROGRAM
        try: fast = N.render_cues(R, driver, mlt, cold, cues)
        finally: N.program = real
        for cue in cues:
            frames, info = R.render_cue(driver, mlt, cue, cold)
            self.assertEqual(fast[cue][1], info)
            self.assertTrue(fast[cue][0] == b''.join(struct.pack('<hh', *(max(-32768, min(32767, v)) for v in p)) for p in frames), cue)


if __name__ == '__main__':
    if PROGRAM is None: sys.exit('usage: test_sound_render.py <ccr program>')
    unittest.main()
