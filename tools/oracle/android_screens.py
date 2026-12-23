"""Run whole screens of the user's own Android 1.15 build (phone layout) under Unicorn and log what they draw.

The real AppData constructor, loadResources, Core::settingsInit and the screen's own constructor / init / process / handleInput / render run; only the
file reads, the GL calls and the lowest drawing calls are replaced. Each quad is logged with its image slot and frame.
usage: d = Droid(); s = d.screen('StageSelectScreen'); d.render(s) -> list of tuples
command line: android_screens.py <ScreenClass> [frames]"""
import glob, os, re, struct, sys
from pathlib import Path
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path[:0] = [str(HERE), str(HERE.parent)]
from ccr_oracle import BASE, Oracle, STUB, f2u, s32, u2f
from extract_android import elf_symbols
from unicorn import UC_HOOK_CODE, UcError
from unicorn.arm_const import *

BIG, BIG_SIZE = 0x20000000, 0x08000000
R = (UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3)


def default_build():
    dirs = sorted(glob.glob(str(ROOT / 'local/cache/assets/android/*1_15*')))
    lib = os.environ.get('CCR_ANDROID_LIB', 'D:/CCR-Scratch-Files/analysis/extracted/apk115/lib/armeabi/libccrjni.so')
    return lib, dirs[0]


