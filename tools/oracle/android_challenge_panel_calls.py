"""Record the draw calls of Android 1.15's Challenge panels (phone layout): the intro node 0x1f49c and the failure node
0x20294 that ChallengeLoop registers with Render::addRendernodeFixed, and the function at 0x1fd44.
Strings print as #<record> (the resolved text record, AppData::getActualResourceID with the phone table).
usage: android_challenge_panel_calls.py <libccrjni.so> <intro|fail|clear|0xADDR> [stage choice bcd time]"""
from pathlib import Path
import re, struct, sys
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
from ccr_oracle import BASE, HEAP, Oracle, u2f, s32
from extract_android import elf_symbols
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from unicorn import UC_HOOK_CODE
from unicorn.arm_const import *

GOT = 0x69498
PACKS = str(Path(__file__).resolve().parents[2] / 'analysis' / 'assets' / 'android_apk115' / 'libccrjni')
FUNCS = {'intro': 0x1f49c, 'fail': 0x20294, 'clear': 0x1fd44, 'pause': 0x2f95c}   # pause: ChallengeGameScreen::render with PA_IsPaused = 1


def cstr(o, p, wide=False):
    out = bytearray()
    while len(out) < 400:
        c = o.read(p, 2 if wide else 1)
        v = int.from_bytes(c, 'little')
        if not v: break
        out += bytes([v & 0xff]) if not wide else (bytes([v]) if v < 256 else b'?')
        p += 2 if wide else 1
    return out.decode('latin-1')


