"""Trace Android local Battle settings menu registration in user-supplied ARM libraries."""
import struct
import sys
from pathlib import Path

from unicorn import UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_R2

from ccr_oracle import Oracle, BASE, HEAP, STUB

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from extract_android import elf_symbols


def trace(path, layout, humans):
    o = Oracle(path)
    symbols, _ = elf_symbols(o.d)
    def addr(name):
        return BASE + symbols[name][0]

    def put(at, value):
        o.write(at, struct.pack('<I', value))

    app, screen, atlas = HEAP + 0x10000, HEAP + 0x20000, HEAP + 0x30000
    put(addr('global_appdata'), app)
    put(app + 0x697c, 0xffffffff)
    # Type 1 is a counterfactual control for the iPad branch, not a shipped Android layout.
    put(addr('_ZN4Core11device_dataE'), addr('dataPhone' if layout == 'control' else layout))
    o.call(symbols['_ZN4Core12settingsInitEv'][0], maxinsn=10000000)
    device = {'dataPhone': 0, 'dataA800': 3, 'control': 1}[layout]
    put(addr('_ZN4Core11device_typeE'), device)
    put(screen + 0xa14, atlas)
    for off in (0x6a14, 0x6a4c, 0x6a78):
        put(app + off, atlas)
    put(atlas + 0x28, atlas + 0x100)
    for i in range(4):
        put(screen + 0xd40 + 4*i, int(i >= humans))

    items = []
    def register(uc, address, size, data):
        items.append(uc.reg_read(UC_ARM_REG_R2))
        uc.reg_write(UC_ARM_REG_PC, uc.reg_read(UC_ARM_REG_LR))

    init = addr('_ZN9AppScreen12initMenuItemEP8MenuItemiiiPKciiiib') & ~1
    o.uc.hook_add(UC_HOOK_CODE, register, begin=init, end=init)
    o.call(symbols['_ZN18PlayerSelectScreen25initSettingsPaneMenuItemsEv'][0], screen)
    assert o.uc.reg_read(UC_ARM_REG_PC) == STUB + 0x8000
    count = o.u32(screen + 4)
    assert count == (37 if device == 1 else 10) and items == list(range(count)), (count, items)
    print(path, layout, device, humans, count)


if __name__ == '__main__':
    for path in sys.argv[1:]:
        for layout in ('control', 'dataPhone', 'dataA800'):
            for humans in (1, 2, 4):
                trace(path, layout, humans)
