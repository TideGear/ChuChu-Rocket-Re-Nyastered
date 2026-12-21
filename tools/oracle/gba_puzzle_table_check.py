"""Compare every exported extra-puzzle offset to the ROM's menu lookup."""
import sys
from pathlib import Path

from unicorn.arm_const import UC_ARM_REG_R0

from gba_oracle import GBA

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import gba_stages as stages


def main():
    rom = Path(stages.ROM).read_bytes()
    g = GBA(stages.ROM)
    offsets = stages.user_records(rom)
    # 0801f426 adds 2500 for the completed user set. The next ROM
    # table is referenced by the title lookup at 08010e9e.
    if len(offsets) != 2500 or offsets[-1] + 256 != 0x152B90:
        raise AssertionError("incomplete user puzzle table")
    boards = set()
    for index, offset in enumerate(offsets):
        # Run the original base + cursor calculation up to the board load.
        g.w16(0x03000510, index - index % 25)
        g.w16(0x03000512, index % 25)
        g.uc.emu_start(0x0800B5C9, 0x0800B5DC, count=16)
        address = g.uc.reg_read(UC_ARM_REG_R0)
        if address != 0x08000000 + offset:
            raise AssertionError(f"slot {index}: {address:#x} vs offset {offset:#x}")
        cells = stages.cells(rom, offset)
        if stages.consistent(cells)[0]:
            raise AssertionError(f"inconsistent walls in slot {index}")
        boards.add(stages.to_board(cells))
    if len(boards) != 2496:
        raise AssertionError(f"unexpected distinct board count {len(boards)}")
    print(f"{len(offsets)} ROM offsets matched, {len(boards)} distinct boards")


if __name__ == "__main__":
    main()
