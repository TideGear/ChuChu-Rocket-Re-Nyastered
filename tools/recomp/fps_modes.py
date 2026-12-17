"""Per-mode fps of the recomp (goal: 60+ drawn, 200+ with --nodraw), one mode per call, run under tools/quiet.ps1.
usage: fps_modes.py <mode> [--nodraw]     modes: stage puzzle team edit options
Mode routes are se_compare.py's timelines (frames after Mode Select, which the recomp reaches at frame 1090 with
START@720-730,START@900-910,A@990-994). Writes local/recomp/fps_modes/<mode>[_nodraw].log; prints the min/max fps
over the report windows after the mode is entered."""
import os, re, subprocess, sys

R0 = 1090
ROUTES = {   # (keys after Mode Select, frames after Mode Select)  -- recomp.md 2026-12-16 "SE per mode vs Flycast"
    'stage':   ('DOWN@0,DOWN@40,A@120,A@420,A@720', 2800),
    'puzzle':  ('DOWN@0,DOWN@40,DOWN@80,A@160,A@420,R@900,L@2000', 2400),
    'team':    ('DOWN@0,A@120,START@320,START@470,START@620,START@770,A@970', 2500),
    'edit':    ('DOWN@0,DOWN@40,DOWN@80,DOWN@120,A@200,A@420,A@720,A@1020', 2500),
    'options': ('UP@0,UP@40,A@120,A@420', 1500),
}


def main():
    mode = sys.argv[1]
    nodraw = '--nodraw' in sys.argv
    keys, n = ROUTES[mode]
    press = ['START@720-730', 'START@900-910', 'A@990-994']
    last = 0
    for k in keys.split(','):
        key, t = k.split('@')
        t = R0 + int(t)
        press.append('%s@%d-%d' % (key, t, t + 4))
        last = max(last, t)
    out = 'local/recomp/fps_modes'
    os.makedirs(out, exist_ok=True)
    log = os.path.join(out, mode + ('_nodraw' if nodraw else '') + '.log')
    cmd = [sys.executable, '-u', 'tools/recomp/play.py', '--frames', str(R0 + n), '--report', '100', '--press', ','.join(press)]
    if nodraw:
        cmd.append('--nodraw')
    with open(log, 'w') as f:
        code = subprocess.call(cmd, stdout=f, stderr=subprocess.STDOUT)
    fps = []
    for line in open(log):
        m = re.search(r'frame (\d+): ([\d.]+) fps', line)
        if m and int(m.group(1)) > last:
            fps.append(float(m.group(2)))
    print('%s%s exit %d: %d windows after frame %d, fps min %s max %s, log %s' % (
        mode, ' nodraw' if nodraw else '', code, len(fps), last, min(fps) if fps else '-', max(fps) if fps else '-', log))


if __name__ == '__main__':
    main()
