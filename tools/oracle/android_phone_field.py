"""Check phone grid centres against Android 1.15. Pass the armeabi libccrjni.so path."""
import struct
import sys
from pathlib import Path

from unicorn import UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R2, UC_ARM_REG_R3, UC_ARM_REG_PC, UC_ARM_REG_LR

from ccr_oracle import BASE, HEAP, Oracle, u2f

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from extract_android import elf_symbols


def run(path):
    o = Oracle(path)
    symbols, _ = elf_symbols(o.d)
    # File virtual addresses throughout, 0x10000 below Ghidra.
    def slot(offset):
        return o.u32(BASE + 0x69498 + offset)

    app = HEAP + 0x10000
    o.write(slot(0x31c), struct.pack('<I', app))
    o.write(app + 0x697c, struct.pack('<i', -1))
    o.write(slot(0x520), struct.pack('<I', BASE + symbols['dataPhone'][0]))
    o.call(0x1bd08, maxinsn=10000000)  # Core::settingsInit
    origin = struct.unpack('<2f', o.read(slot(0x134), 8))
    assert origin == (61, 4), origin
    draws = []

    def image(uc, address, size, data):
        draws.append((uc.reg_read(UC_ARM_REG_R0), u2f(uc.reg_read(UC_ARM_REG_R2)),
                      u2f(uc.reg_read(UC_ARM_REG_R3))))
        uc.reg_write(UC_ARM_REG_PC, uc.reg_read(UC_ARM_REG_LR))

    for fn in (0x2adf8, 0x29f48):
        o.uc.hook_add(UC_HOOK_CODE, image, begin=BASE + fn, end=BASE + fn)
    o.call(0x1e50c)  # FI_DrawFieldOnGame's first fixed node
    assert draws == [(0xa1, 280, 173)], draws
    # AR_ArrowDraw2D reads the count followed by 24-byte records.
    count = BASE + 0x18a1a + o.u32(BASE + 0x18ad0)
    o.write(count, struct.pack('<I', 1))
    o.write(count + 8, struct.pack('<I', 1))
    for y in range(9):
        for x in range(12):
            o.write(HEAP, struct.pack('<hh', x, y))
            o.call(0x1deb8, HEAP, count + 16)  # FI_ConvFieldGridToPos
            o.call(0x18a00, 0)  # draw callback registered by AR_ArrowDraw2D
            # Grid units are 15 per tile. The original rounds after multiply and add.
            def f32(v):
                return struct.unpack('<f', struct.pack('<f', v))[0]
            expected = (0x5f, *(f32(start + f32((coord + 0.5) * 15 * f32(35 / 15)))
                                 for start, coord in zip(origin, (x, y))))
            assert draws[-1] == expected, (x, y, draws[-1], expected)
    assert len(draws) == 109 and not o.unhandled, (len(draws), o.unhandled)
    print('Android phone field anchor', draws[0], '108 cell centres', draws[1], 'through', draws[-1])


if __name__ == '__main__':
    run(sys.argv[1])
