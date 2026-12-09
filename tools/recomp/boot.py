"""Recomp S3 boot driver (docs/recomp.md): run the translated 1ST_READ.BIN from its entry point on the machine model.

usage: boot.py [--frames N] [--ticks N] [--dump DIR] [--seed-ram local/arr2/a00221.ram]
Loads the user's 1ST_READ.BIN at 0x8c010000, takes the BIOS-provided constants (vector table, system ID, IP.BIN header; 0x8c000000-0x8c0000ff
and 0x8c008000-0x8c008400) from a Flycast RAM dump for now (an S3 shortcut: they are values the real BIOS writes), serves the disc
from local/recomp/disc.iso (tools/recomp/mkdisc.py) and runs until N frames, N ticks, or an error. Prints where it stopped."""
import ctypes, os, struct, sys, time
HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, HERE)
from rcbackend import lib, Ctx, RAM_SIZE

FRAME_CB = ctypes.CFUNCTYPE(ctypes.c_int, ctypes.c_int)


def setup_lib():
    L = lib()
    L.rc_set_trace_only.argtypes = [ctypes.c_uint32]
    L.rc_set_trace_scope.argtypes = [ctypes.c_uint32]
    L.rc_boot.argtypes = [ctypes.c_uint32, ctypes.c_uint32]
    L.rc_disc_load.argtypes = [ctypes.c_char_p]
    L.rc_frame_no.restype = ctypes.c_uint64
    for f in ('rc_ta_end_count', 'rc_ta_unit_count', 'rc_irq_bad_pc', 'rc_hw_reg'): getattr(L, f).restype = ctypes.c_uint32
    L.rc_hw_reg.argtypes = [ctypes.c_uint32]; L.rc_ta_end_count.argtypes = [ctypes.c_int]
    L.rc_set_frame_cb.argtypes = [FRAME_CB]; L.rc_set_tick_limit.argtypes = [ctypes.c_uint64]
    L.rc_frame_len.restype = ctypes.c_size_t; L.rc_frame_data.restype = ctypes.c_void_p
    L.rc_frame_reg.restype = ctypes.c_uint32; L.rc_tick_pc_at.restype = ctypes.c_uint32
    return L


# The BIOS constants block at 0x8c000000-0xff, generated: these are the only words of it that the translated game and IP.BIN read (found by the
# runtime survey, `RC_BUILD_WATCH=1` build, from a boot to Mode Select; the rest of the block is BIOS exception code and a system ID nobody reads).
#   0xb0 0xb4 0xb8 0xbc 0xe0  BIOS vector words: the game loads the entry address and calls it (sysinfo 8c10ed84.., ROM font 8c0f21d8.., flash 8c143364..,
#                             GD-ROM 8c10ec18.., system 8c0f2914, IP.BIN 8c00d8b4); the values are the entry points rc_bios.c answers (rc_bios_call).
#   0x2c (byte)               IP.BIN 8c0094a0 copies it, shifted left 16, into the config word 0x8ced3d18; a retail BIOS leaves 0x16.
#   0x48 (word)               IP.BIN 8c00d88c compares it with 6, 7 and 9 (other boot modes); a retail BIOS leaves 1 for a normal disc boot.
#   0x74 (byte)               IP.BIN 8c009866 maps the ASCII digits '0'-'3' to 0-3 (the last digit of the version string at 0x70, "00110"); '0'.
BIOS_WORDS = {0xb0: 0x8c003c00, 0xb4: 0x8c003b80, 0xb8: 0x8c003d00, 0xbc: 0x8c001000, 0xe0: 0x8c000800, 0x48: 1}
BIOS_BYTES = {0x2c: 0x16, 0x70: 0x30, 0x71: 0x30, 0x72: 0x31, 0x73: 0x31, 0x74: 0x30}


def bios_block():
    b = bytearray(0x100)
    for o, v in BIOS_WORDS.items(): b[o:o + 4] = struct.pack('<I', v)
    for o, v in BIOS_BYTES.items(): b[o] = v
    return bytes(b)


def load_ram(L, seed_ram, preload_bin=False):
    """RAM as the BIOS leaves it for IP.BIN: the disc's IP.BIN at 0x8c008000 and the BIOS constant block (vector table, system ID) at 0x8c000000.
    1ST_READ.BIN is loaded by IP.BIN itself through the GD-ROM HLE unless preload_bin is set."""
    ram = (ctypes.c_uint8 * RAM_SIZE).from_address(L.rc_ram_ptr())
    mv = memoryview(ram).cast('B'); mv[:] = bytes(RAM_SIZE)
    ip = open(os.path.join(ROOT, 'local/recomp/IP.BIN'), 'rb').read()
    mv[0x8000:0x8000 + len(ip)] = ip
    if preload_bin:
        binp = open(os.path.join(ROOT, 'local/cache/assets/dreamcast/files/1ST_READ.BIN'), 'rb').read()
        mv[0x10000:0x10000 + len(binp)] = binp
    if seed_ram:                                          # a Flycast RAM dump, only for A/B checks against the generated block
        d = open(os.path.join(ROOT, seed_ram), 'rb').read()
        mv[0:0x100] = d[0:0x100]
    else:
        mv[0:0x100] = bios_block()
    return mv


