#!/usr/bin/env python3
"""Windowless asset extraction for launchers (RecompLauncher "prepare" step) on Linux and macOS (tools/prepare.ps1 does the same on Windows).
Extracts assets from YOUR original game files into the data folder; never changes your original files.
usage: prepare.py --game-files <folder, ZIP archive, disc descriptor, or one file in a folder> [--cache <folder>] [--download-python]
--download-python: when Pillow is missing, create a private virtual environment in the data folder and install Pillow into it (needs python3-venv and internet).
Prints "progress <0..1> <text>" lines; exits 0 when the cache holds playable stage data, 1 otherwise.
Needs Python 3.10+ and Pillow (python3 -m pip install pillow, or your distribution's python3-pil / python-pillow package)."""
import argparse, hashlib, json, os, re, shutil, subprocess, sys, tempfile, threading, time, uuid
from pathlib import Path

HERE = Path(__file__).resolve().parent

# Everything the game writes for the player beside the extracted files; tools/prepare.ps1 has the same lists and tools/test_setup_files.py compares both with the game's code.
SAVE_FILES = ('progress.bin', 'extra_clears.bin', 'challenge.bin', 'challenge_gba.bin', 'options.bin', 'online.txt', 'settings.ini', 'controls.ini', 'gba_char_slot0.bin', 'gba_char_slot1.bin', 'gba_char_slot2.bin', 'gba_char_slot3.bin', 'gba_char_slot4.bin', 'gba_char_slot5.bin', 'gba_char_slot6.bin', 'gba_char_slot7.bin')
SAVE_FOLDERS = ('imports', 'puzzle_edit', 'gba_stages', 'logs')

def default_cache():
    if sys.platform == 'darwin': return Path.home() / 'Library' / 'Application Support' / 'ChuChuRocketReNyastered'
    base = os.environ.get('XDG_CONFIG_HOME') or str(Path.home() / '.config')   # same folder as the launcher's {config}
    return Path(base) / 'ChuChuRocketReNyastered'

_LOG = None   # set once the data folder is known: every message is also kept in setup.log so a failed run can be reported
def say(text):
    print(text, flush=True)
    if _LOG is not None:
        try:
            with open(_LOG, 'a', encoding='utf8') as f: f.write(str(text) + '\n')
        except OSError: pass

def follow(log, out, stop):
    """Pass on the "step" lines extract_all.py adds to the log while it runs (its own progress, repeated every few seconds) as "progress" lines."""
    with open(log, encoding='utf8', errors='replace') as f:
        f.seek(0, 2); part = ''
        while True:
            last = stop.wait(0.5)
            part += f.read()
            lines = part.split('\n'); part = lines.pop()
            steps = [line.split(' ', 2) for line in lines if line.startswith('step ')]
            if steps: out.write('progress %.3f %s\n' % (0.15 + 0.8 * float(steps[-1][1]), steps[-1][2])); out.flush()
            if last: return

WORK_SHARE = 0.55   # with --work, the part of the time before the finished files are copied (Fire HD tablet: 2:37 of 4:45)

