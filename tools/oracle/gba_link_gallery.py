"""Capture US GBA link screens in memory. Run from repo root.

Two ROM loops exchange 16-byte packets at the multiplayer library boundary.
The serial registers and cable timing are not emulated. Multiboot uses a
separate scripted discovery result. No emulator snapshots are written.
"""
from pathlib import Path
import pickle
import struct

from unicorn import UC_HOOK_CODE, UC_HOOK_MEM_READ
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R6, UC_ARM_REG_SP

from gba_session import GBA, ROM, SNAPDIR, boot_to_menu, render, run, save_frame

OUT = Path('private/gba_link')


def save(g, name):
    save_frame(g, OUT / (name + '.png'))


def sign_cats():
    # Enter the ROM's result screen directly, then use Select in its loop.
    g = boot_to_menu()
    g.w32(0x030016a0, 0x08005515)
    g.run_frames(200, 0)
    g.uc.mem_write(0x03002dc8, bytes([0]))
    g.w32(0x030016a0, 0x08005d35)
    for _ in range(400):
        g.run_frames(1, 0)
        if g.r8(0x03002cd4) >= 3:
            break
    assert g.r8(0x03002cd4) >= 3
    save(g, 'Battle sign')
    # At full extension the affine sprite has one of four OAM origins (Y, X).
    sides = {(6, 104): 'up', (36, 215): 'right', (65, 104): 'down', (36, 504): 'left'}
    for t in range(14):
        g.run_frames(1 + t % 3, 0)
        g.run_frames(1, 4)
        g.run_frames(38, 0)
        oam = g.uc.mem_read(0x07000000, 0x400)
        for a, b, c, _ in struct.iter_unpack('<4H', oam):
            if a & 0x100 and c == 0xaa5a:
                side = sides.pop((a & 255, b & 511), None)
                if side:
                    save(g, 'Sign cat ' + side)
                break
        if not sides:
            return
        g.run_frames(60, 0)
    raise RuntimeError(f'Missing sign poses: {sides}')


def discovery_hooks(g, connected):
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
        elif pc == 0x08020f3c:
            cpu.reg_write(UC_ARM_REG_R0, int(g.frame - start >= 150))
        elif connected or g.frame - start < 165:
            # Keep sending until the no-cable result reaches 08021094.
            cpu.reg_write(UC_ARM_REG_R0, 0)

    addresses = [0x08020e02, 0x08020efa]
    if connected:
        addresses.append(0x08020f3c)
    for pc in addresses:
        g.uc.hook_add(UC_HOOK_CODE, discovery, begin=pc, end=pc)


def multiboot():
    g = boot_to_menu()
    run(g, 180, {0: 'D', 60: 'A'})
    discovery_hooks(g, False)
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


def battle_countdown():
    # Use the unlinked US game clock. Capture the 3 before roulette covers it.
    g = boot_to_menu()
    g.uc.mem_write(0x03002ee8, bytes([1]))
    run(g, 250, {10: 'A', 100: 'A'})
    g.run_frames(7930, 0)
    save(g, 'Battle countdown')


def selectors():
    for row, name, state in [(1, 'Custom battle', 0x800e2d1),
                             (2, 'Custom team', 0x800e9f5),
                             (3, 'Custom challenge', 0x800f11d),
                             (4, 'Custom puzzle', 0x800fc89)]:
        g = boot_to_menu()
        menu(g, row)
        if row <= 2:
            for key in 'DATT':
                run(g, 90, {0:key})
        run(g, 90, {0:'r'})
        assert g.r32(0x030016a0) == state
        save(g, name)
    # Puzzle's second shoulder press opens the 4 x 25 x 25 user levels.
    for key, name in zip('rAAAA', ('User regions', 'User blocks', 'User puzzles',
                                   'User intro', 'User planning')):
        run(g, 90, {0:key})
        save(g, name)


