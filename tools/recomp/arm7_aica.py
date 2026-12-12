#!/usr/bin/env python3
"""The sound chip's ARM7 side for the recomp (goal 3, S5): MANATEE.DRV runs on `tools/arm7_interp.py` over the recomp's sound RAM.

The game uploads the driver by G2 DMA and releases the ARM reset; here `AicaArm.start()` runs the driver's own startup (0x100 -> main loop 0x194, 75,917
steps) on that RAM and `run(samples)` advances the chip by 44.1 kHz samples: Timer A (TIMA 0x2890, prescaler bits 8-10) raises its pending bit (SCIPD bit 6),
the level registers (SCILV0-2) pick the interrupt number that the FIQ handler reads from 0x2d00 (`and r10, r10, #7` at 0x25c), and the FIQ is taken
when the driver has unmasked it. The main loop spins between interrupts: a pass through 0x194 that stored nothing is idle and the run skips to the next timer
event. Voice register writes (0x0000-0x1fff) are recorded for the voice renderer (`voices`).

Register semantics follow the public AICA documentation and what the driver itself reads (0x2d00 interrupt level, 0x2810/0x2814 voice monitor, 0x2890 TIMA,
0x289c SCIEB, 0x28a4 SCIRE, 0x28a8-0x28b0 SCILV, 0x2d00/0x2d04 SH-4 interface)."""
import ctypes, os, struct, sys
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, os.path.dirname(HERE))
import arm7_interp
from arm7_interp import Arm7, ArmError, RAM_SIZE, REG_BASE

LOOP = 0x194
SCIEB, SCIPD, SCIRE, SCILV0, SCILV1, SCILV2, TIMA = 0x289c, 0x28a0, 0x28a4, 0x28a8, 0x28ac, 0x28b0, 0x2890


