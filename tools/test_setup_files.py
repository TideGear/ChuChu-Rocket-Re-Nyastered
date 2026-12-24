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
