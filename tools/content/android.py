"""ChuChu Rocket! for Android: 1.15 whole, and the pictures 1.14 has that differ."""
import hashlib, os, re
import mobile
LIB = 'analysis/decomp/android_arm/libccrjni.so'; PACKS = 'analysis/assets/android_apk115/libccrjni'
RUNTIME = re.compile(r'^(__|_Unwind|_fini|_init|operator|std|unwind|get_eit|unexpected|_?gl[A-Z]|sqrt|(str|mem)\w+$|\w*printf|f(open|close|read|write|seek|tell)$)|^(__cxa|~?__|_GLOBAL)')


def present(root): return os.path.exists(os.path.join(root, LIB + '.c')) and os.path.isdir(os.path.join(root, PACKS))


def items(root):
    p = lambda *x: os.path.join(root, *x); seen = {}
    for l in open(p(LIB + '.functions.txt'), encoding='latin-1'):
        at, size, name = l.rstrip('\n').split('\t'); at = int(at, 16)
        if int(size) <= 12 and at < 0x24800 or RUNTIME.search(name) or at >= 0x6a800: continue   # imports, and the compiler's runtime at the end
        seen.setdefault(name, []).append((at, int(size)))
    for n, l in sorted(seen.items(), key=lambda x: x[1][0]):
        for k, (at, z) in enumerate(sorted(l)): yield 'function/%s%s' % (n.replace(' ', '_'), '@%x' % at if len(l) > 1 else ''), 'function', '%d bytes' % z, '%x' % at
    yield from mobile.calls(p(LIB + '.c'), lambda a, n: True)
    one = p('analysis/jadx_apk115')
    for dp, _, fs in os.walk(one):
        for f in fs:
            if f.endswith('.java') and f != 'R.java':
                text = open(os.path.join(dp, f), encoding='utf-8').read()
                for m in sorted(set(re.findall(r'^\s+(?:(?:public|private|protected|static|final|native|synchronized)\s+)+[\w<>\[\]. ]+?\s(\w+)\(', text, re.M))): yield 'java/%s/%s' % (f[:-5], m), 'java', '', f
    packs = [('main', p(PACKS, 'main'))] + [(l, p(PACKS, l)) for l in ('en',)]
    for n, d in packs: yield from mobile.pictures(d, n)
    yield from mobile.texts(p(PACKS, 'en'), 'en')
    yield from mobile.sounds(p('analysis/extracted/apk115/res'))
    for l in ('de', 'en', 'es', 'fr', 'it', 'ja'): yield 'language/' + l, 'language', 'pack ' + l, l
