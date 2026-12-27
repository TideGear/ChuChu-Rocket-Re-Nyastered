"""Run whole screens of the user's own iOS 1.1.2 build (iPhone Retina layout, 960x640) under Unicorn and log what they draw.

Same recorder as android_screens.py on the other phone build: device class 7 selects the Retina layout and the ccrret pack.
usage: d = Retina(); s = d.screen('StageSelectScreen'); d.init(s); d.process(s); d.render(s) -> list of tuples
command line: ios_screens.py <ScreenClass> [frames] [-t] [-ja] [-clear] [-ipad|-iphone|-hd|-hd-unknown] ["do=w40 r t150,200 w20 r"]
  -hd: iPad HD 1.0. -hd-unknown: same program and tablet framebuffer with an unrecognised machine ID.
  do=: w<n> frames, r draw, t/m/u<x>,<y> touch down / move / up, p<offset>=<value> set a field of the screen"""
import glob, os, re, struct, sys
from pathlib import Path
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path[:0] = [str(HERE), str(HERE.parent)]
from android_screens import BIG, BIG_SIZE, Droid, R
from ios_oracle import IOSOracle, STUB, f2u, s32, u2f
from unicorn import UC_HOOK_CODE, UcError
from unicorn.arm_const import *

LANGS = ('en', 'fr', 'it', 'de', 'es', 'ja')


class Hooked(IOSOracle):
    handlers = {}
    def _hook(self, uc, addr, size, user):
        h = self.handlers.get(self.stubs.get(addr & ~1, '')[1:])
        if h: uc.reg_write(UC_ARM_REG_R0, (h(uc) or 0) & 0xffffffff)
        else: super()._hook(uc, addr, size, user)


