"""S2 differential-test backend (docs/recomp.md): the same API as tools/oracle/sh4.py's SH4, running the translated C.

SH4_BACKEND=recomp makes `from sh4 import SH4` return RcSH4, so the existing oracles (dc_cursor_probe, dc_cpu_lcg,
dc_roulette, ...) compare the translation with their recorded expectations. Build first:
  python tools/recomp/translate.py [--only 0x8c0145a0,...]   (writes local/recomp/gen, local only)
  python tools/recomp/rcbackend.py build                      (compiles local/recomp/build/rc.dll with zig cc)
  python tools/recomp/rcbackend.py gpu                        (compiles local/recomp/build/rc_gpu.dll, the GPU TA renderer)"""
import ctypes, glob, os, struct, subprocess, sys
HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
GEN = os.path.join(ROOT, 'local/recomp/gen')
OUT = os.path.join(ROOT, 'local/recomp/build')
DLL = os.path.join(OUT, 'rc.dll')
ZIG = os.path.join(ROOT, 'local/tools/windows/zig-0.14.1/zig-x86_64-windows-0.14.1/zig.exe')
RAM_BASE = 0x0C000000; RAM_SIZE = 0x01000000
# Exact IEEE single/double arithmetic like sh4.py: no contraction into fused multiply-add, no fast-math.
CFLAGS = ['-O2', '-ffp-contract=off', '-fno-fast-math', '-fno-strict-aliasing', '-fwrapv', '-w']


def build():
    os.makedirs(OUT, exist_ok=True)
    srcs = sorted(glob.glob(os.path.join(GEN, 'rc_*.c'))) + sorted(glob.glob(os.path.join(HERE, 'runtime/*.c')))
    zig = ZIG if os.path.exists(ZIG) else glob.glob(os.path.join(ROOT, 'local/tools/windows/zig*/*/zig.exe'))[0]
    env = dict(os.environ, ZIG_GLOBAL_CACHE_DIR=os.path.join(ROOT, 'local/tools/windows/zig-cache'))
    cmd = [zig, 'cc', '-shared', '-o', DLL, '-I', os.path.join(HERE, 'runtime'), '-I', GEN] + CFLAGS + srcs
    subprocess.run(cmd, check=True, env=env)
    print('built', os.path.relpath(DLL, ROOT), 'from', len(srcs), 'sources')


class Ctx(ctypes.Structure):
    _fields_ = [('r', ctypes.c_uint32 * 16)] + [(k, ctypes.c_uint32) for k in ('pr', 'gbr', 'vbr', 'mach', 'macl', 'fpul', 'fpscr', 'sr')] + \
               [('fr', ctypes.c_uint32 * 16), ('xf', ctypes.c_uint32 * 16)] + [(k, ctypes.c_uint32) for k in ('ssr', 'spc', 'sgr', 'dbr')] + \
               [('rbank', ctypes.c_uint32 * 8)]


HOOK_CB = ctypes.CFUNCTYPE(None, ctypes.c_uint32)
_lib = None


def lib():
    global _lib
    if _lib is None:
        if not os.path.exists(DLL): raise RuntimeError('no %s: run translate.py, then rcbackend.py build' % DLL)
        _lib = ctypes.CDLL(DLL)
        _lib.rc_ctx.restype = ctypes.POINTER(Ctx)
        _lib.rc_ram_ptr.restype = ctypes.c_void_p
        _lib.rc_err_what.restype = ctypes.c_char_p
        for f in ('rc_err_pc', 'rc_err_value'): getattr(_lib, f).restype = ctypes.c_uint32
        _lib.rc_calls.restype = ctypes.c_uint64; _lib.rc_tick_count.restype = ctypes.c_uint64
        _lib.rc_set_tick_limit.argtypes = [ctypes.c_uint64]
        _lib.rc_call.argtypes = [ctypes.c_uint32]; _lib.rc_add_hook.argtypes = [ctypes.c_uint32]
    return _lib


class _Hooks(dict):
    """sh4.py-style hook table keyed by physical address; registering also tells the C dispatcher."""
    def __init__(self, owner): super().__init__(); self.owner = owner
    def __setitem__(self, a, fn): super().__setitem__(a & 0x1fffffff, fn); lib().rc_add_hook(a & 0x1fffffff)