def run(path, fn, stage=0, choice=0, bcd=0x2500, time=0, args=(0, 0), keep=(), language=0):
    o = Oracle(str(path))
    syms, _ = elf_symbols(o.d)
    A = lambda n: BASE + (syms[n][0] & ~1)
    slot = lambda off: o.u32(BASE + GOT + off)
    o.write(slot(0x520), struct.pack('<I', A('dataPhone')))
    o.write(slot(0x56c), struct.pack('<i', 0))
    app = HEAP + 0x10000
    o.write(slot(0x31c), struct.pack('<I', app))
    o.write(app + 0x6c84, struct.pack('<i', language))  # Japanese (5) adjusts text independently of frames
    o.write(app + 0x697c, struct.pack('<i', -1))                     # phone resource table
    o.write(app + 0x6c88, struct.pack('<i', 0x42 if fn == 0x2f95c else 0x40))   # render: a state outside 0x3e..0x41 skips the board, leaving the pause branch
    # texture objects for the image slots the panels size from: AppData[(slot + 0x1a6c) * 4] -> object, +0x28 -> frame table (count + 36-byte
    # entries) as BHLib_SetTextureAnchor leaves it (size shorts - 2); records by the game's slot mapping (tools/export_android_images.py)
    import export_android_images as X
    ta, tb, tphone, _ = X.tables(o.d)
    packroot = PACKS
    for slotid in range(175):
        try: frec = struct.unpack_from('<I', o.d, tphone + 4 * struct.unpack_from('<I', o.d, tb + 4 * slotid)[0])[0]
        except struct.error: continue
        pack, rec = ('main', frec) if frec < 576 else ('en', frec - 576)
        try: data = bytearray(open('%s/%s/%04d.bin' % (packroot, pack, rec), 'rb').read())
        except OSError: continue
        n, = struct.unpack_from('<I', data)
        if not n or len(data) != 4 + 36 * n: continue
        for i in range(n):
            w, h = struct.unpack_from('<hh', data, 4 + 36 * i + 16)
            if w: struct.pack_into('<hh', data, 4 + 36 * i + 16, w - 2, h - 2)
        obj = o.alloc(0x40) if hasattr(o, 'alloc') else None
        if obj is None:
            obj = HEAP + 0x200000 + slotid * 0x40
        tab = HEAP + 0x280000 + slotid * 0x1000
        o.write(tab, bytes(data[:0x1000]))
        o.write(obj + 0x28, struct.pack('<I', tab))
        o.write(app + 4 * (slotid + 0x1a6c), struct.pack('<I', obj))
    o.write(BASE + 0x16b614 + 0x24, struct.pack('<i', stage))       # Challenge mode block (ghidra 0x17b614) +0x24: stage, read by the intro
    strings = HEAP + 0x40000
    for k in range(4000):                                           # text table: record k -> "#k"
        o.write(strings + 8 * k, b'#%d\x00' % k)
        o.write(app + 4 * (k + 0x1b2a) + 4, struct.pack('<I', strings + 8 * k))
    calls = []

    def sprintf(uc, wide=False):
        dst, fmt = uc.reg_read(UC_ARM_REG_R0), uc.reg_read(UC_ARM_REG_R1)
        f = cstr(o, fmt, wide)
        args = [uc.reg_read(UC_ARM_REG_R2), uc.reg_read(UC_ARM_REG_R3)] + list(struct.unpack('<4I', o.read(uc.reg_read(UC_ARM_REG_SP), 16)))
        def rep(m):
            t = m.group(0)
            if t == '%%': return '%'
            v = args.pop(0)
            return cstr(o, v, wide) if t.endswith('s') else (t % s32(v) if t.endswith('d') else '?')
        text = re.sub(r'%(?:0?\d*d|[s%])', rep, f)
        o.write(dst, (text.encode('utf-16-le') if wide else text.encode('latin-1')) + b'\x00\x00')
        return len(text)
    o.handlers = {'sprintf': sprintf}
    hooks = {A('_ZN6Render9drawFrameEiiiiii'): 'frame', A('_ZN6Render11printStringEPKhffhhhhftbi'): 'str',
             A('_ZN6Render10drawButtonEffPhb'): 'button', A('_ZN6Render9drawImageEiiffif'): 'img',
             A('_ZN7AppData11drawTilemapEP9BHTEXTUREPhffi'): 'tilemap', A('BHLib_RenderFilledRect'): 'fill',
             A('_ZN6Render12getAlphaRectEv'): 'alpha', A('_Z14GA_GetStageNumv'): 'stage', A('_ZN5Input7getDataEi'): 'data',
             A('_Z13TI_GetBCDTimev'): 'bcd', A('_ZN4Data16getChallengeTimeEi'): 'time', A('_ZN7AppData14getFirstTextIDEv'): 'first',
             A('_Z18PA_SetPauseDisablev'): 'nop', A('_Z14GA_OffGameFlagv'): 'nop', A('_Z9ChuSECallii'): 'se',
             A('_ZN5Input7setDataEii'): 'setdata', A('_ZN5Input10clearFlagsEb'): 'nop', A('wide_sprintf'): 'wsprintf',
             A('_Z11PA_IsPausedv'): 'paused', A('_ZN5Input12isArrowValidEi'): 'nop', A('_ZN6Render15drawPauseBannerEffb'): 'banner'}

    def hook(uc, addr, size, data):
        kind = hooks[addr]
        r = [uc.reg_read(x) for x in (UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3)]
        sp = uc.reg_read(UC_ARM_REG_SP)
        st = struct.unpack('<8I', o.read(sp, 32))
        ret = 0
        if kind == 'frame':
            calls.append('frame %d %d %d %d %d %d' % (s32(r[0]), s32(r[1]), s32(r[2]), s32(r[3]), s32(st[0]), s32(st[1])))
        elif kind == 'str':   # printString(text, x, y, r, g, b, a, scale, align, vcenter, font)
            calls.append('str %r %.1f %.1f %d %d %d %d %.3f %d %d %d' % (cstr(o, r[0]), u2f(r[1]), u2f(r[2]), r[3] & 255, st[0] & 255, st[1] & 255, st[2] & 255, u2f(st[3]), st[4] & 0xffff, st[5] & 255, s32(st[6])))
        elif kind == 'button':
            calls.append('button %.1f %.1f %r %d' % (u2f(r[0]), u2f(r[1]), cstr(o, r[2]), r[3] & 255))
        elif kind == 'img':
            calls.append('img %d %d %.2f %.2f %d %.3f' % (r[0], r[1], u2f(r[2]), u2f(r[3]), s32(st[0]), u2f(st[1])))
        elif kind == 'img7':
            calls.append('img %d %d %.2f %.2f %d %.3f %d' % (r[0], r[1], u2f(r[2]), u2f(r[3]), s32(st[0]), u2f(st[1]), s32(st[2])))
        elif kind == 'tilemap':
            calls.append('tilemap %.1f %.1f' % (u2f(r[3]), u2f(st[0])))
        elif kind == 'fill':
            calls.append('fill %.1f %.1f %.1f %.1f %d %d %d %d' % (u2f(r[0]), u2f(r[1]), u2f(r[2]), u2f(r[3]), st[0], st[1], st[2], st[3]))
        elif kind == 'paused':
            ret = 1
        elif kind == 'banner':
            calls.append('pauseBanner %.1f %.1f %d' % (u2f(r[0]), u2f(r[1]), r[2] & 255))
        elif kind == 'alpha':
            ret = 128
        elif kind == 'stage':
            ret = stage
        elif kind == 'data':
            ret = choice
        elif kind == 'bcd':
            ret = bcd
        elif kind == 'time':
            ret = time
        elif kind == 'se':
            calls.append('se %d %d' % (r[0], r[1]))
        elif kind == 'setdata':
            calls.append('setData %d %d' % (r[0], r[1]))
        elif kind == 'wsprintf':
            ret = sprintf(uc, True)
        uc.reg_write(UC_ARM_REG_R0, ret)
        uc.reg_write(UC_ARM_REG_PC, uc.reg_read(UC_ARM_REG_LR))

    for k in keep: hooks.pop(A(k), None)   # functions to run for real (e.g. Render::drawFrame when tracing it)
    hooks[A('_ZN6Render9drawImageEiiffifi')] = 'img7'
    for a in hooks:
        o.uc.hook_add(UC_HOOK_CODE, hook, begin=a, end=a)
    try:
        if fn == 0x2f95c and args == (0, 0):
            screen = o.alloc(0x1000) if hasattr(o, 'alloc') else HEAP + 0x300000
            args = (screen, 0)
        o.call(fn, *args)
    except Exception:
        print('fault pc', hex(o.uc.reg_read(UC_ARM_REG_PC) - BASE), calls[-3:])
        raise
    if o.unhandled: print('unhandled imports', o.unhandled)
    return calls


if __name__ == '__main__':
    which = sys.argv[2]
    if which in ('frame', 'button'):   # frame kind x y w h alpha | button x y selected: run the Render routine itself
        v = [int(x, 0) for x in sys.argv[3:]]
        if which == 'frame':
            calls = run(Path(sys.argv[1]), 0x29520, args=v, keep=('_ZN6Render9drawFrameEiiiiii',))
        else:
            from ccr_oracle import f2u
            calls = run(Path(sys.argv[1]), 0x2a83c if False else None, args=())
        for c in calls: print(c)
        sys.exit(0)
    fn = FUNCS.get(which) or int(which, 0)
    a = [int(x, 0) for x in sys.argv[3:]]
    for c in run(Path(sys.argv[1]), fn, *a):
        print(c)
