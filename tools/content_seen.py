#!/usr/bin/env python3
"""Let the port play itself (random keys and clicks, no window, no sound) in every look and layout, and collect which original sheets and frames it drew.
usage: content_seen.py <assets folder> <out folder> [seconds per run, default 50] [parallel runs, default 10] [seed]
Writes <out>/<layout>.tsv: sheet, frame, times drawn. For the content audit: a picture of the original that no run ever draws needs a look at the code."""
import collections, os, subprocess, sys, tempfile, time
from concurrent.futures import ThreadPoolExecutor
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__))); EXE = os.path.join(ROOT, 'build', 'game', 'ccr.exe' if os.name == 'nt' else 'ccr')
LOOKS = {'dreamcast': ('dreamcast', 'pad', '1280x960'), 'ipad': ('mobile', 'pad', '1024x768'), 'phone': ('mobile', 'phone', '960x640')}
STARTS = [[], ['MENU'], ['STAGES'], ['PUZZLE', '3'], ['PUZZLE', '60'], ['CHALLENGE_SELECT'], ['CHALLENGE', '3'], ['CHALLENGE', '9'], ['BATTLE'], ['battle', '0', '1'], ['battle', '7', '5'], ['TEAM_BATTLE'], ['BASICS'], ['HELP'], ['OPTIONS'], ['CREDITS'],
          ['DC_EDIT'], ['GBA_CHAR_EDIT'], ['DC_NET_LOBBY'], ['UNLOCK_0'], ['UNLOCK_2'], ['UNLOCK_4'], ['DC_STAFFROLL'], ['DC_STAFFROLL_CHAO'], ['DC_DEMO'], ['DC_VMU_SELECT']]


def run(job):
    look, start, assets, seconds, seed, folder = job; view, layout, size = LOOKS[look]; tag = '%s_%s' % (look, '_'.join(start) or 'start'); log = os.path.join(folder, tag + '.log'); saves = os.path.join(folder, 'saves_' + tag); os.makedirs(saves, exist_ok=True)
    env = dict(os.environ, CCR_BENCH='100000000', CCR_WALK=str(seed), CCR_GPU='1', CCR_NOSYNC='1', CCR_PRESENTATION=view, CCR_LAYOUT=layout, CCR_SIZE=size, CCR_TEST_SAVE_DIR=saves, CCR_DRAW_LOG=log, CCR_WALK_SECONDS=str(seconds), CCR_CLEAR_ALL='1')
    if start[:1] in (['battle'], ['PUZZLE']): env['CCR_FORCE_CLEAR_TICK'] = '900'
    if start[:1] == ['battle']: env['CCR_GBA_ROULETTE'] = '1'
    try: p = subprocess.run([EXE, assets] + start, env=env, capture_output=True, text=True, timeout=seconds * 4 + 60, cwd=ROOT); code = p.returncode; tail = (p.stdout + p.stderr)[-200:]
    except subprocess.TimeoutExpired: code, tail = 'time', ''
    return look, tag, code, tail, open(log).read().splitlines() if os.path.exists(log) else []


def main(a):
    assets, out = a[0], a[1]; seconds = float(a[2]) if len(a) > 2 else 50; jobs = int(a[3]) if len(a) > 3 else 10; seed = int(a[4]) if len(a) > 4 else 1; os.makedirs(out, exist_ok=True)
    seen = {l: collections.Counter() for l in LOOKS}
    with tempfile.TemporaryDirectory() as t, ThreadPoolExecutor(jobs) as pool:
        for look, tag, code, tail, lines in pool.map(run, [(l, s, assets, seconds, seed + i, t) for i, s in enumerate(STARTS) for l in LOOKS]):
            for x in lines: n, f, c = x.split('\t'); seen[look][n, int(f)] += int(c)
            if code or not lines: print(tag, 'ended with', code, tail.replace('\n', ' ')[-160:])
    for l, c in seen.items():
        p = os.path.join(out, l + '.tsv')
        if os.path.exists(p):   # more runs add up
            for x in open(p): n, f, k = x.rstrip('\n').split('\t'); c[n, int(f)] += int(k)
        open(p, 'w').write(''.join('%s\t%d\t%d\n' % (n, f, k) for (n, f), k in sorted(c.items()))); print(l, len({n for n, _ in c}), 'sheets', len(c), 'frames')


if __name__ == '__main__': main(sys.argv[1:])