def run(frames=5, ticks=None, seed_ram=None, on_frame=None, quiet=False, entry=0x8c008300, preload_bin=True, trace=1, trace_only=0, trace_scope=0, setup=None):
    L = setup_lib()
    if seed_ram is None: seed_ram = os.environ.get('RC_SEED_RAM')
    bios = os.environ.get('RC_BIOS')                      # optional: the user's own dc_boot.bin supplies the ROM font (never committed)
    if bios and os.path.exists(bios):
        data = open(bios, 'rb').read(); L.rc_set_bios(data, len(data))
    elif not os.environ.get('RC_NO_ROMFONT'):             # no BIOS: a substitute ROM font in the ROM layout, from the port's bundled fonts (rom_font.py)
        import rom_font
        data = bytes(0x100000) + rom_font.cached(os.path.join(ROOT, 'local/recomp/rom_font.bin')); L.rc_set_bios(data, len(data))
    try: L.rc_install_crash_filter()
    except Exception as _e: print("no crash filter:", _e)
    if setup: setup(L)
    mv = load_ram(L, seed_ram, preload_bin)
    n = L.rc_disc_load(os.path.join(ROOT, 'local/recomp/disc.iso').encode())
    if n < 0: raise SystemExit('no local/recomp/disc.iso: run tools/recomp/mkdisc.py')
    fl = os.path.join(ROOT, 'local/recomp/flash.bin')
    if os.path.exists(fl): L.rc_flash_load(fl.encode())
    state = {'t0': time.time()}

    def cb(f):
        stop = on_frame(L, mv, f) if on_frame else None                 # a true return value stops the run (the host window was closed)
        if not quiet: print('frame %d  ta units %d  list ends %s  %.1fs' % (f, L.rc_ta_unit_count(), [L.rc_ta_end_count(i) for i in range(5)], time.time() - state['t0']), flush=True)
        return 1 if (f >= frames or stop) else 0
    fcb = FRAME_CB(cb); L.rc_set_frame_cb(fcb)
    if ticks: L.rc_set_tick_limit(ticks)
    L.rc_set_trace(trace); L.rc_set_trace_only(trace_only); L.rc_set_trace_scope(trace_scope)
    rc = L.rc_boot(entry, 0x8d000000)
    ctx = L.rc_ctx().contents
    res = {'rc': rc, 'what': L.rc_err_what().decode(), 'pc': L.rc_err_pc(), 'value': L.rc_err_value(), 'frames': L.rc_frame_no(), 'ticks': L.rc_tick_count(),
           'irq_unbalanced': L.rc_irq_bad(), 'last': [L.rc_tick_pc_at(i) for i in range(64)][-16:], 'ctx': ctx, 'mv': mv, 'L': L}
    return res


if __name__ == '__main__':
    a = sys.argv[1:]
    get = lambda k, d: a[a.index(k) + 1] if k in a else d
    r = run(int(get('--frames', '5')), int(get('--ticks', '0')) or None, get('--seed-ram', '') or None, entry=int(get('--entry', '0x8c008300'), 16), preload_bin='--no-preload' not in a, trace=int(get('--trace-depth', '1')), trace_only=int(get('--trace-only', '0'), 16), trace_scope=int(get('--trace-scope', '0'), 16))
    print('stopped: %s at pc=%#x value=%#x after %d frames, %d ticks; unbalanced irqs %d' % (r['what'], r['pc'], r['value'], r['frames'], r['ticks'], r['irq_unbalanced']))
    print('last labels:', ' '.join('%08x' % x for x in r['last']))
    out = (ctypes.c_uint32 * 6)(); i = 0; L = r["L"]
    while L.rc_trace_get(i, out): print(('  ret  %08x pr=%08x depth=%d r0=%08x' % (out[0] & ~1, out[1], out[2], out[3])) if out[0] & 1 else ('  call %08x pr=%08x depth=%d r4=%08x r5=%08x r6=%08x' % tuple(out))); i += 1
    if '--survey' in a:
        sv = []; o = (ctypes.c_uint32 * 3)(); i = 0
        while r['L'].rc_seen_get(i, o): sv.append((o[0], o[1], o[2])); i += 1
        print('hardware addresses touched (addr, count, 1=read 2=write):')
        for ad, n, f in sorted(sv): print('  %08x %8d %s' % (ad, n, {1: 'R', 2: 'W', 3: 'RW'}[f]))
    c = r['ctx']; print('r0-r15:', ' '.join('%08x' % c.r[i] for i in range(16)), 'pr %08x sr %08x' % (c.pr, c.sr))
