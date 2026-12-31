"""GBA Help download round trip and custom cat animation, emulator memory only."""
from pathlib import Path
import struct
from gba_session import boot_to_menu, save_frame


def capture():
    out = Path('private/gba_help')
    out.mkdir(parents=True, exist_ok=True)
    g = boot_to_menu()

    def key(mask, wait=45):
        g.run_frames(3, mask)
        g.run_frames(wait, 0)

    def point(x, y):
        # 080193c0 pointer coordinates, before pressing A.
        for addr, value in ((0x03003438, x), (0x03003410, y)):
            g.uc.mem_write(addr, struct.pack('<f', value))
        g.run_frames(3, 0)
        key(1)

    def check(name, loop, section):
        assert g.r32(0x030016a0) == loop + 1 and g.r8(0x03003420) == section, name
        save_frame(g, out / (name + '.png'))

    # All visits unlocked (08018f9e), English, Help.
    for addr, value in ((0x030035bc, 10), (0x03003d80, 1), (0x03002ee8, 0)):
        g.uc.mem_write(addr, bytes([value]))
    key(1, 370)
    check('GBA connected', 0x0801874c, 11)
    key(1, 55)
    point(30, 113)
    point(60, 125)
    for i, (x, name) in enumerate(((164, 'Snow destination'), (204, 'Fire destination'))):
        point(x, 110)
        # 0801d19c steps through eight rows with Up and Down.
        if i:
            key(128, 18)
        assert g.r8(0x0300350c) == i
        check(name, 0x0801cfa0, 9)
        key(1, 110)
        record = 0x3119d4 + (4+i)*0x248
        assert bytes(g.uc.mem_read(0x02038784+80+40*i, 40)) == g.rom[record:record+40]
        assert g.r8(0x03003420) == 9
    point(164, 110)
    check('Saved pair', 0x0801cfa0, 9)
    key(2, 110)
    assert g.r8(0x03003420) == 9
    point(180, 126)
    key(2, 130)
    # Select custom pair one as in Options 080173aa.
    g.uc.mem_write(0x030035b8, bytes([1]))
    key(1, 370)
    for phase in range(4):
        # 0801900c tests B + Select + Start, 08019020 advances every eight ticks.
        g.run_frames(4 if phase == 0 else 8, 14)
        assert g.r8(0x03003418) == phase
        check(f'Cat parade {phase+1}', 0x0801874c, 11)


if __name__ == '__main__':
    capture()
