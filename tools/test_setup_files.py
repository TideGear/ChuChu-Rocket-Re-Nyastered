"""tools/setup_files.txt is what every package (Windows, Linux, macOS, Android) ships for setup: it must hold each script and data file that setup can reach, and nothing that is missing."""
import ast, json, re, subprocess, sys, tempfile, unittest
from pathlib import Path

TOOLS = Path(__file__).resolve().parent


def reachable():
    seen, todo = {'prepare.py'}, ['prepare.py']
    while todo:
        found = set()
        for node in ast.walk(ast.parse((TOOLS / todo.pop()).read_text(encoding='utf-8'))):
            if isinstance(node, ast.Import): found |= {a.name.split('.')[0] + '.py' for a in node.names}
            elif isinstance(node, ast.ImportFrom) and node.module: found.add(node.module.split('.')[0] + '.py')
            elif isinstance(node, ast.Constant) and isinstance(node.value, str) and re.fullmatch(r'[\w-]+(\.[\w-]+)+', node.value):   # run_tool('x.py') and data files opened by name
                found |= {folder + node.value for folder in ('', 'data/', 'fonts/')}
        for name in found:
            if name not in seen and (TOOLS / name).is_file():
                seen.add(name)
                if name.endswith('.py'): todo.append(name)
    return seen