class RcSH4:
    """One translated machine per process (the C runtime holds a single context and RAM)."""
    def __init__(self):
        L = lib(); self._L = L
        self.ctx = L.rc_ctx().contents
        ctypes.memset(ctypes.addressof(self.ctx), 0, ctypes.sizeof(Ctx))
        self.ctx.sr = 0x700000F0
        buf = (ctypes.c_uint8 * RAM_SIZE).from_address(L.rc_ram_ptr())
        self.ram = memoryview(buf).cast('B'); self.ram[:] = bytes(RAM_SIZE)
        L.rc_clear_hooks(); self.hooks = _Hooks(self); self.icount = 0; self.trace = None
        self._cb = HOOK_CB(lambda a: self.hooks[a & 0x1fffffff](self)); L.rc_set_hook_cb(self._cb)

    r = property(lambda s: s.ctx.r); fr = property(lambda s: s.ctx.fr); xf = property(lambda s: s.ctx.xf)
    def _reg(name): return property(lambda s: getattr(s.ctx, name), lambda s, v: setattr(s.ctx, name, v & 0xffffffff))
    pr = _reg('pr'); gbr = _reg('gbr'); vbr = _reg('vbr'); mach = _reg('mach'); macl = _reg('macl'); fpul = _reg('fpul')
    fpscr = _reg('fpscr'); sr = _reg('sr')
    T = property(lambda s: s.ctx.sr & 1)

    def _off(self, a):
        a &= 0x1fffffff
        if RAM_BASE <= a < RAM_BASE + RAM_SIZE: return a - RAM_BASE
        raise MemoryError('access %#x' % a)
    def load(self, addr, data): o = self._off(addr); self.ram[o:o + len(data)] = bytes(data)
    def rd8(self, a): return self.ram[self._off(a)]
    def rd16(self, a): return struct.unpack_from('<H', self.ram, self._off(a))[0]
    def rd32(self, a): return struct.unpack_from('<I', self.ram, self._off(a))[0]
    def wr8(self, a, v): self.ram[self._off(a)] = v & 255
    def wr16(self, a, v): struct.pack_into('<H', self.ram, self._off(a), v & 0xffff)
    def wr32(self, a, v): struct.pack_into('<I', self.ram, self._off(a), v & 0xffffffff)

    def call(self, addr, *args, max_insn=None):
        self._L.rc_set_tick_limit(max_insn if max_insn else (1 << 63))   # ticks count branch-target labels, not instructions
        for i, v in enumerate(args[:4]): self.ctx.r[4 + i] = v & 0xffffffff
        if self._L.rc_call(addr & 0xffffffff):
            raise RuntimeError('recomp: %s at pc=%#x (value %#x)' % (self._L.rc_err_what().decode(), self._L.rc_err_pc(), self._L.rc_err_value()))
        return self.ctx.r[0]


def build_gpu():
    """local/recomp/build/rc_gpu.dll: the GPU TA renderer (tools/recomp/gpu/rc_gpu.c) with the zig-built static SDL2 from build/game-zig (cmake, `RN_BUILD_VIEWER`)."""
    sdl = os.path.join(ROOT, 'build/game-zig/_deps/sdl2-build'); src = os.path.join(ROOT, 'build/game-zig/_deps/sdl2-src/include')
    zig = ZIG if os.path.exists(ZIG) else glob.glob(os.path.join(ROOT, 'local/tools/windows/zig*/*/zig.exe'))[0]
    env = dict(os.environ, ZIG_GLOBAL_CACHE_DIR=os.path.join(ROOT, 'local/tools/windows/zig-cache'))
    libs = ['-lopengl32', '-lgdi32', '-luser32', '-lwinmm', '-limm32', '-lole32', '-loleaut32', '-lversion', '-lsetupapi', '-lshell32', '-ladvapi32', '-lcfgmgr32']
    out = os.path.join(OUT, 'rc_gpu.dll'); os.makedirs(OUT, exist_ok=True)
    subprocess.run([zig, 'cc', '-shared', '-O2', '-w', '-o', out, os.path.join(HERE, 'gpu/rc_gpu.c'), '-I', os.path.join(sdl, 'include/SDL2'), '-I', src, os.path.join(sdl, 'libSDL2.a')] + libs, check=True, env=env)
    print('built', os.path.relpath(out, ROOT))


if __name__ == '__main__':
    if sys.argv[1:2] == ['build']: build()
    elif sys.argv[1:2] == ['gpu']: build_gpu()
    else: print(__doc__)
