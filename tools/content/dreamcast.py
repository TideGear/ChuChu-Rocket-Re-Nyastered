"""The Dreamcast game's contents, from its program (1ST_READ.BIN) and disc: modes and their phases, tasks, models, sound cues, songs, pictures, files, texts.
items(root) -> rows (id, kind, name, address). Pictures are named by archive and texture, as the disc names them."""
import collections, hashlib, os, re, struct, sys
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path[:0] = [os.path.join(HERE, '..'), os.path.join(HERE, '..', 'oracle')]
FILES = 'local/cache/assets/dreamcast/files'; B, CODE_END, MODES = 0x8c010000, 0x8c07f6a0, 0x8c0b373c
LANGS = ('ENGLISH', 'FRENCH', 'GERMAN', 'JAPANIESE', 'SPANISH')
SE, MUSIC, CREATE, SWAP = (0x8c01203a, 0x8c0120d4), 0x8c012350, (0x8c01f0a0, 0x8c01f012), 0x8c01f220
LIBRARY = 0x8c176000   # from here on the program's strings belong to the modem, network and system libraries


def present(root): return os.path.exists(os.path.join(root, FILES, '1ST_READ.BIN'))


def strings(d, start, end):
    """Runs of printable text (cp1252, Shift-JIS) of three characters or more, with their addresses."""
    for m in re.finditer(rb'(?:[\x20-\x7e\xa0-\xff\x0a]|[\x81-\x9f\xe0-\xef][\x40-\xfc]){3,}\0', d[start - B:end - B]):
        yield m.start() + start, m.group()[:-1]


def items(root):
    import dc_models, prs, task_inventory
    base = os.path.join(root, FILES); d = open(os.path.join(base, '1ST_READ.BIN'), 'rb').read(); u32 = lambda a: struct.unpack_from('<I', d, a - B)[0]
    for m in range(23):
        t = u32(MODES + 4 * m); yield 'mode/%02d' % m, 'mode', 'phase table', '%x' % t
        for k in range(64):
            v = u32(t + 4 * k)
            if not (B <= v < CODE_END and v % 2 == 0): break
            yield 'phase/%02d-%d' % (m, k), 'phase', 'phase %d of mode %d' % (k, m), '%x' % v
    sites = task_inventory.scan(d, set(SE) | {MUSIC, SWAP} | set(CREATE)); cue, song, task = (collections.defaultdict(set) for _ in range(3)); n = lambda v: '%x' % v if v is not None else 'run-time'
    for t, at, fn, a in sites:
        if t in SE: cue[a[0]].add(at)
        elif t == MUSIC: song[a[0]].add(at)
        else: task[(a[0], a[1]) if t in CREATE else (a[1], None)].add(at)
    known = lambda v: v is not None and B <= v < CODE_END
    seen = set()
    for (u, w), at in sorted(task.items(), key=lambda x: tuple(v or 0 for v in x[0])):
        if known(u) or known(w): yield 'task/%s-%s' % (n(u) if known(u) else 'x', n(w) if known(w) else '0'), 'task', 'made at ' + ' '.join('%x' % x for x in sorted(at)[:5]), n(u if known(u) else w)
        else:
            for x in sorted(at): yield 'task/at-%x' % x, 'task', 'its functions are chosen at run time', '%x' % x
    for c in range(128): yield 'sound/%03d' % c, 'sound', 'called at ' + ' '.join('%x' % x for x in sorted(cue[c])[:6]) if cue.get(c) else 'no constant call', 'CHU2_SE.MLT'
    for x in sorted(x for c, l in cue.items() if c is None or not 0 <= c < 128 for x in l): yield 'sound-call/%x' % x, 'sound-call', 'the cue is chosen at run time', '%x' % x
    for t in range(4, 19): yield 'music/%02d' % t, 'music', 'CD track; ' + ('asked for at ' + ' '.join('%x' % x for x in sorted(song[t])[:6]) if song.get(t) else 'no constant call'), 'track%02d' % t
    for vo, po, off, vl, pl in models(d): yield 'model/%06x' % off, 'model', '%d vertices, %d strips' % (len(vl), len(pl)), '%x' % (off + B)
    # files: once per name, with the languages that have it; pictures once per archive and texture
    where = collections.defaultdict(dict)
    for dp, _, fs in os.walk(base):
        rel = os.path.relpath(dp, base).replace('\\', '/').split('/')[0]
        for f in fs: where[(f if rel in LANGS else rel + '/' + f if rel != '.' else f).upper()][rel] = os.path.join(dp, f)
    for name, got in sorted(where.items()):
        one = got.get('ENGLISH') or next(iter(got.values())); data = {l: open(p, 'rb').read() for l, p in got.items()}; kinds = len({hashlib.md5(x).digest() for x in data.values()})
        note = '%d bytes' % len(data.get('ENGLISH') or next(iter(data.values()))) + ('' if '/' in name or '.' in got else '; %d languages, %d versions' % (len(got), kinds))
        if name.startswith('DPWWW/') or name.startswith('DPSS/') or name.startswith('DPFONT/'): continue   # the browser's own files: one row per folder below
        if name.endswith('.PVR'): yield 'picture/' + name[:-4], 'picture', note, name; continue
        yield 'file/' + name, 'file', note, name
        if name.endswith('.PRS'):
            tex = collections.OrderedDict()
            for l in data:
                for t, _ in textures(prs, data[l]): tex.setdefault(t, []).append(l)
            for t, ls in tex.items(): yield 'picture/%s/%s' % (name[:-4], t), 'picture', '%d languages' % len(ls), name
    for folder in ('DPWWW', 'DPSS', 'DPFONT'): yield 'folder/' + folder, 'file', '%d files' % sum(len(f) for _, _, f in os.walk(os.path.join(base, folder))), folder
    # texts: groups of strings standing together
    named = {v for (v,) in struct.iter_unpack('<I', d[:len(d) & ~3])}; group = []; end = 0
    def out(): return 'text/%x' % group[0][0], 'text', '%d strings, %d characters' % (len(group), sum(len(s) for _, s in group)), '%x' % group[0][0]
    for at, s in strings(d, CODE_END, LIBRARY):
        lead = next((k for k in range(len(s)) if at + k in named), None)      # a pointer names it, or it follows such a string
        if lead is None and not (group and at - end <= 8): continue
        at, s = (at + lead, s[lead:]) if lead else (at, s)
        if len(s) < 3 or not re.search(rb'[A-Za-z\x81-\xef]{3}', s): continue
        if group and at - end > 64: yield out(); group = []
        group.append((at, s)); end = at + len(s) + 1
    if group: yield out()
    for l in LANGS: yield 'language/' + l, 'language', '%d files' % len(os.listdir(os.path.join(base, l))), l


def models(d):
    import dc_models
    for r in dc_models.find_models(d, B): yield r


def textures(prs, data):
    try: return prs.unpack_pvm(prs.prs_decompress(data))
    except Exception: return []