class SetupFiles(unittest.TestCase):
    def test_everything_setup_uses_is_packaged(self):
        listed = set((TOOLS / 'setup_files.txt').read_text().split())
        self.assertGreater(len(reachable()), 40)
        self.assertEqual(sorted(reachable() - listed), [])
        self.assertEqual([f for f in sorted(listed) if not (TOOLS / f).is_file()], [])

    def test_setup_keeps_everything_the_game_saves(self):
        import prepare
        game = (TOOLS.parent / 'game' / 'app' / 'main.cpp').read_text(encoding='utf-8', errors='replace')
        names = {n for part in re.findall(r'saveDir \+ ([^;]{0,90})', game) for n in re.findall(r'"/([\w.]+)', part)}
        names |= set(re.findall(r'"/(puzzle_edit)/', game))
        names.remove('gba_char_slot'); names |= {f'gba_char_slot{i}.bin' for i in range(8)}   # the game adds the number
        self.assertGreater(len(names), 8)
        self.assertEqual(sorted(names - set(prepare.SAVE_FILES) - set(prepare.SAVE_FOLDERS)), [])
        windows = (TOOLS / 'prepare.ps1').read_text(encoding='utf-8')
        for word, kept in (('name', prepare.SAVE_FILES), ('dir', prepare.SAVE_FOLDERS)):
            self.assertEqual(tuple(re.findall(r"'([^']+)'", re.search(r'foreach \(\$%s in ([^)]*)\)' % word, windows)[1])), kept)

    def test_setup_leaves_every_file_the_game_reads(self):
        """extract_all.py --only-needed removes the unpacked archives; what the game opens in those folders must stay."""
        from extract_all import needed, remove_working_files
        code = '\n'.join(p.read_text(encoding='utf-8', errors='replace') for folder in ('app', 'core') for p in sorted((TOOLS.parent / 'game' / folder).glob('*.[ch]pp')))
        fixed = set(re.findall(r'"(?:%s)?/((?:dreamcast|ios|android)/[^"]+)"', code))
        self.assertGreaterEqual(len(fixed), 6)
        self.assertEqual([f for f in sorted(fixed) if not needed(tuple(f.split('/')))], [])
        # folders of the phone versions that the game searches; a new one must be added to needed() and here
        self.assertEqual(sorted(set(re.findall(r'"(ccrp\w+|audio_\w+)"', code))), ['audio_sfx', 'audio_song', 'ccrpad'])
        keep = ['dreamcast/models.bin', 'dreamcast/audio/track04.wav', 'dreamcast/sfx/ja/cue024.wav', 'dreamcast/files/1ST_READ.BIN', 'dreamcast/files/ENGLISH/KEY_STAGE000.BIN',
                'ios/A/audio_song/1.wav', 'ios/A/audio_sfx/1.wav', 'ios/A/ccrpad/0872.bin', 'ios/A/ccrpad/0873.bin', 'android/B/audio_song/1.wav', 'ret_all/img/x.png', 'gba/special.bin', 'setup_version.txt']
        gone = ['dreamcast/files/ENGLISH/CAT.PRS', 'dreamcast/files/FRENCH/KEY_STAGE000.BIN', 'dreamcast/prs/CAT/a.bin', 'dreamcast/pvr_png/A.png', 'ios/A/ccrpad/0001.bin', 'ios/A/ccrphn/0872.bin', 'android/B/ccrpad/0872.bin']
        with tempfile.TemporaryDirectory() as folder:
            for name in keep + gone: Path(folder, name).parent.mkdir(parents=True, exist_ok=True); Path(folder, name).write_text('x')
            remove_working_files(folder)
            self.assertEqual(sorted(p.relative_to(folder).as_posix() for p in Path(folder).rglob('*') if p.is_file()), sorted(keep))

    def test_working_folder(self):
        """--work: extraction happens in the other folder, only the result reaches the shared one, and nothing is left behind, also after a failure."""
        import prepare
        from unittest import mock
        with tempfile.TemporaryDirectory() as folder:
            cache, game, work = Path(folder, 'cache'), Path(folder, 'game'), Path(folder, 'work'); game.mkdir(); (work / ('prepare-' + 'c' * 32)).mkdir(parents=True)
            for result in (0, 1):
                def extract(cmd, **_):
                    new = Path(cmd[cmd.index('--cache') + 1]); self.assertEqual(new.parent, work); self.assertIn('--only-needed', cmd)
                    (new / 'assets' / 'deep' / 'er').mkdir(parents=True); (new / 'work').mkdir(); (new / 'work' / 'big').write_text('x'); (new / 'assets' / 'deep' / 'er' / 'a.bin').write_text('new %d' % result)
                    (new / 'manifest.json').write_text(json.dumps({'playable_modes': ['Puzzle'], 'inputs': []})); return result
                with mock.patch.dict(sys.modules, {'PIL': mock.Mock()}), mock.patch.object(subprocess, 'call', extract), mock.patch.object(sys, 'argv', ['prepare.py', '--game-files', str(game), '--cache', str(cache), '--work', str(work)]), mock.patch('builtins.print'):
                    self.assertEqual(prepare.main(), result)
                self.assertEqual((cache / 'assets' / 'deep' / 'er' / 'a.bin').read_text(), 'new 0')
                self.assertEqual([p.name for p in work.iterdir()], [] if sys.platform != 'win32' else [p.name for p in work.iterdir() if p.name.endswith('c' * 32)])
                self.assertEqual([p.name for p in cache.glob('prepare-*')], [])

    def test_copying_moves_the_bar(self):
        """--work: the copy to the shared folder goes on from where the conversion ended, in the form SetupActivity reads."""
        import prepare
        from unittest import mock
        java = (TOOLS.parent / 'android/app/src/main/java/com/renyastered/ccr/SetupActivity.java').read_text(encoding='utf-8')
        form = re.compile(re.search(r'STEP = Pattern\.compile\("(.+?)"\);', java)[1].replace('\\\\', '\\'))
        with tempfile.TemporaryDirectory() as folder, mock.patch.object(prepare, 'say') as say:
            source = Path(folder, 'a'); (source / 'deep').mkdir(parents=True)
            for i in range(60): (source / 'deep' / ('%d.bin' % i)).write_bytes(b'x' * i)
            prepare.copy_tree(source, Path(folder, 'b'), prepare.moving(0))
            self.assertEqual(sorted(p.name for p in Path(folder, 'b', 'deep').iterdir()), sorted(p.name for p in (source / 'deep').iterdir()))
            found = [form.match(call.args[0]) for call in say.call_args_list]
            self.assertTrue(all(found)); at = [float(m[1]) for m in found]
            self.assertEqual(at, sorted(at)); self.assertGreater(at[0], prepare.WORK_SHARE); self.assertLess(at[0], prepare.WORK_SHARE + 0.05); self.assertAlmostEqual(at[-1], 0.99)

    def test_android_asks_for_the_version_setup_writes(self):
        java = (TOOLS.parent / 'android/app/src/main/java/com/renyastered/ccr/CcrActivity.java').read_text(encoding='utf-8')
        written = re.search(r"'setup_version.txt'\)\.write_text\('(\d+)'", (TOOLS / 'extract_all.py').read_text(encoding='utf-8'))[1]
        self.assertEqual(re.search(r'SETUP_VERSION = (\d+);', java)[1], written)

    def test_running_setup_again_keeps_saves(self):
        import prepare
        from unittest import mock
        with tempfile.TemporaryDirectory() as folder:
            cache, game = Path(folder, 'cache'), Path(folder, 'game'); game.mkdir()
            old = cache / 'assets'; (old / 'puzzle_edit').mkdir(parents=True)
            for name in prepare.SAVE_FILES: (old / name).write_text('mine ' + name)
            (old / 'puzzle_edit' / 'CCRE01.VMS').write_text('my puzzle'); (old / 'stale.bin').write_text('old')

            def extract(cmd, **_):
                new = Path(cmd[cmd.index('--cache') + 1]); (new / 'assets').mkdir()
                (new / 'assets' / 'fresh.bin').write_text('new')
                (new / 'manifest.json').write_text(json.dumps({'playable_modes': ['Puzzle'], 'inputs': []})); return 0
            with mock.patch.dict(sys.modules, {'PIL': mock.Mock()}), mock.patch.object(subprocess, 'call', extract), mock.patch.object(sys, 'argv', ['prepare.py', '--game-files', str(game), '--cache', str(cache)]), mock.patch('builtins.print'):
                self.assertEqual(prepare.main(), 0)
            for name in prepare.SAVE_FILES: self.assertEqual((old / name).read_text(), 'mine ' + name)
            self.assertEqual((old / 'puzzle_edit' / 'CCRE01.VMS').read_text(), 'my puzzle')
            self.assertTrue((old / 'fresh.bin').is_file()); self.assertFalse((old / 'stale.bin').exists())

    def test_android_leaves_the_old_files_to_the_game(self):   # deleting them kept a Fire tablet's setup screen open for over 10 minutes
        import prepare, re
        from unittest import mock
        with tempfile.TemporaryDirectory() as folder:
            cache, game, work = Path(folder, 'cache'), Path(folder, 'game'), Path(folder, 'work'); game.mkdir()
            (cache / 'assets').mkdir(parents=True); (cache / 'assets' / 'stale.bin').write_text('old')

            def extract(cmd, **_):
                new = Path(cmd[cmd.index('--cache') + 1]); (new / 'assets').mkdir(); (new / 'assets' / 'fresh.bin').write_text('new')
                (new / 'manifest.json').write_text(json.dumps({'playable_modes': ['Puzzle'], 'inputs': []})); return 0
            with mock.patch.dict(sys.modules, {'PIL': mock.Mock()}), mock.patch.object(subprocess, 'call', extract), mock.patch.object(sys, 'argv', ['prepare.py', '--game-files', str(game), '--cache', str(cache), '--work', str(work)]), mock.patch('builtins.print'):
                self.assertEqual(prepare.main(), 0)
            self.assertTrue((cache / 'assets' / 'fresh.bin').is_file()); self.assertEqual(list(cache.glob('prepare-*')) + list(work.glob('prepare-*')), [])
            old, = cache.glob('old-*'); self.assertTrue((old / 'previous-assets' / 'stale.bin').is_file())
            java = (Path(__file__).resolve().parents[1] / 'android/app/src/main/java/com/renyastered/ccr/FolderMove.java').read_text(encoding='utf-8')
            self.assertRegex(old.name, '^' + re.search('OLD = "([^"]+)"', java)[1] + '$')

    LEFT, SAVES, OTHER = 'prepare-' + 'a' * 32, 'prepare-' + 'b' * 32, 'prepare-notes'

    def leave_folders(self, cache):   # an interrupted setup, one that may hold the only saves, and a folder that is not setup's
        for name in (self.LEFT, self.SAVES, self.OTHER): (cache / name / 'assets').mkdir(parents=True); (cache / name / 'assets' / 'x.bin').write_text('x')
        (cache / self.SAVES / 'previous-assets').mkdir()

    def check_folders(self, cache):
        self.assertEqual(sorted(p.name for p in cache.glob('prepare-*')), [self.SAVES, self.OTHER])

    def test_interrupted_setup_is_removed(self):
        import prepare
        from unittest import mock
        with tempfile.TemporaryDirectory() as folder:
            cache, game = Path(folder, 'cache'), Path(folder, 'game'); game.mkdir(); self.leave_folders(cache)
            lock = mock.Mock(LOCK_EX=2, LOCK_NB=4)
            with mock.patch.dict(sys.modules, {'PIL': mock.Mock(), 'fcntl': lock}), mock.patch.object(subprocess, 'call', return_value=1), mock.patch.object(sys, 'argv', ['prepare.py', '--game-files', str(game), '--cache', str(cache)]), mock.patch('builtins.print'):
                lock.flock.side_effect = BlockingIOError   # another setup is running: its folder must stay
                self.assertEqual(prepare.main(), 1); self.assertTrue((cache / self.LEFT).is_dir())
                lock.flock.side_effect = None
                self.assertEqual(prepare.main(), 1)
            self.check_folders(cache)

    def test_folder_without_file_locks(self):   # Android's shared storage: the lock is taken in the temporary folder instead
        import errno, prepare
        from unittest import mock
        with tempfile.TemporaryDirectory() as folder:
            cache, temp = Path(folder, 'cache'), Path(folder, 'temp'); cache.mkdir(); temp.mkdir(); tried = []
            def flock(f, how):
                tried.append(Path(f.name).parent)
                if tried[-1] == cache: raise OSError(errno.ENOSYS, 'Function not implemented')
                if held: raise BlockingIOError
            lock = mock.Mock(LOCK_EX=2, LOCK_NB=4, flock=flock)
            with mock.patch.dict(sys.modules, {'fcntl': lock}), mock.patch.object(tempfile, 'gettempdir', return_value=str(temp)):
                held = False; got = prepare.take_lock(cache); self.assertEqual(Path(got.name).parent, temp); got.close(); self.assertEqual(tried, [cache, temp])
                held = True; self.assertEqual(prepare.take_lock(cache), 'busy')
                lock.flock = mock.Mock(side_effect=OSError(errno.ENOSYS, 'Function not implemented')); self.assertIsNone(prepare.take_lock(cache))

    @unittest.skipUnless(sys.platform == 'win32', 'Windows setup')
    def test_interrupted_setup_is_removed_windows(self):
        with tempfile.TemporaryDirectory() as folder:
            cache, game, tools = Path(folder, 'cache'), Path(folder, 'game'), Path(folder, 'tools'); game.mkdir(); tools.mkdir(); self.leave_folders(cache)
            (tools / 'prepare.ps1').write_bytes((TOOLS / 'prepare.ps1').read_bytes())
            (tools / 'setup-python.ps1').write_text("function Get-SetupPython { throw 'stop here' }")
            run = subprocess.run(['powershell', '-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', str(tools / 'prepare.ps1'), '-GameFiles', str(game), '-Cache', str(cache)], capture_output=True, text=True)
            self.assertIn('stop here', run.stdout)
            self.check_folders(cache)


class LauncherSaves(unittest.TestCase):
    """RecompLauncher backs up and syncs only what recomplauncher.json lists, and matches backups to entries by position."""
    def test_every_save_is_listed(self):
        import fnmatch, prepare
        saves = json.loads((TOOLS.parent / 'recomplauncher.json').read_text(encoding='utf-8'))['saves']
        released = ['progress.bin', 'challenge.bin', 'options.bin', 'extra_clears.bin', 'challenge_gba.bin', 'gba_char_slot*.bin', 'puzzle_edit', 'imports', 'settings.ini', 'controls.ini']   # v2026.12.23.1: new saves go after these
        self.assertEqual(saves[:len(released)], ['{data}/assets/' + n for n in released])
        for name in [*prepare.SAVE_FILES, *(d for d in prepare.SAVE_FOLDERS if d != 'logs')]:
            self.assertTrue(any(fnmatch.fnmatchcase('{data}/assets/' + name, s) for s in saves), name)


if __name__ == '__main__':
    unittest.main()
