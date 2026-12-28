"""ChuChu Rocket! for iPhone: 1.1.2 whole, and what 1.0.2 and 1.1 have that it has not."""
import os
import mobile, ios_packs
APPS = 'CCR_ios_v112', 'CCR_ios_102', 'CCR_ios_v11os30'


def present(root):
    return all(os.path.exists(os.path.join(root, 'analysis/thin', a)) and
               os.path.isdir(os.path.join(root, 'analysis/extracted', a[4:], 'Payload')) for a in APPS)


def items(root):
    p = lambda *x: os.path.join(root, *x); prog = p('analysis/thin', APPS[0]); mine = {a & ~1 for a, _, _, _ in mobile.own(prog)}
    rows = list(mobile.functions(prog)); have = {r[0] for r in rows}; yield from rows
    for a in APPS[1:]:
        for i, k, n, at in mobile.functions(p('analysis/thin', a), have): have.add(i); yield i, k, n + ', only in ' + a[8:], at
    rows = list(mobile.calls(p('analysis/decomp/ios_v112/CCR_ios_v112.c'), lambda a, n: a in mine, '1.1.2/')); have = {r[0] for r in rows}; yield from rows
    old = {a & ~1 for a, _, _, _ in mobile.own(p('analysis/thin', APPS[1]))}
    for r in mobile.calls(p('analysis/decomp/ios_102/CCR_ios_102.c'), lambda a, n: a in old, '1.0.2/'):
        if '/direct/' in r[0] or '/1.0.2/' in r[0]: yield r
        elif r[0] not in have: yield r[0], r[1], (r[2] + ' only in 1.0.2').strip(), r[3]
    for a in APPS:
        families = ('ccrphn',) if a == 'CCR_ios_102' else ('ccrret', 'ccrphn')
        yield from ios_packs.items(p('analysis/thin', a), p('analysis/extracted', a[4:], 'Payload'), families, a[8:] + '-')
    yield from mobile.sounds(p('analysis/extracted/ios_v112/Payload'))
    for l in ('en', 'fr', 'it', 'de', 'es', 'ja'): yield 'language/' + l, 'language', 'pack ccrret_' + l, 'ccrret_' + l
