"""Contents of the iOS and Android versions: their own functions (by source file), every picture of the packs, each place that draws or plays something,
sound files, texts. Used by ipad.py, iphone.py and android.py."""
import collections, glob, json, os, re, sys
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path[:0] = [HERE, os.path.join(HERE, '..')]
LIBRARY = re.compile(r'fmod|codec|output|dsp|^(MG|MoreGames|DataCache|Flurry)|vorbis|ogg|flac|mpeg|revmodel|^$', re.I)   # sound engine, the "More Games" advert pages and Flurry's adverts
OWN_AFTER = 'protocol.cpp', 'netutils.cpp'
CALL = re.compile(r'\b(drawImage\w*|drawButton|drawFrame|addRendernode\w*|addButtonRect|ChuSECall|SECallForMouse|BGM_Play|BGM_Change)\s*\(')
SOUND = ('ChuSECall', 'SECallForMouse', 'BGM_Play', 'BGM_Change')


def own(path):
    """The game's own functions of an iOS build: [(address, size, name, source file)]."""
    import stabs
    out = []
    for a, z, n, s in stabs.functions(path):
        f = os.path.basename(s)
        if LIBRARY.search(f) or not re.search(r'\.(cpp|mm|m)$', f) or 'static_initialization' in n or 'GLOBAL__I' in n or n.startswith('__ZNSt') or n.startswith('__ZN4FMOD'): continue
        out.append((a, z, stabs.plain(n), f))
    return out


def functions(path, only=None):
    """Rows, one per source file and name (the compiler writes constructors twice)."""
    seen = collections.OrderedDict()
    for a, z, n, f in own(path): seen.setdefault((f, n), []).append((a, z))
    for (f, n), l in seen.items():
        i = 'function/%s/%s' % (f, re.sub(r'\s+', ' ', n))
        if only is None or i not in only: yield i, 'function', '%d bytes' % sum(z for _, z in l), '%x' % l[0][0]


def bodies(decompiled):
    """[(address, name, text)] of a Ghidra C file."""
    text = open(decompiled, encoding='latin-1').read(); out = []
    for p in re.split(r'^// ==== ', text, flags=re.M)[1:]:
        head, body = p.split('\n', 1); name, at = head.rsplit(' @ ', 1); full = re.search(r'/\* ([^(\n]*)\(', body)
        out.append((int(at, 16), full.group(1) if full else name, body))
    return out


def calls(decompiled, keep):
    """Each place that draws a picture or asks for a sound: one row per function, call and constant argument."""
    seen = collections.OrderedDict()
    for a, n, b in bodies(decompiled):
        if not keep(a, n): continue
        body = b.split('\n{', 1)[-1]
        for m in CALL.finditer(body):
            i = j = m.end(); depth = 1
            while depth and j < len(body): depth += (body[j] == '(') - (body[j] == ')'); j += 1
            args = split(body[i:j - 1]); kind = 'cue' if m.group(1) in SOUND else 'draw'
            num = [x for x in args if re.fullmatch(r'-?(0x[0-9a-f]+|\d+)', x)]
            first = ','.join(x if x in num else '?' for x in (args[:2] if kind == 'draw' and len(args) > 1 else args[:1]))
            if args and args[0] in ('this', 'param_1') and len(args) > 2 and kind == 'draw' and args[0] == 'this': first = ','.join(x if x in num else '?' for x in args[1:3])
            seen.setdefault((n, m.group(1), first), []).append(a)
    for (n, c, f), l in seen.items(): yield '%s/%s/%s(%s)' % ('cue' if c in SOUND else 'draw', n.replace(' ', '_').replace('*', ''), c, f), 'cue' if c in SOUND else 'draw', '%d places' % len(l) if len(l) > 1 else '', '%x' % l[0]


def split(s):
    out, depth, cur = [], 0, ''
    for c in s:
        depth += (c in '([') - (c in ')]')
        if c == ',' and not depth: out.append(re.sub(r'\s+', ' ', cur).strip()); cur = ''
        else: cur += c
    return out + [re.sub(r'\s+', ' ', cur).strip()] if cur.strip() else out


def pictures(folder, name):
    import textures
    for t in textures.textures(folder): yield 'picture/%s/%04d' % (name, t['rec']), 'picture', '%d x %d' % (t['w'], t['h']), 'record %d' % t['rec']


def texts(folder, name, first=0):
    """Text records of a language pack: short printable records. The text itself stays out of the list."""
    for p in sorted(glob.glob(os.path.join(folder, '*.bin'))):
        d = open(p, 'rb').read()
        if not 2 <= len(d) <= 4000: continue
        s = d.split(b'\0')[0]
        if len(s) >= 2 and len(d) - len(s) <= 4 and all(c >= 32 or c in (10, 13) for c in s) and re.search(rb'[A-Za-z0-9]', s): yield 'text/%s/%s' % (name, os.path.basename(p)[:4]), 'text', '%d characters' % len(s), 'record ' + os.path.basename(p)[:4]


def sounds(folder):
    for p in sorted(glob.glob(os.path.join(folder, '**', '*.ogg'), recursive=True)): yield 'sound/' + os.path.basename(p)[:-4], 'sound', '%d bytes' % os.path.getsize(p), os.path.relpath(p, folder).replace('\\', '/').split('.app/')[-1]
