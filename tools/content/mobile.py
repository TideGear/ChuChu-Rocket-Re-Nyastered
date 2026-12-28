"""Contents of the iOS and Android versions: their own functions (by source file), every picture of the packs, each place that draws or plays something,
sound files, texts. Used by ipad.py, iphone.py and android.py."""
import collections, glob, json, os, re, sys
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path[:0] = [HERE, os.path.join(HERE, '..')]
LIBRARY = re.compile(r'fmod|codec|output|dsp|^(MG|MoreGames|DataCache|Flurry)|vorbis|ogg|flac|mpeg|revmodel|^$', re.I)   # sound engine, the "More Games" advert pages and Flurry's adverts
OWN_AFTER = 'protocol.cpp', 'netutils.cpp'
CALL = re.compile(r'\b(drawImage\w*|drawButton|drawFrame|addRendernode\w*|addButtonRect|ChuSECall|SECallForMouse|BGM_Play|BGM_Change)\s*\(')
SOUND = ('ChuSECall', 'SECallForMouse', 'BGM_Play', 'BGM_Change')
DIRECT = re.compile(r'\b(AppData::play(?:SFX|Song)|_?BHLib_(?:Render\w+|PrintString))\s*\(')
CONTROL = re.compile(r'\bAppData::(stopSong|stopAllSFX|setSongVolume)\s*\(')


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
    with open(decompiled, encoding='latin-1') as source:
        text = source.read()
    out = []
    for p in re.split(r'^// ==== ', text, flags=re.M)[1:]:
        head, body = p.split('\n', 1); name, at = head.rsplit(' @ ', 1); full = re.search(r'/\* ([^(\n]*)\(', body)
        out.append((int(at, 16), full.group(1) if full else name, body))
    return out


def calls(decompiled, keep, build=''):
    """Group gameplay calls within one function body. Keep direct UI calls per site."""
    seen = collections.OrderedDict()
    direct = []
    for a, n, b in bodies(decompiled):
        if not keep(a, n): continue
        body = b.split('\n{', 1)[-1]
        # Menu code bypasses Render and ChuSECall. Keep each occurrence, including
        # repeated calls with the same arguments and calls in older phone builds.
        owner = n
        if n.startswith('WARNING:'):
            qualified = re.search(r'/\* ([\w:~]+)\(', b)
            owner = qualified[1] if qualified else 'FUN_%08x' % a
        owner = owner.replace(' ', '_').replace('*', '')
        for index, m in enumerate(DIRECT.finditer(body), 1):
            call = m[1].lstrip('_')
            kind = 'draw'
            if call.startswith('AppData::'):
                kind = 'cue'
                args = arguments(body, m.end())
                # Ghidra emits the receiver as the first argument.
                value = args[1] if len(args) == 2 and re.fullmatch(r'-?(0x[0-9a-f]+|\d+)', args[1]) else '?'
                call += '(' + value + ')'
            key = '%s/direct/%s%s@%x/%03d/%s' % (kind, build, owner, a, index, call)
            direct.append((key, kind, 'body line %d' % (body.count('\n', 0, m.start()) + 1), '%x' % a))
        # Number controls separately so adding a stop does not renumber the
        # previously compared draw and playback sites within the same function.
        for index, m in enumerate(CONTROL.finditer(body), 1):
            key = 'cue/control/%s%s@%x/%03d/AppData::%s' % (build, owner, a, index, m[1])
            direct.append((key, 'cue', 'body line %d' % (body.count('\n', 0, m.start()) + 1), '%x' % a))
        for m in CALL.finditer(body):
            args = arguments(body, m.end()); kind = 'cue' if m.group(1) in SOUND else 'draw'
            num = [x for x in args if re.fullmatch(r'-?(0x[0-9a-f]+|\d+)', x)]
            first = ','.join(x if x in num else '?' for x in (args[:2] if kind == 'draw' and len(args) > 1 else args[:1]))
            if args and args[0] in ('this', 'param_1') and len(args) > 2 and kind == 'draw' and args[0] == 'this': first = ','.join(x if x in num else '?' for x in args[1:3])
            seen.setdefault((n, m.group(1), first), []).append(a)
    for (n, c, f), sites in seen.items():
        # Local and network battle both define FB_Exe_GAME. A shared name
        # and argument need not imply the same trigger or timing.
        kind = 'cue' if c in SOUND else 'draw'
        name = n.replace(' ', '_').replace('*', '')
        for address, count in collections.Counter(sites).items():
            owner = name if address == sites[0] else '%s%s@%x' % (build, name, address)
            key = '%s/%s/%s(%s)' % (kind, owner, c, f)
            yield key, kind, '%d places' % count if count > 1 else '', '%x' % address
    yield from direct


def arguments(body, start):
    end = start
    depth = 1
    while depth and end < len(body):
        depth += (body[end] == '(') - (body[end] == ')')
        end += 1
    return split(body[start:end - 1])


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
