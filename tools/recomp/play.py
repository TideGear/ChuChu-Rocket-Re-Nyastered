#!/usr/bin/env python3
"""Host loop for the recomp: runs the translated game, draws each new TA frame on the GPU (rc_gpu.dll), shows it in a window, reads the keyboard / first
game controller and paces to 60 Hz.

usage: play.py [--window] [--wav out.wav] [--sfx] [--vmu FILE] [--frames N] [--press START@720-730,...] [--fast] [--pace] [--report N] [--nodraw] [--bios dc_boot.bin] [--shot out.png] [--rumble-log FILE]
  default (no --window): headless; the window is created hidden, nothing is shown and no input is read, so tests never take the screen; scripted --press only.
  --window: visible window, 60 Hz pacing (unless --fast); keys: arrows D-pad (cursor steps), W/A/S/D = Y/X/A/B (arrow up/left/down/right), Z = A, X = B,
  Enter or P = Start, Q = L trigger (Cancel), E or Space = R trigger (Puzzle: starts the mice; Start pauses), Esc quits. Mouse: move = left stick steers the
  game's cursor onto the pointer, left click = A, right click = B, middle = Start (rc_gpu.c, `rc_gpu_poll`). A controller is read only with --window.
  --events "key:S@2010-2014,mouse:300,200@2000-2200,click:L@2100-2104": headless input pushed as SDL events (the path a window takes): key:<letter or name>,
    mouse:x,y (640x480 frame pixels) every frame of the range, click:L|R|M.
  --wav out.wav: record the audio (CD audio tracks the game plays, sound.py) as a 44.1 kHz stereo WAV; works headless, opens no audio device. RC_CUE_DIR = the disc's cue folder.
  --rumble-log FILE: each Jump Pack command (rc_vib_get) with the strength the host plays for it (headless too; the mapping test).
  --pace: the 60 Hz pacing without a window (tests).   --vmu: memory card image (128 KB, formatted on first use); default local/recomp/vmu.bin.   --bios: optional BIOS for the original ROM font.
Needs the local build: `rcbackend.py build` and `rcbackend.py gpu`, plus the disc image and flash from mkdisc.py / mkflash.py (docs/recomp.md)."""
import ctypes, os, struct, sys, time
import numpy as np
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, HERE)
def jp_strength(w1):
    """Jump Pack strength from the command's payload word (encoder FUN_8c10f6e6): level in bits 12-14, strength level*65535//7 (Flycast's values: level 4 = 37448, level 2 = 18724)."""
    return min(7, ((w1 >> 8) & 7) + ((w1 >> 12) & 7)) * 65535 // 7


