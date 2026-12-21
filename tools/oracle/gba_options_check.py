"""Exercise GBA Options in emulated RAM without writing a player save."""
from gba_session import GBA, ROM, boot_to_menu, run
from gba_oracle import STOPADDR
from unicorn import UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_SP


def check_buttons(puzzle):
    """Run the ROM input handler up to its placement call on a scratch cursor."""
    g = GBA(ROM)
    uc = g.uc
    cursor = 0x02001000
    g.w16(cursor + 8, 2)
    g.w16(cursor + 12, 2)
    start, place, pad_base, result = (
        (0x0800BDC1, 0x0800BF40, 0x03001710, UC_ARM_REG_R0) if puzzle else
        (0x08004D49, 0x08004EF0, 0x030016E0, UC_ARM_REG_R1))
    uc.mem_write(0x03000514, bytes([1] * 4))

    def check(method, held, pressed, tile, expected):
        uc.mem_write(cursor + 0x1B, bytes([method]))
        uc.mem_write(0x030029A0 + 2 * 27 + 2, bytes([tile]))
        uc.mem_write(0x03002C14, bytes([0, 0, 1]))
        g.w16(pad_base, held)
        g.w16(pad_base + 4, pressed)
        uc.reg_write(UC_ARM_REG_SP, 0x03007F00)
        uc.reg_write(UC_ARM_REG_LR, STOPADDR | 1)
        uc.reg_write(UC_ARM_REG_R0, cursor)
        uc.emu_start(start, place, count=200)
        pc = uc.reg_read(UC_ARM_REG_PC)
        if pc not in (place, STOPADDR):
            raise AssertionError(f"unexpected control exit {pc:#x}")
        actual = uc.reg_read(result) if pc == place else None
        if actual != expected:
            raise AssertionError(f"{method=} {held=} {pressed=} {tile=}: {actual} != {expected}")

    for button, initial in ((1, 12), (2, 4)):
        check(0, button, button, 0, initial)
        check(0, button, 0, 0, None)
        for direction in (0, 4, 8, 12):
            next_dir = (direction + 4) & 12
            check(0, button, button, 0x60 | direction,
                  direction if puzzle and next_dir == initial else next_dir)
            if not puzzle:
                check(0, button, button, 0x61 | direction, None)
        for pad, direction in ((16, 0), (128, 4), (32, 8), (64, 12)):
            check(1, button | pad, pad, 0, direction)
            check(1, button | pad, button, 0, None)
            check(1, button | pad, pad, 0x60, direction if puzzle else None)
    if puzzle:
        uc.mem_write(0x03000514, bytes([0, 0, 1, 0]))
        for button in (1, 2):
            check(0, button, button, 0, 8)
        uc.mem_write(0x03000514, bytes(4))
        check(0, 1, 1, 0, None)
        print("Puzzle Rotate, limited stock and A + D-pad placement requests passed")
        return
    for button, direction in ((256, 0), (2, 4), (512, 8), (1, 12)):
        check(2, button, button, 0, direction)
        check(2, button, button, 0x60, None)
    check(2, 0x303, 0x303, 0, 0)
    check(1, 0x91, 0x90, 0, 0)
    print("Battle Rotate, A + D-pad and Pro placement requests passed")


# Menu copy, committed byte, default index, number of choices.
# Initializers 08016cbe and 08016dbe, resets 08017848 and 08017c34.
BATTLE = (
    (0x030033A4, 0x030036B4, 1, 3),  # minutes
    (0x030033C4, 0x03003940, 2, 5),  # match point
    (0x030033BC, 0x030042A0, 2, 5),  # speed
    (0x030033B0, 0x0300400C, 0, 2),  # ? mice
)
CONTROLS = (
    (0x030033B8, 0x030042C4, 0, 3),  # battle and Stage Challenge
    (0x03003394, 0x030042BC, 0, 2),  # Puzzle
)


