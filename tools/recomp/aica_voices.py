"""AICA voice bank fed by the ARM7 driver's channel-register writes (arm7_aica.AicaArm.voices).

Every voice is a tools/aica_pcm.SampleStream (validated against Flycast). A write with KYONEX (control bit 15) scans all 64 channels:
KYONB set -> key on (a new stream from the registers), clear -> key off. Register writes to a running voice update its stream.
Only direct output is mixed (no DSP returns); noise voices are skipped.
"""
import ctypes, os, struct, sys
import numpy as np
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
import aica_pcm


class VoiceBank:
    def __init__(self, ram):
        self.ram = ram
        self.regs = bytearray(0x2000)
        self.live = {}                    # channel -> SampleStream
        self.skipped = 0

    def words(self, ch): return list(struct.unpack_from('<18I', self.regs, ch * 128))

    def write(self, ch, off, size, value):
        if off < 0x48 and off + size > 0x48: return
        mask = (1 << (size * 8)) - 1
        self.regs[ch * 128 + off: ch * 128 + off + size] = (value & mask).to_bytes(size, 'little')
        ctrl = struct.unpack_from('<I', self.regs, ch * 128)[0]
        if off < 2 and ctrl & 0x8000 and (off == 1 or size == 2):
            struct.pack_into('<I', self.regs, ch * 128, ctrl & ~0x8000)
            self.kyonex()
        elif ch in self.live and 0x04 <= off < 0x48 and size in (1, 2) and off % size == 0:
            try: self.live[ch].write_register(off, size, value & mask)
            except ValueError: self.skipped += 1

    def kyonex(self):
        for ch in range(64):
            w = self.words(ch)
            on = bool(w[0] & 0x4000)
            s = self.live.get(ch)
            if on and (s is None or s.state['amplitude_state'] == 3):
                try:
                    c = aica_pcm.sampled_channel(w)
                    f = w[7] >> 10 & 31; d = 128 >> (f >> 2)
                    self.live[ch] = aica_pcm.SampleStream.from_registers(c, self.ram, lfo_counter=(d - 1) * 4 + d * (((~f) & 3) + 1), lfo_phase=0)
                except (ValueError, IndexError): self.skipped += 1; self.live.pop(ch, None)
            elif not on and s is not None and s.state['amplitude_state'] != 3:
                s.key_off()

    def render(self, count):
        out = np.zeros((count, 2), np.int32)
        for ch in list(self.live):
            s = self.live[ch]
            pcm = s.render_stereo(count, dsp_disabled_fallback=True)
            out += np.asarray(pcm, np.int32).reshape(count, 2)
            if s.state['amplitude_state'] == 3 and s.state['amplitude_value'] >> 16 >= 0x3ff:
                del self.live[ch]
        return np.clip(out, -32768, 32767).astype(np.int16)


class CVoiceBank:
    """VoiceBank on the C core (rc_aica_pcm.c in rc.dll): the same write/render surface. `L` is the rc.dll handle."""
    def __init__(self, L):
        self.L = L
        L.rc_vb_write.argtypes = [ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_uint32]
        L.rc_vb_render.argtypes = [ctypes.c_int, ctypes.c_void_p]; L.rc_vb_render.restype = ctypes.c_int
        L.rc_vb_skipped.restype = ctypes.c_int
        L.rc_vb_init()

    @property
    def skipped(self): return self.L.rc_vb_skipped()

    def write(self, ch, off, size, value): self.L.rc_vb_write(ch, off, size, value)

    def render(self, count):
        out = np.zeros((count, 2), np.int16)
        self.L.rc_vb_render(count, out.ctypes.data)
        return out
