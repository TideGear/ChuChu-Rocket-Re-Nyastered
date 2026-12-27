"""ChuChu Rocket! HD 1.0 (iPad)."""
import os
import mobile, ios_packs
PROGRAM, PAYLOAD = 'analysis/thin/CCR_ios_hd10', 'analysis/extracted/ios_hd10/Payload'


def present(root): return os.path.exists(os.path.join(root, PROGRAM)) and os.path.isdir(os.path.join(root, PAYLOAD))


def items(root):
    p = lambda *x: os.path.join(root, *x); mine = {a & ~1 for a, _, _, _ in mobile.own(p(PROGRAM))}
    yield from mobile.functions(p(PROGRAM))
    yield from mobile.calls(p('analysis/decomp/ios_hd10/CCR_ios_hd10.c'), lambda a, n: a in mine)
    yield from ios_packs.items(p(PROGRAM), p(PAYLOAD), ('ccrpad', 'ccrphn'))
    yield from mobile.sounds(p(PAYLOAD))
    for l in ('en', 'fr', 'it', 'de', 'es', 'ja'): yield 'language/' + l, 'language', 'pack ccrpad_' + l, 'ccrpad_' + l