class AicaArm(Arm7):
    def __init__(self, ram, regs):
        super().__init__(bytearray(RAM_SIZE), None)
        self.ram = ram                                           # the recomp's own sound RAM (a ctypes byte array shared with the SH-4 side)
        self.regs_mem = bytearray(regs)
        self.pc = 0
        self.stores = 0
        self.pend = 0                                            # SCIPD
        self.tim_cnt = 0; self.tim_sub = 0
        self.level = 0
        self.voices = []                                         # (sample clock, channel, offset, size, value) voice register writes
        self.clock = 0                                           # samples run so far
        self.fiq_count = 0

    # ---- bus --------------------------------------------------------------------------------------------------------
    def _reg16(self, off): return struct.unpack_from('<H', self.regs_mem, off)[0]

    def write(self, address, size, value):
        a = address & 0xffffffff
        if size == 4 and a < RAM_SIZE: self.stores += 1
        elif a < RAM_SIZE: self.stores += 1
        if REG_BASE <= (a & ~3) < REG_BASE + 0x8000:
            off = (a - REG_BASE) & ~(size - 1) if size < 4 else (a - REG_BASE) & ~3
            if off < 0x2000: self.voices.append((self.clock, off // 128, off % 128, min(size, 2), value & (0xffff if size >= 2 else 0xff)))
            elif off == SCIRE:
                self.pend &= ~(value & 0xffff) & 0xffff
            elif off in (TIMA, TIMA + 1) and size <= 4:
                super().write(address, size, value)
                w = self._reg16(TIMA); self.tim_cnt = w & 0xff; self.tim_sub = 0
                return
        super().write(address, size, value)

    def read(self, address, size):
        a = address & 0xffffffff
        if REG_BASE <= (a & ~3) < REG_BASE + 0x8000 and (a - REG_BASE) & ~3 == 0x2d00:
            return self.level
        if REG_BASE <= (a & ~3) < REG_BASE + 0x8000 and (a - REG_BASE) & ~3 == SCIPD:
            return self.pend
        if REG_BASE <= (a & ~3) < REG_BASE + 0x8000 and (a - REG_BASE) & ~3 == TIMA:
            return self.tim_cnt | (self._reg16(TIMA) & 0xff00)
        return super().read(address, size)

    # ---- chip time --------------------------------------------------------------------------------------------------
    def _timer_event_in(self):
        """Samples until Timer A next overflows (0 if it is stopped)."""
        w = self._reg16(TIMA); step = 1 << (w >> 8 & 7)
        return (256 - self.tim_cnt) * step - self.tim_sub

    def _advance(self, n):
        w = self._reg16(TIMA); step = 1 << (w >> 8 & 7); reload = w & 0xff
        self.clock += n
        total = self.tim_sub + n; ticks, self.tim_sub = divmod(total, step)
        while ticks:
            room = 256 - self.tim_cnt
            if ticks >= room:
                ticks -= room; self.tim_cnt = reload; self.pend |= 1 << 6
            else:
                self.tim_cnt += ticks; ticks = 0

    def _fiq_level(self):
        eb = self._reg16(SCIEB); p = self.pend & eb
        if not p: return 0
        return (1 if self._reg16(SCILV0) & p else 0) | (2 if self._reg16(SCILV1) & p else 0) | (4 if self._reg16(SCILV2) & p else 0)

    # ---- running ----------------------------------------------------------------------------------------------------
    def start(self):
        """The driver's own startup, from reset to the main loop."""
        table = bytes(self.ram[0x14000:0x14300])                  # the game writes the bank table (pointer, length pairs) right after the driver upload; the driver's init clears it
        pc = self.run(0, {LOOP}, limit=2_000_000)
        self.ram[0x14000:0x14300] = table
        self.pc = pc
        return self.steps

    def run(self, pc, stop=(), limit=50_000_000):
        return super().run(pc, stop, limit)

    def advance(self, samples, max_steps=2_000_000):
        """Run the chip for `samples` samples of 44.1 kHz time (idle main-loop passes are skipped, interrupts are taken between instructions)."""
        end = self.clock + samples; pc = self.pc; per_sample = 400      # ARM7 instructions per sample while busy (45 MHz / 44.1 kHz, about 2.5 cycles each)
        last_stores = -1; budget = 0
        while self.clock < end:
            if pc == LOOP:
                if self.stores == last_stores and not self.pend & self._reg16(SCIEB):
                    nxt = min(self._timer_event_in(), end - self.clock)
                    self._advance(max(1, nxt)); last_stores = self.stores; pc = self.pc if False else pc
                    lvl = self._fiq_level()
                    if lvl and not self.cpsr_low & 0x40:
                        self.level = lvl; self.fiq_count += 1
                        pc = self.enter_exception(0x11, 0x1c, pc, 4)
                    continue
                last_stores = self.stores
            before = self.steps
            pc = self.step(pc)
            budget += 1
            if budget >= per_sample:
                self._advance(1); budget = 0
                lvl = self._fiq_level()
                if lvl and not self.cpsr_low & 0x40:
                    self.level = lvl; self.fiq_count += 1
                    pc = self.enter_exception(0x11, 0x1c, pc, 4)
            if self.steps - before > max_steps: raise ArmError('step budget')
        self.pc = pc


class _Voice(ctypes.Structure):
    _fields_ = [(n, ctypes.c_uint32) for n in ('clock', 'channel', 'offset', 'size', 'value')]


class _CVoices:
    """The C core's voice-write list: len(), indexing and slices, read in place (no copy of the whole list)."""
    def __init__(self, L): self.L = L
    def __len__(self): return self.L.rc_aica_voice_count()
    def __getitem__(self, key):
        if isinstance(key, slice): return [self[i] for i in range(*key.indices(len(self)))]
        if not 0 <= key < len(self): raise IndexError(key)
        v = ctypes.cast(self.L.rc_aica_voices(), ctypes.POINTER(_Voice))[key]
        return (v.clock, v.channel, v.offset, v.size, v.value)
    def __iter__(self): return (self[i] for i in range(len(self)))


class CAicaArm:
    """AicaArm on the C core (tools/recomp/runtime/rc_aica.c, built into rc.dll): the same start/advance/clock/voices surface.
    `L` is the rc.dll handle from play.py."""
    def __init__(self, L):
        self.L = L
        L.rc_aica_clock.restype = ctypes.c_int64; L.rc_aica_voice_count.restype = ctypes.c_uint32
        L.rc_aica_voices.restype = ctypes.c_void_p; L.rc_aica_advance.argtypes = [ctypes.c_uint32]
        L.rc_aica_start.restype = ctypes.c_int; L.rc_aica_advance.restype = ctypes.c_int
        self.voices = _CVoices(L)
        L.rc_aica_init()

    @property
    def clock(self): return self.L.rc_aica_clock()

    def start(self):
        st = self.L.rc_aica_start()
        if st: raise ArmError('driver startup failed (status %d)' % st)

    def advance(self, samples):
        st = self.L.rc_aica_advance(samples)
        if st: raise ArmError('driver run failed (status %d)' % st)