def jp_duration(word, auto_ms):
    """Flycast maple_sega_purupuru: continuous commands use the pack auto-stop timer."""
    freq = (word >> 16) & 255
    step = (word >> 24) & 255 if word & 0x8800 else 0
    if not freq or (word & 1 and not step):
        return auto_ms
    cycles = step * max((word >> 8) & 7, (word >> 12) & 7) if step else 1
    return min(auto_ms, 1000 * cycles // freq)

BTN = {'C': 0x1, 'B': 0x2, 'A': 0x4, 'START': 0x8, 'UP': 0x10, 'DOWN': 0x20, 'LEFT': 0x40, 'RIGHT': 0x80, 'Y': 0x200, 'X': 0x400, 'L': 0x10000, 'R': 0x20000}   # L / R are the analog triggers, as in shots.py

def main(a):
    get = lambda k, d: a[a.index(k) + 1] if k in a else d
    window = '--window' in a; fast = '--fast' in a
    if '--vmu' in a: os.environ['RC_VMU'] = get('--vmu', '')
    if '--bios' in a: os.environ['RC_BIOS'] = get('--bios', '')
    import boot, gpu_render
    G = gpu_render.load(visible=1 if window else 0)
    G.rc_gpu_render.argtypes = [ctypes.c_void_p, ctypes.c_size_t, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_int, ctypes.c_void_p]
    G.rc_gpu_poll.argtypes = [ctypes.c_void_p]; G.rc_gpu_poll.restype = ctypes.c_int
    SC = {'UP': 82, 'DOWN': 81, 'LEFT': 80, 'RIGHT': 79, 'RETURN': 40, 'ENTER': 40, 'SPACE': 44, 'ESCAPE': 41}
    evs = []                                                                                       # headless SDL events: (kind, arg, lo, hi)
    for it in [x for x in get('--events', '').split(';') if x]:
        what, r = it.split('@'); lo, hi = (r.split('-') + [r])[:2]; k, arg = what.split(':', 1)
        evs.append((k, arg, int(lo), int(hi)))
    G.rc_gpu_use_controller(1 if window else 0); G.rc_gpu_rumble.argtypes = [ctypes.c_int, ctypes.c_int]
    vlog = open(get('--rumble-log', ''), 'w') if '--rumble-log' in a else None
    G.rc_gpu_set_cursor.argtypes = [ctypes.c_float, ctypes.c_float]; G.rc_gpu_push_key.argtypes = [ctypes.c_int, ctypes.c_int]; G.rc_gpu_push_mouse.argtypes = [ctypes.c_int] * 4
    mouse = [0, 0]; sfx = {}; SFX_START = 300
    import sound
    sink = None
    if window and G.rc_audio_open():                                                                 # audio plays only with --window (headless never opens a device)
        G.rc_audio_queue.argtypes = [ctypes.c_void_p, ctypes.c_int]
        sink = lambda pcm: G.rc_audio_queue(pcm.ctypes.data, pcm.nbytes)
    mixer = sound.Mixer(os.environ.get('RC_CUE_DIR', os.path.join(os.path.dirname(os.path.dirname(HERE)), 'local/direct-bios-cue-input')), get('--wav', '') or None, sink) if ('--wav' in a or '--sfx' in a or sink) else None
    presses = []
    for s in get('--press', '').split(','):
        if s: k, r = s.split('@'); lo, hi = (r.split('-') + [r])[:2]; presses.append((BTN[k.upper()], int(lo), int(hi)))
    every = int(get('--report', '300')); nodraw = '--nodraw' in a                                  # fps line interval; --nodraw times the game without the GPU
    shot = get('--shot', ''); frames = int(get('--frames', '0')) or (1 << 40)
    st = {'last': -1, 'draw': 0, 't0': time.perf_counter(), 'next': time.perf_counter(), 'n0': 0, 'tt': time.perf_counter(), 'vib': 0, 'auto_ms': 5000}
    pad = (ctypes.c_uint32 * 5)(); out = np.zeros((480, 640, 3), np.uint8)

    def on_frame(L, mv, f):
        quit_ = 0
        cx, cy = struct.unpack('<ff', ctypes.string_at(L.rc_ram_ptr() + 0x186cfc, 4) + ctypes.string_at(L.rc_ram_ptr() + 0x186d04, 4))   # the game's cursor, world units (0x8c186cf0 +12, +20)
        G.rc_gpu_set_cursor(cx, cy)
        for k, arg, lo, hi in evs:                                                                     # scripted input goes through SDL's queue like a window's
            if k == 'key':
                sc = SC.get(arg.upper()) or (4 + ord(arg.upper()) - 65)
                if f == lo: G.rc_gpu_push_key(sc, 1)
                if f == hi + 1: G.rc_gpu_push_key(sc, 0)
            elif k == 'mouse':
                if lo <= f <= hi: mouse[:] = [int(v) for v in arg.split(',')]; G.rc_gpu_push_mouse(0, mouse[0], mouse[1], 0)
            elif k == 'click':
                b = {'L': 1, 'M': 2, 'R': 3}[arg.upper()]
                if f == lo: G.rc_gpu_push_mouse(1, mouse[0], mouse[1], b)
                if f == hi + 1: G.rc_gpu_push_mouse(2, mouse[0], mouse[1], b)
        held = 0
        if not window:
            for b, lo, hi in presses:
                if lo <= f <= hi: held |= b
        if window or evs:                                                                              # the SDL path: keyboard, mouse emulation, controller (window only)
            quit_ = G.rc_gpu_poll(ctypes.addressof(pad)); L.rc_set_pad(0, pad[0] & ~held & 0xffff, pad[1], pad[2], pad[3], pad[4])
        else: L.rc_set_pad(0, 0xffff & ~held, 255 if held & 0x10000 else 0, 255 if held & 0x20000 else 0, 128, 128)
        for i in range(st['vib'], L.rc_vib_count()):
            ev = (ctypes.c_uint32 * 4)(); L.rc_vib_get(i, ev)
            word2 = L.rc_vib_word2(i)
            duration = 0
            if ev[1] == 12:  # BlockWrite sets the timeout for future commands, without stopping the motors.
                st['auto_ms'] = 250 * (1 + ((word2 >> 16) & 255))
            elif ev[1] == 14:
                duration = jp_duration(ev[3], st['auto_ms'])
                if window:
                    G.rc_gpu_rumble(jp_strength(ev[3]), duration)
            if vlog:
                vlog.write('frame %d cmd %d %08x %08x strength %d word2 %08x auto_ms %d duration_ms %d\n' %
                           (ev[0], ev[1], ev[2], ev[3], jp_strength(ev[3]) if ev[1] == 14 else 0,
                            word2, st['auto_ms'], duration))
        st['vib'] = L.rc_vib_count()
        if os.environ.get('RC_RAM_DUMP') and f == int(os.environ['RC_RAM_DUMP'].split(':')[0]):   # RC_RAM_DUMP=frame:path writes main RAM (0x8c000000 +0) at that frame
            open(os.environ['RC_RAM_DUMP'].split(':', 1)[1], 'wb').write(ctypes.string_at(L.rc_ram_ptr(), 0x1000000))
        extra = None
        if '--sfx' in a and f >= SFX_START:
            if 'arm' not in sfx:                                                                       # the original ARM7 driver runs on the recomp's sound RAM
                import arm7_aica, aica_voices
                ram = (ctypes.c_ubyte * 0x200000).from_address(L.rc_aram_ptr())
                sfx_py = bool(os.environ.get('RC_SFX_PY'))                                             # C arm and voices by default; RC_SFX_PY=1 is the Python reference
                arm = arm7_aica.AicaArm(ram, ctypes.string_at(L.rc_aica_regs_ptr(), 0x8000)) if sfx_py else arm7_aica.CAicaArm(L)
                arm.start()
                sfx.update(arm=arm, bank=aica_voices.VoiceBank(ram) if sfx_py else aica_voices.CVoiceBank(L), seen=0)
            arm, bank = sfx['arm'], sfx['bank']; t0 = arm.clock; arm.advance(735)
            ev = arm.voices[sfx['seen']:]; sfx['seen'] = len(arm.voices); pos = 0; parts = []
            for clk, ch, off, size, val in ev:
                n = min(735, max(pos, clk - t0)) - pos
                if n > 0: parts.append(bank.render(n)); pos += n
                bank.write(ch, off, size, val)
            if pos < 735: parts.append(bank.render(735 - pos))
            extra = np.concatenate(parts); sfx.setdefault('all', []).append(extra)
        if mixer: mixer.frame(L, extra=extra)
        c = L.rc_frame_count()
        if c and c != st['last'] and not nodraw:
            st['last'] = c; i = (c - 1) & 3
            pal = np.array([L.rc_pvr_word(0x5f9000 + 4 * k) for k in range(1024)], dtype='<u4')
            last = (shot and f >= frames)
            G.rc_gpu_render(L.rc_frame_data(i), L.rc_frame_len(i), L.rc_vram_ptr(), pal.ctypes.data, L.rc_pvr_word(0x5f8108) & 3, out.ctypes.data if last else None)
            if window: G.rc_gpu_present()
            st['draw'] += 1
            if last:
                from PIL import Image; Image.fromarray(out).save(shot)
        if (window or '--pace' in a) and not fast:                                                  # 60 Hz pacing on the vblank
            st['next'] += 1 / 60; d = st['next'] - time.perf_counter()
            if d > 0.002: time.sleep(d - 0.001)
            while time.perf_counter() < st['next']: pass
            if d < -0.25: st['next'] = time.perf_counter()
        if f % every == 0:
            n = time.perf_counter(); print('frame %d: %.1f fps, %d drawn' % (f, every / (n - st['tt']) if f else 0, st['draw'] - st['n0']), flush=True); st['tt'] = n; st['n0'] = st['draw']
        return quit_

    def setup(L):
        L.rc_vib_word2.argtypes = [ctypes.c_int]
        L.rc_vib_word2.restype = ctypes.c_uint32
        L.rc_ram_ptr.restype = ctypes.c_void_p; L.rc_aram_ptr.restype = ctypes.c_void_p; L.rc_aica_regs_ptr.restype = ctypes.c_void_p; L.rc_cdda_get.argtypes = [ctypes.c_int, ctypes.c_void_p]; L.rc_vram_ptr.restype = ctypes.c_void_p; L.rc_frame_data.restype = ctypes.c_void_p; L.rc_frame_count.restype = ctypes.c_int; L.rc_frame_len.restype = ctypes.c_size_t
        L.rc_vib_count.restype = ctypes.c_int; L.rc_vib_get.argtypes = [ctypes.c_int, ctypes.c_void_p]
        L.rc_pvr_word.restype = ctypes.c_uint32; L.rc_pvr_word.argtypes = [ctypes.c_uint32]; L.rc_set_pad.argtypes = [ctypes.c_int] + [ctypes.c_uint32] * 5
    r = boot.run(frames, quiet=True, trace=0, on_frame=on_frame, setup=setup)
    if mixer: mixer.close()
    if vlog: vlog.close()
    if sfx.get('arm') and os.environ.get('RC_SFX_BUS'):                                              # the driver's channel-register writes: sample,channel,offset,size,value
        with open(os.environ['RC_SFX_BUS'], 'w') as bus: bus.writelines('%d,%d,%d,%d,%d' % v + chr(10) for v in sfx['arm'].voices)
    if sfx.get('all') and os.environ.get('RC_SFX_WAV'):                                              # the sound effects alone, for comparing with Flycast
        import wave; w = wave.open(os.environ['RC_SFX_WAV'], 'wb'); w.setnchannels(2); w.setsampwidth(2); w.setframerate(44100); w.writeframes(np.concatenate(sfx['all']).astype('<i2').tobytes()); w.close()
    print('stopped:', r['what'], 'frames', r['frames'])

if __name__ == '__main__':
    main(sys.argv[1:])