class Retina(Droid):
    LIB, BUILD, DEVICE, PACKED, LANGUAGE, STATE, SLOTS, SETTINGS = 'CCR_ios_v112', '*v1_1_2*', 0x6a4c, 0x6d50, 0x6d54, 0x6d58, 0x6a80, '_ZN4Core12settingsInitEv'   # AppData fields and the build's numbers
    FRAMEBUFFER = None
    def __init__(self, language=0, device=7, trace=False, cleared=False):
        self.o = o = Hooked(os.environ.get('CCR_IOS_LIB', str(ROOT / 'analysis/thin' / self.LIB))); self.uc = o.uc; self.trace = trace
        self.build = sorted(glob.glob(str(ROOT / 'local/cache/assets/ios' / self.BUILD)))[0]
        self.packs = ('ccrphn' if device < 6 else 'ccrret' if device < 10 else 'ccrpad'); self.device = device
        o.uc.mem_map(BIG, BIG_SIZE); o.heap_ptr = BIG
        self.syms = {n[1:]: (a & ~1, 0) for n, a, *_ in o.m.syms if a and n.startswith('_')}
        # The size in bytes at +4 belongs to this pack's main directory. In
        # 1.1.2 the locale starts at 646 on the phone and 978 on Retina.
        self.shared = o.u32(self.sym(self.packs + '0') + 4) // 16
        self.names = sorted((v[0], k) for k, v in self.syms.items())
        self.lang = LANGS[language]
        self.log, self.sounds, self.bound, self.raw, self.anchored = [], [], -1, {}, set()
        o.handlers = {n: getattr(self, 'c_' + n) for n in ('sprintf', 'strcat', 'strcmp', 'realloc', 'memcmp')}
        o.handlers.update({n: (lambda uc: self.alloc(uc.reg_read(UC_ARM_REG_R0))) for n in ('_Znwm', '_Znam')})
        o.handlers['fmod'] = lambda uc: 0
        def link(uc):   # std::list: put a node in front of another
            node, at = uc.reg_read(UC_ARM_REG_R0), uc.reg_read(UC_ARM_REG_R1); prev = o.u32(at + 4)
            o.write(node, struct.pack('<II', at, prev)); o.write(prev, struct.pack('<I', node)); o.write(at + 4, struct.pack('<I', node)); return 0
        o.handlers['_ZNSt15_List_node_base4hookEPS_'] = link
        o.handlers['glScissor'] = lambda uc: self.log.append(('scissor',) + tuple(s32(uc.reg_read(r)) for r in R)) or 0
        for n in ('glEnable', 'glDisable'): o.handlers[n] = lambda uc, n=n: self.log.append((n, hex(uc.reg_read(R[0])))) or 0
        for n in ('glPushMatrix', 'glPopMatrix'): o.handlers[n] = lambda uc, n=n: self.log.append((n,)) or 0
        for n in ('glTranslatef', 'glScalef'): o.handlers[n] = lambda uc, n=n: self.log.append((n,) + tuple(u2f(uc.reg_read(r)) for r in R[:3])) or 0
        def fast(name, extra):
            def f(a): self.quad(*(u2f(a(i)) for i in range(8)), *(a(i) & 255 for i in range(8, 12)), *[round(u2f(a(12 + k)), 3) for k in range(extra)]); return 0
            return f
        def scale3(a):   # corner, then two edge vectors and the frame's rectangle
            self.log.append(('quad3', hex(self.bound)) + tuple(round(u2f(a(i)), 3) for i in range(10)) + tuple(a(i) & 255 for i in range(10, 14)) + (round(u2f(a(14)), 3),)); return 0
        H = {'BHLib_GetRawResource': self.h_raw, 'BHLib_GetResourceUncompressedSize': self.h_size, 'BHLib_CreateTextureSpace': lambda a: self.alloc(0x40),
             '_ZN7AppData20putTextureIntoTSpaceEii': self.h_put, '_ZN7AppData16bindTextureSpaceEi': self.h_bind, '_ZN7AppData18flushRenderBuffersEv': lambda a: 0, '_ZN7AppData19flushRenderBuffers3Ev': lambda a: 0,
             'BHLib_RenderTexture': self.h_quad, 'BHLib_RenderTextureFast': fast('f', 0), 'BHLib_RenderTextureFastScale': fast('s', 1), 'BHLib_RenderTextureFastScale3': scale3,
             'BHLib_RenderFilledRect': self.h_fill, 'BHLib_RenderAlphaFilledRect': self.h_afill, 'BHLib_PrintString': self.h_text,
             '_ZN7AppData7playSFXEi': lambda a: self.sounds.append(('sfx', a(1))) or 0, '_ZN7AppData8playSongEi': lambda a: self.sounds.append(('song', s32(a(1)))) or 0,
             '_ZN7AppData8stopSongEv': lambda a: self.sounds.append(('stop',)) or 0}
        for n in ('15clearAllTSpacesEv', '9initAudioE27FMOD_IPHONE_SESSIONCATEGORY', '7loadSFXEPK9AudioItem', '12loadSFXGroupEi', '9unloadSFXEi', '14unloadSFXGroupEi', '10stopAllSFXEv', '13setSongVolumeEf', '12saveGameDataEb', '15saveOptionsDataEv', '19saveAchievementMaskEv', '20saveVMUExtraProgressEPvi', '15saveVMUProgressEPvi', '12loadGameDataEv', '15loadOptionsDataEv', '20loadVMUExtraProgressEv', '15loadVMUProgressEv'):
            H['_ZN7AppData' + n] = lambda a: 0
        for n, fn in H.items(): self.hook(n, fn)
        for n in self.syms:
            if n.startswith(('_ZN5Comms', 'FMOD_')) and n not in H and 'E' in n: self.hook(n, lambda a: 0)
        if cleared:   # a finished save: every stage cleared, everything open
            for n in self.syms:
                if n.startswith('_ZN3VMU') and re.search(r'Cleared|Available|Unlocked', n): self.hook(n, lambda a: 1)
                elif n.startswith('_ZN3VMU') and 'getPuzzleMaxStage' in n: self.hook(n, lambda a: 3)
        if trace: o.uc.hook_add(UC_HOOK_CODE, self.h_trace, begin=0x1000, end=0x130000)
        self.app = self.alloc(0xa000); o.write(self.sym('global_appdata'), struct.pack('<I', self.app)); o.write(self.app + self.DEVICE, struct.pack('<i', device))
        w, h = self.FRAMEBUFFER or ((480, 320) if device < 6 else (960, 640) if device < 10 else (1024, 768))
        for n, v in (('bhlib_screen_width', w), ('bhlib_screen_height', h)): o.write(self.sym(n), struct.pack('<i', v))
        self.call(self.SETTINGS, n=20000000)
        self.call('_ZN7AppDataC1Ei', self.app, device)
        o.write(self.app + self.PACKED, struct.pack('<I', self.alloc(0x100))); o.write(self.app + self.LANGUAGE, struct.pack('<i', language))
        self.call('_ZN7AppData13loadResourcesEv', self.app, n=50000000)
        if '_ZN7AppData12loadTileMapsEv' in self.syms: self.call('_ZN7AppData12loadTileMapsEv', self.app)
    def sym(self, n): return self.syms[n][0]
    def where(self, a):
        best = ('?', 0)
        for v, k in self.names:
            if v <= a: best = (k, a - v)
            else: break
        return '%s+%#x' % best
    def call(self, fn, *args, n=8000000):
        a = self.sym(fn) if isinstance(fn, str) else fn
        try: r = self.o.call(a, *args, max_insn=n)
        except UcError as e:
            raise RuntimeError('%s in %s from %s (%s)' % (e, self.where(self.uc.reg_read(UC_ARM_REG_PC)), self.where(self.uc.reg_read(UC_ARM_REG_LR) & ~1), fn)) from None
        if self.uc.reg_read(UC_ARM_REG_PC) & ~1 != STUB + 0x7ff0: raise RuntimeError('%s did not return; at %s' % (fn, self.where(self.uc.reg_read(UC_ARM_REG_PC))))
        return r
    def h_trace(self, uc, addr, size, user):
        n = self.byaddr.get(addr) if hasattr(self, 'byaddr') else self.__dict__.setdefault('byaddr', {v: k for v, k in self.names}).get(addr)
        if n: print('  >', n)
    def record(self, rid):
        if rid not in self.raw:
            n = self.shared; folder, k = (self.packs, rid) if rid < n else (self.packs + '_' + self.lang, rid - n)
            p = Path(self.build, folder, '%04d.bin' % k); self.raw[rid] = p.read_bytes() if p.exists() else b''
        return self.raw[rid]
    def touch(self, s, x, y, kind): self.call(self.method('handleInput'), s, x, y, kind, n=20000000)
    def watch_bubbles(self):   # log the arguments of Render::drawBubble (x, y, width, text, flags, frame, alpha, texture), then let it draw
        def h(uc, addr, size, user):
            sp = uc.reg_read(UC_ARM_REG_SP); self.log.append(('bubble',) + tuple(s32(uc.reg_read(r)) for r in R[:3]) + tuple(s32(self.o.u32(sp + 4 * i)) for i in range(4)))
        a = self.sym('_ZN6Render10drawBubbleEiiiPciiii'); self.uc.hook_add(UC_HOOK_CODE, h, begin=a, end=a)
        def wrap(uc, addr, size, user):   # BHLib_WrapText(font, text, line starts, most lines, width, scale)
            sp = uc.reg_read(UC_ARM_REG_SP); self.log.append(('wrap', 'width', self.o.u32(sp), 'scale', round(u2f(self.o.u32(sp + 4)), 3)))
        a = self.sym('BHLib_WrapText'); self.uc.hook_add(UC_HOOK_CODE, wrap, begin=a, end=a)
    def slot_tex(self, slot): return self.o.u32(self.app + 4 * slot + self.SLOTS)


