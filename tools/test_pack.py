"""The pack for another device (game/setup/pack.hpp, PackImport.java): what goes in, what stays out, and that any ZIP reader gets the same bytes back. usage: test_pack.py [ccr program]"""
import json, os, random, re, subprocess, sys, tempfile, unittest, zipfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import native_sound, prepare
from extract_all import needed

ROOT = Path(__file__).resolve().parents[1]
PROGRAM = Path(sys.argv.pop(1)).resolve() if len(sys.argv) > 1 and Path(sys.argv[1]).is_file() else native_sound.program()


class Pack(unittest.TestCase):
    def test_round_trip(self):
        r = random.Random(4)
        flat = lambda n: b''.join(bytes([r.randrange(256)]) * r.randrange(1, 700) for _ in range(n))
        repeated = b''.join(r.choice([b'mouse', b'cat', b'rocket!!']) + r.randbytes(r.randrange(3)) for _ in range(60000))
        far = r.randbytes(32768); contents = [b'', b'a', b'abc', b'aaaa', b'a' * 259, b'ab' * 5000, r.randbytes(70000), flat(3000), repeated, far + far + b'x' + far, bytes(range(256)) * 40, bytes(3 << 20)]
        for d in (1, 2, 3, 4, 5, 255, 256, 257, 384, 385, 512, 513, 24576, 24577, 32767, 32768): b = r.randbytes(d); contents.append((b * (40000 // d + 2))[:max(2 * d, 1500)])
        names = ['battle_stages.bin', 'gba/special.bin', 'dreamcast/models.bin', 'dreamcast/audio/track04.wav', 'dreamcast/sfx/ja/cue024.wav', 'dreamcast/files/1ST_READ.BIN', 'dreamcast/files/ENGLISH/KEY_STAGE000.BIN',
                 'ios/A/audio_song/1.wav', 'ios/A/ccrpad/0872.bin', 'android/B/audio_sfx/1.wav', 'setup_version.txt'] + ['ret_all/%02d.tex.bin' % i for i in range(40)]
        working = ['dreamcast/files/ENGLISH/CAT.PRS', 'dreamcast/png/A.png', 'dreamcast/prs_fr/x.bin', 'ios/A/ccrphn/0872.bin', 'ios/A/ccrpad/0001.bin', 'android/B/libccrjni/main/0000.bin']
        saves = list(prepare.SAVE_FILES) + [d + '/deep/er.bin' for d in prepare.SAVE_FOLDERS]
        with tempfile.TemporaryDirectory(prefix='ccr-pack-') as folder:
            assets = Path(folder, 'assets'); files = {}
            for i, name in enumerate(names): files[name] = contents[i % len(contents)]
            for name in list(files) + working + saves:
                Path(assets, name).parent.mkdir(parents=True, exist_ok=True); Path(assets, name).write_bytes(files.get(name, b'not for the pack'))
            Path(folder, 'manifest.json').write_text('{"game_files": "C:/Users/me"}')
            for name in names + working: self.assertEqual(needed(tuple(name.split('/'))), name in names, name)
            target = Path(folder, 'x.ccrpack'); env = dict(os.environ, CCR_HEADLESS='1')
            run = subprocess.run([str(PROGRAM), str(assets), '--pack', str(target)], env=env, capture_output=True, text=True, timeout=60)
            self.assertEqual(run.returncode, 0, run.stdout + run.stderr)
            with zipfile.ZipFile(target) as z:
                self.assertEqual(z.namelist()[0], 'pack.json'); self.assertIsNone(z.testzip())
                self.assertEqual(sorted(z.namelist()[1:]), sorted('assets/' + n for n in files))
                for name, data in files.items(): self.assertTrue(z.read('assets/' + name) == data, name)
                self.assertEqual(json.loads(z.read('pack.json')), {'ccrpack': 1, 'files': len(files), 'bytes': sum(map(len, files.values()))})
            self.assertLess(target.stat().st_size, sum(map(len, files.values())) // 3)
            self.assertEqual(sorted(p.name for p in Path(folder).iterdir()), ['assets', 'manifest.json', 'x.ccrpack'])
            empty = Path(folder, 'empty'); empty.mkdir()
            self.assertEqual(subprocess.run([str(PROGRAM), str(empty), '--pack', str(Path(folder, 'y'))], env=env, capture_output=True, timeout=60).returncode, 1)
            self.assertFalse(Path(folder, 'y').exists())

    def test_android_keeps_the_same_saves(self):
        java = (ROOT / 'android/app/src/main/java/com/renyastered/ccr/PackImport.java').read_text(encoding='utf-8')
        for name, kept in (('SAVE_FILES', prepare.SAVE_FILES), ('SAVE_FOLDERS', prepare.SAVE_FOLDERS)):
            self.assertEqual(tuple(re.findall(r'"([^"]+)"', re.search(name + r' = Arrays\.asList\(([^)]*)\)', java)[1])), kept)


if __name__ == '__main__':
    if PROGRAM is None: sys.exit('usage: test_pack.py <ccr program>')
    unittest.main()