def linked_battle(team):
    host = boot_to_menu()
    menu(host, 2 if team else 1)
    run(host, 40, {0: 'D'} if team else {})
    discovery_hooks(host, True)

    # 08020f2a supplies the BIOS payload after the 192-byte header.
    # Enter the downloaded program after BIOS communication.
    guest = GBA(ROM)
    guest.uc.mem_write(0x02000000, bytes(host.uc.mem_read(0x083c8000, 0x3600)))
    guest.pc = 0x0200018c
    blocks = []
    header = bytes(16)

    def transfer(cpu, pc, size, child):
        if pc in (0x080212fa, 0x020006ba):
            cpu.mem_write(0x030000d8 if child else 0x03004bf0, header + bytes(48))
            cpu.reg_write(UC_ARM_REG_R0, 0x133 if child else 0xf3)
        elif pc == 0x02000706:
            index = guest.r16(0x030000da)
            dest = cpu.reg_read(UC_ARM_REG_R1)
            assert index == len(blocks) < 14
            assert dest == guest.r32(0x0200350c + 4*index)
            src = host.r32(0x083bca4c + 4*index)
            cpu.mem_write(dest, bytes(host.uc.mem_read(src, 0x4000)))
            blocks.append(index)
        else:
            cpu.reg_write(UC_ARM_REG_R0, 1)

    for g, addresses in ((host, (0x080212fa, 0x0802135a)),
                         (guest, (0x020006ba, 0x02000706, 0x0200072a))):
        for pc in addresses:
            g.uc.hook_add(UC_HOOK_CODE, transfer, g is guest, begin=pc, end=pc)
    for tick in range(300):
        if tick > 150:
            # The second program replaces the loader's IRQ handler.
            guest.uc.ctl_remove_cache(0x03000000, 0x03008000)
            guest.run_frames(1, 0)
        host.run_frames(1, int(tick < 4))
        header = bytes(host.uc.mem_read(0x03004ba0, 16))
        if team and tick == 160:
            pair(host, guest, 'Linked download')
        if guest.r32(0x03001530) == 0x0200ee71:
            break
    assert len(blocks) == 14 and guest.r32(0x03001530) == 0x0200ee71

    def player_id(cpu, access, addr, size, value, data):
        # 0200f9f4 reads SIOCNT bits 4-5 independently of packet status.
        # Restore ID 1 after the oracle's disconnected-cable read hook.
        cpu.mem_write(addr, bytes([guest.r8(addr) | 0x10]))

    guest.uc.hook_add(UC_HOOK_MEM_READ, player_id, begin=0x04000128, end=0x04000128)

    def cable(cpu, pc, size, player):
        cpu.mem_write(0x03003ec0 if player else 0x03004bf0, packets + bytes(32))
        cpu.reg_write(UC_ARM_REG_R0, 0x103 if player else 0x83)

    host.uc.hook_add(UC_HOOK_CODE, cable, 0, begin=0x0802191c, end=0x0802191c)
    guest.uc.hook_add(UC_HOOK_CODE, cable, 1, begin=0x0200f1a0, end=0x0200f1a0)
    shots = ({65: 'Linked players', 100: 'Linked CPU choice', 220: 'Linked stage',
              400: 'Linked round', 580: 'Linked team play', 690: 'Linked pause',
              8400: 'Linked team countdown', 8800: 'Linked team winner',
              9200: 'Linked team next round'}
             if team else {50: 'Linked quick start', 580: 'Linked four player',
                           7900: 'Linked countdown', 8400: 'Linked winner',
                           9200: 'Linked next round'})
    for tick in range(9201):
        packets = bytes(host.uc.mem_read(0x03004ba0, 16) + guest.uc.mem_read(0x03003ea0, 16))
        start = team and (140 <= tick < 145 or 250 <= tick < 255 or 620 <= tick < 625)
        toggle = team and (70 <= tick < 76 or 110 <= tick < 116)
        host.run_frames(1, 8 if start else int((team and 710 <= tick < 715) or 9100 <= tick < 9105))
        guest.run_frames(1, 16 if 535 <= tick < 550 else int(toggle or 555 <= tick < 561))
        if tick == 100:
            assert guest.r8(0x030037c8) == 1
            if team:
                assert packets[:6] == bytes.fromhex('098000002000')
        if tick in shots:
            pair(host, guest, shots[tick])
        if tick == (8800 if team else 8400):
            assert host.r32(0x030016a0) == 0x08005b59
            assert guest.r32(0x03001530) == 0x02009349
    assert host.r32(0x030016a0) == 0x080057b5
    assert guest.r32(0x03001530) == 0x02008fe5
    print('Team' if team else 'Four player', 'reached round two')


def pair(host, guest, name):
    save(host, name)
    save(guest, name + ' guest')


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


def challenge_teams():
    g = boot_to_menu()
    run(g, 240, {10: 'D', 30: 'D', 60: 'A'})
    run(g, 108, {10 + 16*i: 'R' for i in range(4)})
    for i in range(1, 6):
        # Wait for the orange phase of the blinking selection.
        for _ in range(36):
            im = render(g)
            if im.getpixel((95, 34+13*(i-1)))[0] > 220 and im.getpixel((95, 34+13*(i-1)))[2] < 80:
                save(g, 'GBA Final' if i == 5 else f'GBA E{i}')
                break
            run(g, 1, {})
        else:
            raise RuntimeError(f'No selection highlight for E{i}')
        if i == 4:
            # ROM 0800f22c tests the first 24 clears before moving down to Final.
            g.w32(0x030042a8, 0xffffff)
        if i < 5:
            run(g, 60, {10: 'D'})


if __name__ == '__main__':
    OUT.mkdir(parents=True, exist_ok=True)
    challenge_teams()
    battle_countdown()
    sign_cats()
    selectors()
    multiboot()
    exchange(True)
    exchange(False)
    linked_battle(True)
    linked_battle(False)