class Pad(Retina):   # ChuChu Rocket! HD 1.0 on the iPad
    LIB, BUILD, DEVICE, PACKED, LANGUAGE, STATE, SLOTS, SETTINGS = 'CCR_ios_hd10', '*HD_v1_0*', 0x390, 0x660, 0x664, 0x668, 0x3cc, '_Z16CoreSettingsInitv'
    FRAMEBUFFER = (1024, 768)

    def __init__(self, language=0, trace=False, cleared=False, unknown=False):
        # EAGLView 0x8800 supplies -3 on a machine mismatch. 0x8926 selects
        # ccrphn for that signed value, independently of the renderbuffer size.
        super().__init__(language, -3 if unknown else 11, trace, cleared)


if __name__ == '__main__':
    sys.stdout.reconfigure(errors='backslashreplace')
    options = dict(language=5 if '-ja' in sys.argv else 0, trace='-t' in sys.argv, cleared='-clear' in sys.argv)
    if '-hd' in sys.argv or '-hd-unknown' in sys.argv:
        d = Pad(unknown='-hd-unknown' in sys.argv, **options)
    else:
        d = Retina(device=0 if '-iphone' in sys.argv else 10 if '-ipad' in sys.argv else 7, **options)
    s = d.screen(sys.argv[1]); d.init(s)
    print('state', hex(d.o.u32(d.app + d.STATE)), 'sounds', d.sounds, 'unhandled', d.o.unhandled)
    for it in d.items(s): print('item', [hex(v) if abs(v) > 5000 else v for v in it])
    script = next((x[3:] for x in sys.argv if x.startswith('do=')), None)
    if script is None: script = 'w%s r' % (sys.argv[2] if len(sys.argv) > 2 and sys.argv[2].isdigit() else 40)
    d.watch_bubbles()
    for step in script.split():
        k, v = step[0], step[1:]
        if k == 'w': [d.process(s) for _ in range(int(v))]
        elif k == 'r': print('---', step); [print(*l) for l in d.render(s)]; [print('item', [hex(v) if abs(v) > 5000 else v for v in it]) for it in d.items(s) if script.count('r') > 1]
        elif k == 'p': a, x = v.split('='); d.o.write(s + int(a, 0), struct.pack('<i', int(x, 0)))   # poke a field of the screen
        else: d.touch(s, *map(int, v.split(',')), 'tmu'.index(k)); print('after', step, 'state', hex(d.o.u32(d.app + d.STATE)), 'sounds', d.sounds); d.sounds.clear()
    print('state', hex(d.o.u32(d.app + d.STATE)), 'sounds', d.sounds, 'unhandled', d.o.unhandled)
