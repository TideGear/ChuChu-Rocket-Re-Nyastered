"""Exercise GBA Options in emulated RAM without writing a player save."""
from gba_session import boot_to_menu, run
from unicorn import UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_R0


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
    print("Empty character slots rejected and both sound selectors wrapped")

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
    wins = (0x030042C8, 0x03003D54)
    for address in wins:
        g.w16(address, 12)
    run(g, 60, {0: "lr"})
    if any(g.r16(address) != 12 for address in wins):
        raise AssertionError("shoulders alone changed the win counters")
    run(g, 60, {0: "lrT"})
    if any(g.r16(address) for address in wins):
        raise AssertionError("L+R+Start did not reset both win counters")
    print("Records reset verified with two synthetic win counters")


if __name__ == "__main__":
    main()