def main():
    g = boot_to_menu()

    def press(keys):
        for key in keys:
            run(g, 60, {0: key})

    def expect(address, value):
        actual = g.r8(address)
        if actual != value:
            raise AssertionError(f"{address:#010x}: expected {value}, got {actual}")

    press("RDDDADA")
    for rows in (BATTLE, CONTROLS):
        for draft, live, default, count in rows:
            expect(draft, default)
            expect(live, default)
            press("RDU")
            expect(draft, default)
            expect(live, default)
            previous = default
            for index in range(count):
                press("L" * (previous - index) + "R" * (index - previous))
                expect(draft, index)
                expect(live, previous)
                press("A")
                expect(live, index)
                expect(0x030033CC, 1)
                previous = index
            print(f"{live:#010x} checked {count} choices")
            press("D")
        press("A")
        for draft, live, default, _ in rows:
            expect(draft, default)
            expect(live, default)
        if rows is BATTLE:
            press("BDA")
    print("Battle and control options restored to defaults")

    press("BUUA")  # Set all modes
    # 080173aa rejects a character if both custom sprite headers are FFFF.
    for slot in range(1, 5):
        press("RA")
        expect(0x030033C8, slot)
        base = 0x02038784 + 80 * slot
        for offset in (0, 40):
            if g.r16(base + offset) != 0xFFFF:
                raise AssertionError("character test needs the clean menu snapshot")
        expect(0x030035B8, 0)
    press("R")
    # Populate one sprite header at a time in the emulator only. Either
    # nonempty half is sufficient, even if the other one is still erased.
    for slot in range(1, 5):
        press("R")
        base = 0x02038784 + 80 * slot
        for offset in (0, 40):
            g.w16(base + offset, 0)
            press("A")
            expect(0x030035B8, slot)
            press("L" * slot + "A")
            expect(0x030035B8, 0)
            g.w16(base + offset, 0xFFFF)
            press("R" * slot)
    press("RD")
    # 080175dc and 080175ec wrap the sound test selectors.
    # Check dispatch IDs, not rendered audio. The FF entry takes the
    # special path at 08017418, which also requests ID 7.
    bgm = (1, 2, 7, 7, *range(9, 18), *range(19, 24))
    effects = (*range(3, 7), *range(35, 64), *range(76, 81), 69, 81, 70, 82, 74, 75)
    requests = []
    hook = g.uc.hook_add(UC_HOOK_CODE, lambda uc, *_: requests.append(uc.reg_read(UC_ARM_REG_R0)),
                         begin=0x08024930, end=0x08024931)
    for address, cues in ((0x030033B4, bgm), (0x03003398, effects)):
        for index, cue in enumerate(cues):
            expect(address, index)
            requests.clear()
            press("A")
            if requests != [cue]:
                raise AssertionError(f"{address:#x} index {index}: expected {cue}, got {requests}")
            press("R")
        expect(address, 0)
        press("L")
        expect(address, len(cues) - 1)
        press("D")
    g.uc.hook_del(hook)
    press("A")
    for address in (0x030033C8, 0x030033B4, 0x03003398):
        expect(address, 0)
    print("Character header checks and both sound selectors passed")

    press("BUUA")  # Set Language, commit at 08018576
    previous = 1
    for language in (2, 3, 4, 0, 1):
        press("D")
        expect(0x030033A8, language)
        expect(0x03003D80, previous)
        press("A")
        expect(0x03003D80, language)
        press("BA")
        expect(0x030033A8, language)
        previous = language
    print("All five language selections survived reopening the submenu")

    press("BUA")  # Records, 08017ef8 checks held L+R and newly pressed Start.
    # 08017f1c..08017fca. The byte loop includes index 0x138.
    records = {
        0x030042C8: 2, 0x03003D54: 2,
        0x03003FF0: 5 * 4,
        0x03003EB0: 0x139,
        0x03003640: 50 * 2,
        0x030042A8: 2 * 4,
    }
    for address, size in records.items():
        g.uc.mem_write(address, bytes([1]) * size)
    run(g, 60, {0: "lr"})
    for address, size in records.items():
        if g.uc.mem_read(address, size) != bytes([1]) * size:
            raise AssertionError(f"shoulders alone changed records at {address:#x}")
    run(g, 60, {0: "lrT"})
    for address, size in records.items():
        if any(g.uc.mem_read(address, size)):
            raise AssertionError(f"L+R+Start did not clear records at {address:#x}")
    print(f"Records reset verified across {sum(records.values())} synthetic bytes")


if __name__ == "__main__":
    main()
    check_buttons(False)
    check_buttons(True)