def moving(start):
    """Progress of that copy, as the "step" lines extract_all.py wrote until then."""
    last = [WORK_SHARE]
    def tell(part):
        at = WORK_SHARE + (0.99 - WORK_SHARE) * part
        if at - last[0] < 0.01: return
        last[0] = at; t = int(time.monotonic() - start)
        say('step %.3f Moving the finished files into place (%d:%02d)' % (at, t // 60, t % 60))
    return tell

def remove_leftovers(cache):
    # A setup that was closed part way (a phone does this to background apps) leaves its folder of up to 2 GB. Call only with the lock held.
    # One with previous-assets may hold the only copy of the player's saves, so it stays.
    for d in cache.glob('prepare-*'):
        if re.fullmatch('prepare-[0-9a-f]{32}', d.name) and d.is_dir() and not d.is_symlink() and not (d / 'previous-assets').exists():
            shutil.rmtree(d, ignore_errors=True)

def copy_tree(source, target, tell=None):
    """tell(0..1) is called as the files arrive."""
    from concurrent.futures import ThreadPoolExecutor
    pairs = []
    for root, _, files in os.walk(source):
        out = target / Path(root).relative_to(source); out.mkdir(parents=True, exist_ok=True)
        pairs += [(os.path.join(root, f), out / f) for f in files]
    # Phone storage takes about as long to create a file as to write 256 KB more.
    costs = [os.path.getsize(p[0]) + (1 << 18) for p in pairs] if tell else []
    total, done = sum(costs), 0
    with ThreadPoolExecutor(4) as pool:
        for i, _ in enumerate(pool.map(lambda p: shutil.copyfile(*p), pairs)):
            if tell: done += costs[i]; tell(done / total)

def take_lock(cache):
    # One setup per data folder. Returns the open lock file, 'busy' when another setup holds it, or None when nothing here can be locked.
    # Android's shared storage (the CCRR folder) has no file locks ("Function not implemented"): the lock is then in the app's own temporary folder.
    import fcntl
    for path in (cache / 'prepare.lock', Path(tempfile.gettempdir()) / ('ccrr-prepare-%s.lock' % hashlib.sha256(str(cache).encode()).hexdigest()[:16])):
        try: lock = open(path, 'w')
        except OSError: continue
        try: fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB); return lock
        except BlockingIOError: lock.close(); return 'busy'
        except OSError: lock.close()
    return None

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--game-files', default=os.environ.get('CCR_SETUP_GAME_FILES'))
    ap.add_argument('--cache', default=os.environ.get('CCR_SETUP_CACHE'))
    ap.add_argument('--download-python', action='store_true')
    ap.add_argument('--work', type=Path, help='folder on faster storage for the thousands of working files (Android: the shared folder is slow); the finished files are then copied')
    a = ap.parse_args()
    gf = Path(a.game_files) if a.game_files else None
    if gf is not None and gf.is_file() and gf.suffix.lower() == '.chd':
        say('CHD images are not currently supported; use a GDI or CUE with its referenced raw tracks, or numbered BIN-CUE tracks.'); return 1
    if gf is not None and gf.is_file() and gf.suffix.lower() not in ('.gdi', '.cue', '.zip'):
        gf = gf.parent   # selected packages/ROMs use their containing folder; preserve selected disc descriptors and ZIP archives
    if gf is None or not gf.exists() or (not gf.is_dir() and gf.suffix.lower() not in ('.gdi', '.cue', '.zip')):
        say('Your game folder, supported GDI/CUE descriptor or ZIP archive was not found: %s' % a.game_files); return 1
    game = gf.resolve()
    cache = Path(a.cache).resolve() if a.cache else default_cache()
    old = cache.parent / 'ReNyastered'   # the folder name used before the rename: move it once if the new one does not exist
    if not a.cache and not cache.exists() and old.exists(): shutil.move(str(old), str(cache))
    cache.mkdir(parents=True, exist_ok=True)
    global _LOG; _LOG = cache / 'setup.log'
    try: _LOG.write_text('setup started %s (python %s, %s)\ngame files: %s\n' % (__import__('time').strftime('%Y-%m-%d %H:%M:%S'), sys.version.split()[0], sys.platform, game), encoding='utf8')
    except OSError: _LOG = None
    say('progress 0.02 Checking Python')
    if sys.version_info < (3, 10): say('Python 3.10 or later is required (found %s).' % sys.version.split()[0]); return 1
    try: import PIL  # noqa: F401
    except ImportError:
        if a.download_python and not os.environ.get('CCR_PREPARE_VENV'):
            venv = cache / 'venv'; say('progress 0.05 Pillow is missing: creating a private Python environment (needs internet)')
            for cmd in ([sys.executable, '-m', 'venv', str(venv)], [str(venv / 'bin' / 'python'), '-m', 'pip', 'install', '--disable-pip-version-check', 'pillow']):
                res = subprocess.run(cmd, capture_output=True, text=True)
                if res.returncode != 0:
                    say('Could not set up Pillow automatically (%s):' % ' '.join(cmd[:3])); say((res.stdout + res.stderr).strip()[-600:])
                    say('Install Pillow yourself (python3-pil or python-pillow from your package manager; on Debian/Ubuntu also python3-venv), then run setup again.'); return 1
            say('progress 0.1 Pillow installed; continuing')
            return subprocess.call([str(venv / 'bin' / 'python'), str(Path(__file__).resolve()), '--game-files', str(game), '--cache', str(cache)] + (['--download-python'] if a.download_python else []), env=dict(os.environ, CCR_PREPARE_VENV='1'))
        say('Pillow is missing. Enable "Download Python and Pillow if needed" (setup then installs Pillow into a private environment; needs python3-venv and internet), or install your distribution package (python3-pil / python-pillow), then run setup again.'); return 1
    try: lock = take_lock(cache)
    except ImportError: lock = None
    if lock == 'busy': say('Another setup is already running for this folder.'); return 1
    if lock is not None:
        remove_leftovers(cache)
        if a.work: remove_leftovers(a.work)
    staging = cache / ('prepare-' + uuid.uuid4().hex)
    build = a.work / staging.name if a.work else staging
    published = False
    try:
        staging.mkdir(); build.mkdir(parents=True, exist_ok=True)
        say('progress 0.15 Extracting from your game files (this can take several minutes)')
        log = cache / 'setup.log'
        with open(log, 'a', encoding='utf8') as lf:
            start = time.monotonic(); stop = threading.Event(); watcher = threading.Thread(target=follow, args=(log, sys.stdout, stop), daemon=True); watcher.start()
            code = subprocess.call([sys.executable, str(HERE / 'extract_all.py'), '--game-files', str(game), '--cache', str(build), '--exclude-cache', str(cache), '--only-needed'] + (['--share', str(WORK_SHARE)] if a.work else []), stdout=lf, stderr=subprocess.STDOUT)
            stop.set(); watcher.join(5)
        if code != 0:
            say('Extraction failed. See %s' % log); say('\n'.join(log.read_text(errors='replace').splitlines()[-10:])); return 1
        say('progress 0.95 Checking what can be played')
        new_manifest = build / 'manifest.json'
        manifest = json.loads(new_manifest.read_text())
        for entry in manifest.get('inputs', []):
            if entry.get('error'):
                say('Input could not be used: %s — %s' % (entry.get('file', '(unknown)'), entry['error']))
        if not manifest.get('playable_modes'):
            if not manifest.get('base_graphics_available'): say('No playable graphics were found. Check for a supported Dreamcast GDI/CUE or numbered BIN-CUE image, or add a supported iOS/Android release.')
            else: say('No playable stage data was found. See %s' % log)
            return 1
        if build != staging:
            say('progress 0.96 Moving the finished files into place')
            copy_tree(build / 'assets', staging / 'assets', moving(start)); shutil.copyfile(new_manifest, staging / 'manifest.json'); new_manifest = staging / 'manifest.json'
            shutil.rmtree(build, ignore_errors=True)
        assets, new_assets, old_assets = cache / 'assets', staging / 'assets', staging / 'previous-assets'
        had_old = assets.is_dir()
        # Player data kept across re-runs. A launcher data folder set up for the first time takes it from the
        # default folder that earlier releases used (copied, never moved), so saves and settings carry over.
        legacy = default_cache() / 'assets'
        keep = assets if had_old else (legacy if a.cache and legacy.is_dir() and legacy.resolve() != assets.resolve() else None)
        if keep is not None:
            for name in SAVE_FILES:
                if (keep / name).is_file(): shutil.copyfile(keep / name, new_assets / name)
            for d in SAVE_FOLDERS:
                if (keep / d).is_dir(): copy_tree(keep / d, new_assets / d)
            if keep is legacy: say('Kept your saves and settings from %s' % legacy)
        if had_old:
            assets.rename(old_assets)
        try:
            new_assets.rename(assets)
            os.replace(new_manifest, cache / 'manifest.json')
            published = True
        except Exception:
            if assets.is_dir(): assets.rename(new_assets)
            if had_old: old_assets.rename(assets)
            raise
        say('Playable modes: %s' % ', '.join(manifest['playable_modes']))
        say('progress 1 Done')
        return 0
    except Exception as e:
        say('Setup failed: %s' % e); return 1
    finally:
        recoverable = (not published) and (staging / 'previous-assets').exists()
        if published and a.work and (staging / 'previous-assets').exists():   # Android: a tablet needs over 10 minutes to delete the old files, so the game does it in the background (FolderMove.deleteOld)
            try: staging.rename(cache / staging.name.replace('prepare-', 'old-'))
            except OSError: pass
        if staging.exists() and not recoverable: shutil.rmtree(staging, ignore_errors=True)
        if build != staging and build.exists(): shutil.rmtree(build, ignore_errors=True)
        if lock is not None: lock.close()

if __name__ == '__main__':
    code = main()
    if code and _LOG is not None: print('Setup did not finish. Details (please attach this file to a bug report): %s' % _LOG, flush=True)
    sys.exit(code)