class Droid:
    def __init__(self, language=0, phone=-1, trace=False):
        lib, self.build = default_build()
        self.o = o = Oracle(lib); self.uc = o.uc; self.trace = trace
        o.uc.mem_map(BIG, BIG_SIZE); o.heap_ptr = BIG
        self.syms, _ = elf_symbols(o.d)
        self.names = sorted((v[0] & ~1, k) for k, v in self.syms.items() if v[0])
        self.lang = ('en', 'fr', 'de', 'es', 'it', 'ja')[language] if language < 6 else 'en'
        self.log, self.sounds, self.bound, self.raw, self.anchored = [], [], -1, {}, set()
        self.overrides = {}
        o.handlers = {n: getattr(self, 'c_' + n) for n in ('sprintf', 'strlen', 'strcpy', 'strcat', 'strcmp', 'memmove', 'snprintf', 'calloc', 'realloc', 'memcmp', 'strncpy') }
        o.handlers['glScissor'] = lambda uc: self.log.append(('scissor',) + tuple(s32(uc.reg_read(r)) for r in R)) or 0
        for n in ('glEnable', 'glDisable'):
            o.handlers[n] = lambda uc, n=n: self.log.append((n, hex(uc.reg_read(UC_ARM_REG_R0)))) or 0
        for n in ('glPushMatrix', 'glPopMatrix'):
            o.handlers[n] = lambda uc, n=n: self.log.append((n,)) or 0
        for n in ('glTranslatef', 'glScalef'):
            o.handlers[n] = lambda uc, n=n: self.log.append((n,) + tuple(u2f(uc.reg_read(r)) for r in R[:3])) or 0
        H = {
            'BHLib_GetRawResource': self.h_raw, 'BHLib_GetResourceUncompressedSize': self.h_size, 'BHLib_CreateTextureSpace': lambda a: self.alloc(0x40),
            '_ZN7AppData20putTextureIntoTSpaceEii': self.h_put, '_ZN7AppData16bindTextureSpaceEi': self.h_bind, '_ZN7AppData18flushRenderBuffersEv': lambda a: 0,
            'BHLib_RenderTexture': self.h_quad, 'BHLib_RenderFilledRect': self.h_fill, 'BHLib_RenderAlphaFilledRect': self.h_afill, 'BHLib_PrintString': self.h_text,
            '_ZN7AppData7playSFXEi': lambda a: self.sounds.append(('sfx', a(1))) or 0, '_ZN7AppData8playSongEi': lambda a: self.sounds.append(('song', s32(a(1)))) or 0,
            '_ZN7AppData8stopSongEv': lambda a: self.sounds.append(('stop',)) or 0, '_ZN7AppData15clearAllTSpacesEv': lambda a: 0,
            '_ZN7AppData9initAudioEv': lambda a: 0, '_ZN5Comms4initEP7AppData': lambda a: 0, '_ZN7AppData14reloadTexturesEb': lambda a: 0,
        }
        for n in ('_Znwj', '_Znaj'): o.handlers[n] = lambda uc: self.alloc(uc.reg_read(UC_ARM_REG_R0))
        i16 = lambda v: struct.unpack('<h', struct.pack('<H', v & 0xffff))[0]
        def fast(name, color=False, extra=0):
            def f(a):
                x, y, w, h = (i16(a(i)) for i in range(4)); us = [u2f(a(i)) for i in range(4, 8)]
                self.quad(x, y, w, h, *us, *((a(8) & 255, a(9) & 255, a(10) & 255, a(11) & 255) if color else (255,) * 4), *[round(u2f(a(8 + k)), 3) for k in range(extra)]); return 0
            return f
        for n, c, e in (('BHLib_RenderTextureFast', False, 0), ('BHLib_RenderTextureFastColor', True, 0), ('BHLib_RenderTextureFastScale', False, 7), ('BHLib_RenderTextureFastScale3', False, 7)): self.hook(n, fast(n, c, e))
        for n, fn in H.items(): self.hook(n, fn)
        for n in self.syms:   # file access of saves, the network and the platform layer: absent, as on a first start
            if re.search(r'(save|load)(Game|Options|Data|Extra|Achievement)[A-Za-z]*E', n) and n.startswith('_ZN7AppData'): self.hook(n, lambda a: 0)
        for n in self.syms:
            if n.startswith(('_ZN5Comms', 'java_')) and n not in H: self.hook(n, lambda a: 0)
        if trace: o.uc.hook_add(UC_HOOK_CODE, self.h_trace, begin=BASE, end=BASE + 0x80000)
        self.app = self.alloc(0x9000); o.write(self.sym('global_appdata'), struct.pack('<I', self.app))
        o.write(self.app + 0x697c, struct.pack('<i', phone))
        for n, v in (('bhlib_screen_width', 480), ('bhlib_screen_height', 320), ('viewport_width', 480), ('viewport_height', 320)): o.write(self.sym(n), struct.pack('<i', v))
        self.call('_ZN4Core12settingsInitEv', n=20000000)
        self.call('_ZN7AppDataC1Ei', self.app, phone)
        o.write(self.app + 0x6c80, struct.pack('<I', self.alloc(0x100)))      # resource pack handle (never read: BHLib_GetRawResource is replaced)
        o.write(self.app + 0x6c84, struct.pack('<i', language))
        self.call('_ZN7AppData13loadResourcesEv', self.app, n=50000000)
        self.call('_ZN7AppData12loadTileMapsEv', self.app)

    # ---- plumbing
    def alloc(self, n, fill=True):
        o = self.o; p = o.heap_ptr; o.heap_ptr = (p + n + 15) & ~15; return p
    def sym(self, n): return BASE + (self.syms[n][0] & ~1)
    def where(self, a):
        a -= BASE; best = ('?', 0)
        for v, k in self.names:
            if v <= a: best = (k, a - v)
            else: break
        return '%s+%#x' % best
    def call(self, fn, *args, n=8000000):
        off = self.syms[fn][0] & ~1 if isinstance(fn, str) else fn
        try: r = self.o.call(off, *args, maxinsn=n)
        except UcError as e:
            raise RuntimeError('%s in %s from %s (%s)' % (e, self.where(self.uc.reg_read(UC_ARM_REG_PC)), self.where(self.uc.reg_read(UC_ARM_REG_LR) & ~1), fn)) from None
        if self.uc.reg_read(UC_ARM_REG_PC) != STUB + 0x8000: raise RuntimeError('%s did not return; at %s' % (fn, self.where(self.uc.reg_read(UC_ARM_REG_PC))))
        return r
    def hook(self, name, fn):
        if name not in self.syms: return
        a = self.sym(name)
        def h(uc, addr, size, user):
            sp = uc.reg_read(UC_ARM_REG_SP)
            arg = lambda i: uc.reg_read(R[i]) if i < 4 else self.o.u32(sp + 4 * (i - 4))
            r = fn(arg)
            uc.reg_write(UC_ARM_REG_R0, (r or 0) & 0xffffffff); uc.reg_write(UC_ARM_REG_PC, uc.reg_read(UC_ARM_REG_LR))
        self.uc.hook_add(UC_HOOK_CODE, h, begin=a, end=a)
    def h_trace(self, uc, addr, size, user):
        for v, k in self.names:
            if v == addr - BASE: print('  >', k); break
    def cstr(self, p, wide=False):
        out = []
        while p and len(out) < 2000:
            v = int.from_bytes(self.o.read(p, 2 if wide else 1), 'little'); p += 2 if wide else 1
            if not v: break
            out.append(v)
        return ''.join(map(chr, out))
    # ---- C library
    def c_sprintf(self, uc, base=1, dst=None):
        a = [uc.reg_read(r) for r in R] + list(struct.unpack('<8I', self.o.read(uc.reg_read(UC_ARM_REG_SP), 32)))
        fmt, args = self.cstr(a[base]), a[base + 1:]
        def rep(m):
            if m.group(0) == '%%': return '%'
            v = args.pop(0); return self.cstr(v) if m.group(0)[-1] == 's' else m.group(0).replace('i', 'd') % (s32(v) if m.group(0)[-1] in 'di' else v)
        t = re.sub(r'%0?\d*[dsiuxXc%]', rep, fmt); self.o.write(a[0], t.encode('latin-1') + b'\0'); return len(t)
    def c_snprintf(self, uc): return self.c_sprintf(uc, 2)
    def c_strlen(self, uc): return len(self.cstr(uc.reg_read(R[0])))
    def c_strcpy(self, uc): d = uc.reg_read(R[0]); self.o.write(d, self.cstr(uc.reg_read(R[1])).encode('latin-1') + b'\0'); return d
    c_strncpy = c_strcpy
    def c_strcat(self, uc): d = uc.reg_read(R[0]); self.o.write(d + len(self.cstr(d)), self.cstr(uc.reg_read(R[1])).encode('latin-1') + b'\0'); return d
    def c_strcmp(self, uc): a, b = self.cstr(uc.reg_read(R[0])), self.cstr(uc.reg_read(R[1])); return (a > b) - (a < b)
    def c_memcmp(self, uc): n = uc.reg_read(R[2]); a, b = self.o.read(uc.reg_read(R[0]), n), self.o.read(uc.reg_read(R[1]), n); return (a > b) - (a < b)
    def c_memmove(self, uc): d, s, n = (uc.reg_read(r) for r in R[:3]); self.o.write(d, self.o.read(s, n)); return d
    def c_calloc(self, uc): return self.alloc(uc.reg_read(R[0]) * uc.reg_read(R[1]))
    def c_realloc(self, uc): return self.alloc(uc.reg_read(R[1]))
    # ---- resources
    def record(self, rid):
        if rid not in self.raw:
            pack, k = ('main', rid) if rid < 576 else (self.lang, rid - 576)
            p = Path(self.build, 'libccrjni', pack, '%04d.bin' % k); self.raw[rid] = p.read_bytes() if p.exists() else b''
        return self.raw[rid]
    def h_raw(self, a):
        d = self.record(a(1)); keep = d if a(3) or len(d) < 0x40000 else d[:0x40000]
        p = self.alloc(len(keep) + 16) if a(3) == 1 or not a(2) else a(2); self.o.write(p, keep); return p
    def h_size(self, a): return len(self.record(a(1)))
    def slot_tex(self, slot): return self.o.u32(self.app + 4 * (slot + 0x1a6c))
    def h_put(self, a):
        slot = s32(a(1)); t = self.slot_tex(slot); self.o.write(t + 8, struct.pack('<I', slot + 1)); self.pending(slot); return 1
    def pending(self, slot):   # what BHLib_AllocFromTextureSpace does to the frame table on every placement: BHLib_SetTextureAnchor (sizes - 2, UVs of the inset rectangle)
        if slot in self.anchored: return
        self.anchored.add(slot); tab = self.o.u32(self.slot_tex(slot) + 0x28); n = self.o.u32(tab)
        for i in range(n if n < 4000 else 0):
            e = tab + 4 + 36 * i; w, h = struct.unpack('<2h', self.o.read(e + 16, 4))
            self.o.write(e, struct.pack('<4f2h', i + 1, i + 1.25, i + 1.5, i + 1.75, w - 2, h - 2))   # UVs name the frame, so a quad says which one it shows
    def h_bind(self, a): self.bound = s32(a(1)) - 1; return 0
    # ---- drawing
    def quad(self, x, y, w, h, u0, v0, u1, v1, r=255, g=255, b=255, al=255, *rest):
        fr = int(min(u0, u1)) - 1 if min(u0, u1) >= 1 else -1; flip = ('h' if u0 > u1 else '') + ('v' if v0 > v1 else '')
        self.log.append(('quad', hex(self.bound), fr, round(x, 2), round(y, 2), round(w, 2), round(h, 2), r, g, b, al) + rest + (flip,))
    def h_quad(self, a):
        self.quad(*(u2f(a(i)) for i in range(8)), *(a(i) for i in range(8, 12)), *(round(u2f(a(i)), 3) for i in range(12, 15))); return 0
    def h_fill(self, a): self.log.append(('fill',) + tuple(round(u2f(a(i)), 2) for i in range(4)) + tuple(a(i) for i in range(4, 8))); return 0
    def h_afill(self, a): self.log.append(('alphafill',) + tuple(round(u2f(a(i)), 2) for i in range(4)) + tuple(hex(a(i)) for i in range(4, 8))); return 0
    def h_text(self, a):
        font = self.o.u32(a(0)); slot = next((k for k in range(175) if self.slot_tex(k) == font), -1)
        self.log.append(('text', slot, self.cstr(a(1), self.lang == 'ja'), round(u2f(a(2)), 2), round(u2f(a(3)), 2), a(4) & 255, a(5) & 255, a(6) & 255, a(7) & 255, round(u2f(a(8)), 3), a(9) & 0xffff, a(10) & 255)); return 0
    # ---- screens
    def screen(self, cls, size=0x2000):
        p = self.alloc(size); c = '_ZN%d%sC1Ev' % (len(cls), cls); self.cls = cls; self.call(c, p); return p
    def method(self, name): return next(k for k in self.syms if k.startswith('_ZN%d%s%d%sE' % (len(self.cls), self.cls, len(name), name)))
    def init(self, s): self.call(self.method('init'), s)
    def process(self, s, us=16384.0): self.call(self.method('process'), s, f2u(us))
    def render(self, s): self.log = []; self.call(self.method('render'), s, n=20000000); return self.log
    def items(self, s):
        """AppScreen's MenuItems: 40-byte records from +8 (count at +4): flags, id, x, y, w, h."""
        n = self.o.u32(s + 4); return [struct.unpack('<10i', self.o.read(s + 8 + 40 * i, 40)) for i in range(min(n, 80))]


if __name__ == '__main__':
    d = Droid(trace='-t' in sys.argv); s = d.screen(sys.argv[1]); d.init(s)
    print('state', hex(d.o.u32(d.app + 0x6c88)), 'sounds', d.sounds, 'unhandled', d.o.unhandled)
    for it in d.items(s): print('item', [hex(v) if abs(v) > 5000 else v for v in it])
    for k in range(int(sys.argv[2]) if len(sys.argv) > 2 and sys.argv[2].isdigit() else 40): d.process(s)
    for l in d.render(s): print(*l)
    print('state', hex(d.o.u32(d.app + 0x6c88)), 'sounds', d.sounds, 'unhandled', d.o.unhandled)
