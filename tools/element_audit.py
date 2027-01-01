"""Compare the same picture piece across all screens of one look (layout audit).

py -3.12 tools/element_audit.py capture [dc] [pad] [phone]   draws every gallery recipe and notes where each piece lies
py -3.12 tools/element_audit.py report [dc] [pad] [phone]    letter sizes, pieces drawn at several sizes or a few pixels apart

Uses the recipes and the asset folder of tools/screen_gallery.py. Output stays in private/elements.
"""
import collections, concurrent.futures, os, subprocess, sys, tempfile
from pathlib import Path
args, sys.argv = sys.argv, ['x']
sys.path.insert(0, str(Path(__file__).parent))
import screen_gallery as g
OUT = Path('private/elements')
looks = [v for v in g.looks if v in args] or list(g.looks)

def capture(item, root):
    (name, v), (mode, ticks, opts) = item
    look, layout, size = g.looks[v]
    (OUT/v).mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=OUT) as tmp:
        env = dict(HEADLESS=1, SHOT=Path(tmp)/'s.bmp', TICKS=ticks, TEST_SAVE_DIR=tmp, PRESENTATION=look, LAYOUT=layout, SIZE=size, NO_INTRO=1, MODELS=int(v == 'dc'),
                   DRAW_LOG=Path(tmp)/'seen', DRAW_PLACES=OUT/v/(name + '.tsv'))
        env.update(opts)
        if not env['NO_INTRO']: del env['NO_INTRO']
        subprocess.run([g.EXE, root, *mode.split()], env={**os.environ, **{'CCR_' + k: str(x) for k, x in env.items()}}, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=120)

def read(v):
    pieces = collections.defaultdict(list)
    for path in sorted((OUT/v).glob('*.tsv')):
        for line in path.read_text(encoding='utf8').splitlines():
            f = line.split('\t')
            if int(f[1]) < 0 or float(f[6]) <= 0: continue
            pieces[f[0], int(f[1]), int(f[2]), int(f[3])].append((path.stem, *map(float, f[4:8]), tuple(map(int, f[8:12]))))
    return pieces

def font(sheet): return any(k in sheet for k in ('bios', 'font'))

def letters(v):   # the letter heights and squeezes of each screen: {height: count}, then the narrowest letter against the usual one of its size
    screens = collections.defaultdict(lambda: collections.Counter()); thin = {}
    for (sheet, frame, sw, sh), uses in read(v).items():
        if not font(sheet): continue
        for name, x, y, w, h, tint in uses:
            screens[name][sheet.split('/')[-1], round(h / sh, 3)] += 1
            k = (w / sw) / (h / sh); thin[name] = min(thin.get(name, 9), k)
    groups = collections.defaultdict(list)
    for name, c in screens.items(): groups[tuple(sorted(c))].append(name)
    for sizes, names in sorted(groups.items(), key=lambda i: -len(i[0])): print(v, 'letters', ' '.join(f'{a}:{b}' for a, b in sizes), '|', len(names), sorted(names)[:4])
    for name, k in sorted(thin.items(), key=lambda i: i[1]):
        if k < 0.9: print(v, 'squeezed', round(k, 2), name)

def report(v):
    letters(v)
    for (sheet, frame, sw, sh), uses in sorted(read(v).items()):
        if font(sheet): continue
        screens = {u[0] for u in uses}
        if len(screens) < 2: continue
        sizes = collections.defaultdict(set)
        for name, x, y, w, h, tint in uses: sizes[round(w, 1), round(h, 1)].add(name)
        spots = collections.defaultdict(set)
        for name, x, y, w, h, tint in uses: spots[round(x, 1), round(y, 1)].add(name)
        keys = sorted(spots)
        near = [(a, b) for i, a in enumerate(keys) for b in keys[i + 1:] if 0 < max(abs(a[0] - b[0]), abs(a[1] - b[1])) <= 6 and not spots[a] & spots[b]]
        if len(sizes) > 1 or near:
            print(f'{v} {sheet} {frame} ({sw}x{sh}) on {len(screens)} screens')
            if len(sizes) > 1:
                for s, names in sorted(sizes.items(), key=lambda i: -len(i[1]))[:6]: print('   size', s, len(names), sorted(names)[:3])
            for a, b in near[:4]: print('   near', a, sorted(spots[a])[:2], b, sorted(spots[b])[:2])

if 'capture' in args:
    root = g.assets()
    items = [i for i in g.cases.items() if i[0][1] in looks]
    with concurrent.futures.ThreadPoolExecutor(min(12, max(2, (os.cpu_count() or 2)//2))) as pool: list(pool.map(lambda i: capture(i, root), items))
    print(len(items), 'screens')
if 'report' in args:
    for look in looks: report(look)
