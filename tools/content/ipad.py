"""ChuChu Rocket! HD 1.0 (iPad)."""
import os
import mobile
PROGRAM, PACKS = 'analysis/thin/CCR_ios_hd10', 'analysis/assets/ios_hd10'


def present(root): return os.path.exists(os.path.join(root, PROGRAM)) and os.path.isdir(os.path.join(root, PACKS))


def items(root):
    p = lambda *x: os.path.join(root, *x); mine = {a & ~1 for a, _, _, _ in mobile.own(p(PROGRAM))}
    yield from mobile.functions(p(PROGRAM))
    yield from mobile.calls(p('analysis/decomp/ios_hd10/CCR_ios_hd10.c'), lambda a, n: a in mine)
    for k in ('ccrpad', 'ccrpad_en'): yield from mobile.pictures(p(PACKS, k), k)
    yield from mobile.texts(p(PACKS, 'ccrpad_en'), 'ccrpad_en')
    yield from mobile.sounds(p('analysis/extracted/ios_hd10/Payload'))
    for l in ('en', 'fr', 'it', 'de', 'es', 'ja'): yield 'language/' + l, 'language', 'pack ccrpad_' + l, 'ccrpad_' + l
