"""Diff of the port's iPad Challenge Select (HdChallengeSelectMode, CCR_CSTEST) against HD 1.0 ChallengeSelectScreen run under Unicorn (tools/oracle/hd_cs_probe.py).
usage: py -3 tools/challenge_select_diff.py [ccr.exe]"""
import os, subprocess, sys
ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
sys.path.insert(0, os.path.join(ROOT, 'tools', 'oracle'))
import hd_cs_probe as P
exe = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, 'build', 'game', 'ccr.exe')
T1 = [i * 7 for i in range(25)]; T2 = [59, 60, 61, 3599, 3600, 6000] + [0] * 18 + [125]
cases = [(0, 0, T1, 0.0, 0x29), (3, 0x155, T1, 0.0, 0x29), (24, 0xffffff, T2, 0.0, 0x29), (24, 0x1ffffff, T2, 0.0, 0x29), (12, 0x0f0f0f, T2, 0.0, 0x29),
         (7, 0, T1, 250000.0, 0x28), (5, 0x3, T1, 400000.0, 0x2a), (1, 0x2, T1, 100000.0, 0x29)]
bad = calls = 0
for sel, mask, times, fade, state in cases:
    exp = []
    for l in P.render(sel, mask, times, fade, state):
        if l[0] == 'RenderTexture': exp.append('RT %.1f %.1f %d %d %d' % (l[1], l[2], round(l[3]), round(l[4]), l[10]))
        elif l[0] == 'RenderFilledRect': exp.append('FR %d %d %d %d %d' % (l[1], l[2], l[3], l[4], l[8]))
        else: exp.append('PS %s %.1f %.1f %d %d %d %d %.3f %d' % (l[1].replace(chr(10), '|'), l[2], l[3], l[4], l[5], l[6], l[7], l[8], l[9]))
    arg = '%d,%d,%.1f,%d;%s' % (sel, mask, fade, state, ','.join(map(str, times)))
    for attempt in range(10):   # a freshly linked ccr.exe can be locked for a moment (WinError 5 on the first run after a build)
        try:
            out = subprocess.run([exe, os.path.join(ROOT, 'local', 'cache', 'assets')], env=dict(os.environ, CCR_CSTEST=arg, CCR_HEADLESS='1', CCR_PRESENTATION='mobile'), capture_output=True, text=True).stdout.strip().splitlines()
            break
        except PermissionError:
            if attempt == 9: raise
            __import__("time").sleep(3)
    ok = exp == out; bad += 0 if ok else 1; calls += len(exp); print('OK ' if ok else 'DIFF', (sel, hex(mask), fade, hex(state)), len(exp))
    if not ok:
        for i in range(max(len(exp), len(out))):
            a = exp[i] if i < len(exp) else None; b = out[i] if i < len(out) else None
            if a != b: print('  ref', a, '\n  got', b); break
print('%d of %d Challenge Select screens differ (%d draw calls)' % (bad, len(cases), calls))
sys.exit(1 if bad else 0)
