"""Capture US GBA link screens in memory. Run from repo root.

Two ROM loops exchange 16-byte packets at the multiplayer library boundary.
The serial registers and cable timing are not emulated. Multiboot uses a
separate scripted discovery result. No emulator snapshots are written.
"""
from pathlib import Path
import pickle

from unicorn import UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R6, UC_ARM_REG_SP

from gba_session import SNAPDIR, boot_to_menu, render, run

OUT = Path('private/gba_link')


def save(g, name):
    render(g).save(OUT / (name + '.png'))


def multiboot():
    g = boot_to_menu()
    run(g, 180, {0: 'D', 60: 'A'})
    start = g.frame

    def discovery(cpu, pc, size, data):
        # 08020e02 checks libmultiboot status, fault counters and the
        # three peers observed during the preceding 60 discovery polls.
        if pc == 0x08020e02:
            sp = cpu.reg_read(UC_ARM_REG_SP)
            cpu.reg_write(UC_ARM_REG_R6, 0)
            cpu.mem_write(sp, bytes(4))
            for i, status in enumerate((0, 2, 2)):
                cpu.mem_write(sp + 11 + 4*i, bytes([status]))
        elif g.frame - start < 165:
            # Keep sending until the no-cable result reaches 08021094.
            cpu.reg_write(UC_ARM_REG_R0, 0)

    for pc in (0x08020e02, 0x08020efa):
        g.uc.hook_add(UC_HOOK_CODE, discovery, begin=pc, end=pc)
    run(g, 141, {0: 'A'})
    assert g.r32(0x030016a0) == 0x08020ecd
    save(g, 'Program transfer')
    run(g, 75, {})
    assert g.r32(0x030016a0) == 0x08021071
    save(g, 'Program transfer error')


def menu(g, row):
    # Mode Select dispatch table at 0800cb40. Use the real exchange entry
    # at 0800cc70 so the receiver saves to the link destination.
    g.uc.mem_write(0x03002ee8, bytes([row]))
    run(g, 85, {0: 'A'})


def exchange(character):
    sender, receiver = boot_to_menu(), boot_to_menu()
    if character:
        with (Path(SNAPDIR) / 'menu8.pkl').open('rb') as source:
            sender.load_state(pickle.load(source))
        # 0802214a, 0802223c, 08022334: first sprite, name and palette.
        blocks = [(0x02039000, 512), (0x020387d4, 40), (0x02038914, 32)]
        kind = 'Character'
    else:
        # Make a legal stage with the ROM editor (08010ff8). Four rockets
        # and a hatch. Save to an unused slot of the in-memory profile.
        menu(sender, 5)
        assert sender.r16(0x0203a000) == 0xffff
        for key in 'ASARBRlRrSRBSS':
            run(sender, 17, {0: key})
        run(sender, 140, {0: 'A', 50: 'A', 100: 'A'})
        assert sender.r16(0x0203a000) != 0xffff
        # 08021f06 and 08022010: stage and comment.
        blocks = [(0x0203a000, 216), (0x02038004, 40)]
        kind = 'Stage'

    sender.uc.mem_write(0x030034d0, bytes([1]))
    sender.w32(0x030016a0, 0x080159c1)
    run(sender, 100, {65: 'A'})
    run(sender, 115, {0: 'D', 20: 'D', 40: 'D', 60: 'D', 80: 'A'}
        if character else {0: 'A'})
    assert sender.r32(0x030016a0) == (0x0801e105 if character else 0x0801d719)
    save(sender, kind + ' to send')
    menu(receiver, 7)
    run(receiver, 100, {65: 'D', 85: 'A'})
    assert receiver.r32(0x030016a0) == 0x08016325
    if character:
        initial = sender.save_state()
        run(sender, 295, {0: 'A'})
        assert sender.r8(0x03003380) == 3
        save(sender, 'Send failure')
        sender.load_state(initial)

    def cable(cpu, pc, size, player):
        # After 080236c0 returns, provide the preceding frame's two
        # packets at 16-byte strides, presence mask 3 and local ID.
        cpu.mem_write(0x03004bf0, packets + bytes(32))
        cpu.reg_write(UC_ARM_REG_R0, 3 | (player << 8))

    peers = (sender, receiver)
    for player, g in enumerate(peers):
        g.uc.hook_add(UC_HOOK_CODE, cable, player, begin=0x0802191c, end=0x0802191c)
    for tick in range(475):
        packets = b''.join(bytes(g.uc.mem_read(0x03004ba0, 16)) for g in peers)
        sender.run_frames(1, int(tick < 4))
        receiver.run_frames(1, 0)
        if character and tick == 100:
            receiving = receiver.save_state()
            save(sender, 'Sending')
            save(receiver, 'Receiving')
    assert sender.r8(0x03003380) == 2
    if character:
        save(sender, 'Sent')
    save(receiver, kind + ' destination')
    assert receiver.r16(blocks[1][0]) == 0xffff
    run(receiver, 45, {0: 'A'})
    save(receiver, kind + ' received')
    for address, length in blocks:
        assert sender.uc.mem_read(address, length) == receiver.uc.mem_read(address, length), hex(address)
    print(kind, sum(n for _, n in blocks), 'bytes matched')
    if character:
        receiver.load_state(receiving)
        packets = bytes(32)
        run(receiver, 300, {})
        assert receiver.r8(0x03003380) == 5
        save(receiver, 'Receive failure')


if __name__ == '__main__':
    OUT.mkdir(parents=True, exist_ok=True)
    multiboot()
    exchange(True)
    exchange(False)
