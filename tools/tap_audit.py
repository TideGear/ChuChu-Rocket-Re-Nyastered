"""Tap every mobile button where it is drawn, and report the ones that do not answer there.

py -3.12 tools/tap_audit.py [pad] [phone] [name=Character] [exe=path]

Draws the recipes of tools/screen_gallery.py, takes the plates and corner arrows from the draw log, and taps two opposite inner
corners of each. A button answers when the picture 12 ticks later differs from the one without a tap. Places come from the picture, never
from the tap areas in the code: a test that taps the middle of its own rectangle cannot see that the rectangle is beside the button.
A reported button is not always wrong: titles and the marked choice look like buttons too. Look at the picture. Headless.
"""
import collections, concurrent.futures, os, subprocess, sys, tempfile
from pathlib import Path
args, sys.argv = sys.argv[1:], ['x']
sys.path.insert(0, str(Path(__file__).parent))
import screen_gallery as g
from PIL import Image, ImageChops
opts = dict(a.split('=', 1) for a in args if '=' in a)
EXE, WAIT = str(Path(opts.get('exe', g.EXE)).resolve()), 12
PLATES = {'pad': {f'img/hd_{n}' for n in (12, 13, 14, 15, 17, 117, 118, 119, 120)} | {'ret_all/hd_mn_bars', 'loc_en/hd_pause79'},
          'phone': {f'phone_ret/img_{n}' for n in (18, 19, 24, 25, 41, 45, 62, 63, 129, 130, 131, 132, 133)}}
ARROWS = {'pad': {'img/hd_17', 'ret_all/hd_ss_arrows'}, 'phone': {'phone_ret/img_24', 'phone_ret/img_25'}}
NEEDS_PEER = {'Server search', 'Connecting', 'Online connection error', 'After timeout', 'Waiting for guests'} | g.session_names

def shot(case, v, root, click=None, places=None):
    mode, ticks, own = case; look, layout, size = g.looks[v]
    with tempfile.TemporaryDirectory() as tmp:
        bmp = Path(tmp)/'s.bmp'
        env = dict(HEADLESS=1, SHOT=bmp, TICKS=ticks + (0 if places else WAIT), TEST_SAVE_DIR=tmp, PRESENTATION=look, LAYOUT=layout, SIZE=size, NO_INTRO=1, MODELS=0); env.update(own)
        if places: env.update(DRAW_LOG=Path(tmp)/'seen', DRAW_PLACES=places)
        if click: env['CLICKS'] = ';'.join(filter(None, [own.get('CLICKS'), f'{ticks + 1}:{click[0]},{click[1]}']))
        if not env['NO_INTRO']: del env['NO_INTRO']
        subprocess.run([EXE, root, *mode.split()], env={**{k: x for k, x in os.environ.items() if not k.startswith('CCR_')}, 'SDL_AUDIODRIVER': 'dummy', **{'CCR_' + k: str(x) for k, x in env.items()}}, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=120)
        if not bmp.exists(): return None
        with Image.open(bmp) as im: return im.convert('RGB')

def buttons(text, v):   # a plate is drawn as a left end, a middle and a right end: join the pieces that touch
    rows = collections.defaultdict(list)
    for line in text.splitlines():
        f = line.split('\t'); x, y, w, h = map(float, f[4:8])
        if h < 24 or w > 460: continue   # frame -1: a part of a sheet given by its place, as the tablet's corner arrows
        corner = f[0] in ARROWS[v] and w < 110
        if corner or f[0] in PLATES[v]: rows[f[0], round(y), round(h)].append((x, x + w))
    out = set()
    for (sheet, y, h), spans in rows.items():
        spans.sort(); a, b = spans[0]
        for c, d in spans[1:] + [(1e9, 1e9)]:
            if c <= b + 1.5: b = max(b, d)
            else: out.add((sheet, round(a), y, round(b - a), h)); a, b = c, d
    return out

g_width = {v: int(g.looks[v][2].split('x')[0]) for v in g.looks}
def changed(a, b): return a is None or b is None or ImageChops.difference(a, b).convert('L').point(lambda p: 255 * (p > 24)).histogram()[255] > 60

def main():
    root = g.assets(); looks = [v for v in ('pad', 'phone') if v in args] or ['pad', 'phone']
    cases = [(n, v, c) for (n, v), c in g.cases.items() if v in looks and n not in NEEDS_PEER and not n.startswith('_') and opts.get('name', '') in n and c[1] <= 800 and ('pause' in n or c[0].split()[0] not in ('battle', 'puzzle', 'challenge', 'BASICS'))]   # play screens have no buttons of this kind
    with concurrent.futures.ThreadPoolExecutor(max(2, (os.cpu_count() or 4) // 2 - 2)) as pool, tempfile.TemporaryDirectory() as tmp:
        def found(i):
            n, v, c = cases[i]; path = Path(tmp)/f'{i}.tsv'; shot(c, v, root, places=path)
            return buttons(path.read_text(encoding='utf8'), v) if path.exists() else set()
        jobs, seen, count = [], set(), collections.Counter()
        for i, all_ in enumerate(pool.map(found, range(len(cases)))):
            n, v, c = cases[i]; new = []   # the same button of the same screen once, and six of a long row of equal ones
            for b in sorted(all_):
                kind = (v, c[0], b[0], b[3], b[4]); count[kind] += (v, c[0], b) not in seen
                if (v, c[0], b) not in seen and count[kind] <= 6: new.append(b)
            seen.update((v, c[0], b) for b in new)
            if new: jobs.append((n, v, c, new))
        bases = dict(zip([j[:2] for j in jobs], pool.map(lambda j: shot(j[2], j[1], root), jobs)))
        taps = [(n, v, c, b) for n, v, c, new in jobs for b in new]
        def tap(t):
            n, v, c, (sheet, x, y, w, h) = t; dx, dy = max(4, min(w * 0.15, 14)), max(4, h * 0.15)
            return [changed(bases[n, v], shot(c, v, root, (round(px), round(py)))) for px, py in ((x + dx, y + dy), (x + w - dx, y + h - dy))]
        bad = 0
        for (n, v, c, b), hit in zip(taps, pool.map(tap, taps)):
            if all(hit): continue
            wrong = any(hit) or b[0] in ARROWS[v]; bad += wrong; print('WRONG ' if wrong else 'silent', v, n, '|', b[0].split('/')[-1], 'x %d y %d w %d h %d' % b[1:], '| top left, bottom right:', *['yes' if k else 'NO' for k in hit], flush=True)
        print(f'{len(taps)} buttons on {len(jobs)} screens tapped, {bad} wrong: a corner arrow that does not answer, or a button that answers only on a part'); return bad
if __name__ == '__main__': sys.exit(1 if main() else 0)
