"""Exercise the original GBA battle and control options without writing a save."""
from gba_session import boot_to_menu, run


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


if __name__ == "__main__":
    main()
