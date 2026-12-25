#!/usr/bin/env python3
"""Run every game test executable (build/game/*_test.exe) the way they expect and report each exit code.

usage: run_tests.py [--assets local/cache/assets] [--only substring]
The tests open their default inputs at ../local/... and so run from game/; the few that need arguments get them from ARGS below.
A test passes on exit code 0. Build first (build.cmd builds every test). A binary older than the game sources it is built from fails as STALE:
some tests (input_regression_test, playthrough_test, challenge_controller_test) are EXCLUDE_FROM_ALL, so a plain `ninja` leaves them old."""
import glob, os, subprocess, sys, time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def main():
    args = sys.argv[1:]
    opt = lambda f, d: args[args.index(f) + 1] if f in args else d
    assets = os.path.join(ROOT, opt('--assets', 'local/cache/assets'))
    only = opt('--only', '')
    stages = os.path.join(assets, 'battle_stages.bin')
    ARGS = {
        'challenge_battle_game_test': [stages, '0', '1', '600'],
        'challenge_battle_test': [stages, '0', '1', '600'],
        'challenge_game_test': [stages, '0', '600'],
        'challenge_sim_test': [stages, '0'],
        'challenge_controller_test': [assets],
        'input_regression_test': [assets],
        'playthrough_test': [assets],
        'rollback_test': [stages],
        'net_server_test': [stages],
        'net_socket_test': [stages],
        'online_test': [stages],
        'gba_sound_test': [os.path.join(assets, 'gba', 'sound.bin')],
    }
    failed = 0
    exes = sorted(glob.glob(os.path.join(ROOT, 'build', 'game', '*_test.exe')))
    exes = [exe for exe in exes if only in os.path.splitext(os.path.basename(exe))[0]]
    if not exes:
        print('No test executables matched' + (f' --only {only}' if only else ''))
        return 2
    build_dir = os.path.join(ROOT, 'build', 'game-zig')
    pinned = sorted(glob.glob(os.path.join(ROOT, 'local', 'tools', 'windows', 'ninja-*', 'ninja.exe')))   # the copy build.cmd uses: another version cannot read its log and calls everything stale
    ninja = pinned[-1] if pinned else 'ninja'
    for exe in exes:
        name = os.path.splitext(os.path.basename(exe))[0]
        t0 = time.time()
        try:   # ninja's own dependency check: a dry run with work to do means the binary is older than its sources
            dry = subprocess.run([ninja, '-n', '-C', build_dir, name], capture_output=True, text=True, timeout=60)
            stale = dry.returncode == 0 and 'no work to do' not in dry.stdout
        except (OSError, subprocess.TimeoutExpired):
            stale = False
        if stale:
            failed += 1
            print(f'FAIL {name} STALE: older than its sources; run ninja -C build/game-zig {name}')
            continue
        try:
            r = subprocess.run([exe] + ARGS.get(name, []), cwd=os.path.join(ROOT, 'game'), capture_output=True, text=True, timeout=900)
            rc, tail = r.returncode, (r.stdout + r.stderr).strip().splitlines()[-1:] or ['']
        except subprocess.TimeoutExpired:
            rc, tail = 'timeout', ['']
        ok = rc == 0
        failed += not ok
        print(f'{"pass" if ok else "FAIL"} {name} ({time.time() - t0:.1f}s){"" if ok else f" rc={rc}: {tail[0][:160]}"}')
    print(f'{len(exes) - failed} passed, {failed} failed')
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main())
