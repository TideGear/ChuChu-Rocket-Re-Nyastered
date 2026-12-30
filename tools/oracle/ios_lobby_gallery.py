"""Offline iOS screen replay with the original 1024-square atlas allocator.

Run from repository root. Only the game code handles touches, menu timing,
roster serialization and rendering. Simulate availability, peer callbacks
and packet delivery in memory. No platform matchmaking or external traffic.
"""
import struct
from pathlib import Path

from PIL import Image
from unicorn.arm_const import (UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2,
                               UC_ARM_REG_R3, UC_ARM_REG_SP)

from ios_phone_gallery import Phone
from ios_screens import Pad, Retina
from textures import to_image


class Packed(Phone):
    FRAMEBUFFER = (960, 640)
    version = 'iphone'
    folder = Path('private/ios_lobby')
    count, name_offset = 0xd28, 0xe24

    def __init__(self, screen='PlayerSelect'):
        self.atlases = {}
        self.scratch = None
        self.start_device()
        self.flush()
        self.ptr = self.screen(screen + 'Screen', 0x20000)
        self.init(self.ptr)
        self.wait(140)

    def start_device(self):
        Retina.__init__(self, device=7)

    def hook(self, name, handler):
        # Keep 08108, 084c4, 09d94 and 0a40c live. The font and button
        # textures in 22dfc share an atlas despite different resource IDs.
        if name == 'BHLib_CreateTextureSpace':
            self.o.handlers.update(glGenTextures=self.generate, glBindTexture=self.bind,
                                   glTexSubImage2D=self.upload, __umodsi3=self.remainder)
            return
        if any(key in name for key in ('clearAllTSpaces', 'putTextureIntoTSpace', 'bindTextureSpace')):
            return
        super().hook(name, handler)

    @staticmethod
    def remainder(uc):
        # 0a40c rounds the upload count up when a short last strip exists.
        return uc.reg_read(UC_ARM_REG_R0) % uc.reg_read(UC_ARM_REG_R1)

    def h_raw(self, args):
        # Non-owning reads into the resource pack scratch buffer. Avoid
        # leaking one 64 KiB allocation per upload on repeated defrags.
        if args(2) or args(3):
            return super().h_raw(args)
        if self.scratch is None:
            self.scratch = self.alloc(0x40000)
        data = self.record(args(1))
        assert len(data) <= 0x40000
        self.o.write(self.scratch, data)
        return self.scratch

    def generate(self, uc):
        assert uc.reg_read(UC_ARM_REG_R0) == 1
        key = len(self.atlases) + 1
        self.o.write(uc.reg_read(UC_ARM_REG_R1), struct.pack('<I', key))
        self.atlases[key] = Image.new('RGBA', (1024, 1024))

    def bind(self, uc):
        self.bound = uc.reg_read(UC_ARM_REG_R1)

    def texture(self, slot):
        return self.atlases[slot]

    def upload(self, uc):
        x, y = uc.reg_read(UC_ARM_REG_R2), uc.reg_read(UC_ARM_REG_R3)
        w, h, fmt, kind, pixels = struct.unpack('<5I', self.o.read(uc.reg_read(UC_ARM_REG_SP), 20))
        assert fmt == 0x1908 and x+w <= 1024 and y+h <= 1024
        bpp = {0x8033: 2, 0x1401: 4}[kind]
        data = self.o.read(pixels, w*h*bpp)
        self.atlases[self.bound].paste(to_image(dict(w=w, h=h, bpp=bpp, data=data)), (x, y))

    def shot(self, name):
        self.capture(name + '.' + self.version)

    def select(self, index, menu=None):
        x, y, w, h = self.items(menu or self.ptr)[index][4:8]
        self.tap(x+w//2, y+h//2)
        self.wait(55)

    def connect(self, host):
        # 362c0 cases 8/9 test AppData+13 before opening 4a42c.
        self.o.write(self.app+13, bytes([1]))
        self.o.write(self.app+0x175, b'Alice\0')
        self.select(8 if host else 9)
        menu = self.o.u32(self.ptr+0xd3c)
        assert menu and self.o.u32(menu+0xa14) == 1
        self.shot('Host choices' if host else 'Join choices')
        self.select(1, menu)
        self.wait(5)
        assert not self.o.u32(self.ptr+0xd3c)

    def receive(self, host):
        # Phone 3151c -> 3551c, HD 2f980 -> 329bc.
        host.call(host.method('SERVER_sendPlayerData'), host.ptr)
        src = host.sym('_ZN5Comms11send_bufferE')
        length = host.o.u32(src-4)
        assert 29 <= length <= 1024
        packet = host.o.read(src, length)
        assert packet[:4] == b'PLYR'
        self.o.write(self.sym('_ZN5Comms14receive_bufferE'), packet)
        self.call(self.method('CLIENT_decodePlayerData'), self.ptr)
        self.wait(30)
        assert self.o.u32(self.ptr+self.count) == host.o.u32(host.ptr+host.count)
        assert self.o.u32(self.ptr+0xa40) == host.o.u32(host.ptr+0xa40)
        for seat in range(4):
            offset = self.name_offset + 128*seat
            assert self.cstr(self.ptr+offset) == host.cstr(host.ptr+offset)
        print(self.version, length, 'byte roster matched')


class Tablet(Packed, Pad):
    FRAMEBUFFER = Pad.FRAMEBUFFER
    version = 'ipad'
    count, name_offset = 0xd24, 0xe1c

    def start_device(self):
        Pad.__init__(self)

    def connect(self, host):
        # HD 31d24 goes directly to host or join without a chooser.
        self.select(8 if host else 9)
        if host:
            self.o.write(self.ptr+self.name_offset, b'Alice\0')


def network_match(device, host):
    """Render an offline NetFourBattle opening, without a transport or remote inputs."""
    d = device()
    if device is Packed:
        d.call('_Z11FI_LoadMapsv', n=50000000)
        d.call('_Z18FI_loadPuzzleLevelibP11PzStageData', 0, 1, 0, n=50000000)
    else:
        d.call(next(k for k in d.syms if 'FI_LoadAllMap' in k), 0, n=50000000)
    d.call('_Z16NGI_GameInfoInitv')
    d.call('_Z9StarsConsv')
    d.select(14)
    d.wait(60)
    d.render(d.ptr)
    d.flush()
    # Match the loopback roster of three humans and one CPU. Both mobile
    # HUD routines (3002c and 2e800) read the CPU tag from sel[seat]+12.
    for i in range(3):
        d.o.write(d.sym('sel') + 16*i, struct.pack('<4I', i, 0, 0, 0))
    d.o.write(d.sym('_ZN5Comms9device_idE'), struct.pack('<4I', 1, 2, 2, 0))
    d.o.write(d.sym('_ZN5Comms12unique_hw_idE'), struct.pack('<I', 1 if host else 2))
    d.o.write(d.sym('_ZN5Comms9is_masterE'), bytes([host]))
    d.hook('_Z11udp_receivePh', lambda args: 0)
    d.hook('_ZN5Comms14checkWatchdogsEv', lambda args: 0xffffffff)

    # NetFourBattleLoop (27704 / 26d9c) waits for delay_checkend == 1.
    # Simulate that response only. No timing or synchronization claim.
    def ready(args):
        d.o.write(d.sym('gametime_stop'), bytes(1))
        d.o.write(d.sym('delay_checkend'), struct.pack('<I', 1))
        return 0

    d.hook('_Z14DelayCheckMainv', ready)
    d.ptr = d.screen('NetFourBattleGameScreen', 0x20000)
    d.init(d.ptr)
    d.wait(290 if host else 224)
    assert d.call('_Z20getNetFourBattleModev') == (4 if host else 3)
    assert [d.o.u32(d.sym('sel') + 16*i + 12) for i in range(4)] == [0, 0, 0, 1]
    d.shot('Match host' if host else 'Match guest')


def connection_error(device):
    d = device()
    d.hook('_Z11udp_receivePh', lambda args: 0)
    d.call('_Z16NGI_GameInfoInitv')
    d.call('_Z9StarsConsv')
    d.ptr = d.screen('NetFourBattleGameScreen', 0x20000)
    d.init(d.ptr)
    d.wait(140)
    d.shot('Online connection error')
    d.tap(*((512, 576) if device is Tablet else (480, 500)))
    d.wait(85)
    # Continue says Main Menu. The screen dispatch tables actually construct
    # PlayerSelectScreen for HD case 10 and Retina case 11. Replay that target.
    offset, expected = (0x658, 10) if device is Tablet else (0x6d48, 11)
    assert d.o.u32(d.app + offset) == expected
    d.ptr = d.screen('PlayerSelectScreen', 0x20000)
    d.init(d.ptr)
    d.wait(140)
    d.shot('After timeout')


def lobby(device):
    host, guest = device(), device()
    host.connect(True)
    guest.connect(False)
    host.shot('Waiting for guests')
    guest.shot('Server search')
    guest.call(guest.method('CALLBACK_clientConnectedToServer'), guest.ptr, 1)
    guest.shot('Before roster')
    # 31280 and 2f6a4 insert the name, seat type and identifier.
    for seat, name in enumerate((b'Bob', b'Cleo', b'Dave'), 1):
        p = host.alloc(128)
        host.o.write(p, name + bytes(1))
        host.call(host.method('CALLBACK_serverGotJoinFromClient'), host.ptr, seat, p, seat)
        host.wait(10)
        assert host.o.u32(host.ptr+host.count) == seat
        if seat == 2:
            host.shot('Host room')
            guest.receive(host)
            guest.shot('Waiting for host')
            # 362c0 case 12 locks team selection after connecting.
            # 31d24 lets an HD host change it.
            host.select(12)
            assert host.o.u32(host.ptr+0xa40) == int(device is Tablet)
            if device is Tablet:
                host.shot('Team lobby')
                guest.receive(host)
                guest.shot('Guest room')
                host.select(12)
                assert host.o.u32(host.ptr+0xa40) == 0
    host.shot('Full lobby')
    guest.receive(host)
    guest.shot('Full guest')
    # Simulate the platform disconnect notification only. The game
    # restores local seats without showing the port's closed-room alert.
    guest.call(guest.method('CALLBACK_disconnected'), guest.ptr)
    guest.wait(50)
    assert guest.o.u32(guest.ptr+guest.count) == 0
    guest.shot('Host closed')


def local_setup(device):
    d = device()
    if device is Packed:
        # iOS 1.1.2 startup calls FI_LoadMaps after AppData::loadTileMaps.
        # Otherwise the stage preview has a floor but no walls or rockets.
        d.call(0x13b10)
    d.select(12)
    assert d.o.u32(d.ptr+0xa40) == 1
    d.shot('Team players')
    d.select(3)
    d.shot('Team CPU')
    d.select(3)
    d.select(14)
    d.wait(60)
    d.shot('Team stages')
    if device is Packed:
        d = device()
        d.call(0x13b10)
        d.select(14)
        d.wait(60)
        d.shot('Battle settings')


def round_start(device):
    d = device('PlayerSelect')
    if device is Packed:
        d.call('_Z11FI_LoadMapsv', n=50000000)
        d.call('_Z18FI_loadPuzzleLevelibP11PzStageData', 0, 1, 0, n=50000000)
    else:
        d.call(next(k for k in d.syms if 'FI_LoadAllMap' in k), 0, n=50000000)
    d.call('_Z16NGI_GameInfoInitv')
    d.call('_Z9StarsConsv')
    # Render the first stage preview to initialize Render::wall_map.
    d.select(14)
    d.wait(60)
    d.render(d.ptr)
    d.flush()
    d.ptr = d.screen('FourBattleGameScreen', 0x20000)
    d.init(d.ptr)
    d.wait(90)
    d.shot('battle90')


def collections_gallery(device):
    d = device('StageSelect')
    # Only override the unlocked page limit in the in-memory VMU. Leave
    # individual clear flags unset so the selected page is unplayed.
    d.hook('_ZN3VMU17getPuzzleMaxStageEv', lambda args: 3)
    if device is Packed:
        d.call('_Z18FI_loadPuzzleLevelibP11PzStageData', 0, 1, 0, n=50000000)
    pages = ['Hard puzzles', 'Special puzzles', 'Mania puzzles']
    if device is Packed:
        pages.append('Mobile Extra')
    for page, name in enumerate(pages, 1):
        d.select(1 if device is Packed else 26)
        assert d.o.u32(d.ptr + 0xa24) == page
        d.shot(name)


def sounds():
    d = Packed('HelpOptions')
    d.select(1)
    d.wait(38)
    assert d.o.u32(d.slot_tex(0)+8) == d.o.u32(d.ptr+0xa18)
    d.shot('Sounds')


def challenge_gallery(device):
    d = device('ChallengeSelect')
    if device is Packed:
        d.call('_Z11FI_LoadMapsv', n=50000000)
    for row, name in enumerate(['Challenge E1', 'Challenge E2', 'Challenge E3', 'Challenge E4', 'Challenge Final']):
        stage = row * 5 + 4
        if stage == 24:
            # Zero elapsed time, matching the isolated Flycast and port profiles.
            for previous in range(24):
                d.call('_ZN3VMU14clearChallengeEii', previous, 0x3000)
        if device is Tablet:
            d.select(stage)
        else:
            distance = (stage - d.o.u32(d.ptr + 0xa24)) * 48
            for kind, y in enumerate((300, 300-distance, 300-distance)):
                d.touch(d.ptr, 200, y, kind)
            d.wait(55)
        assert d.o.u32(d.ptr + 0xa24) == stage, d.o.u32(d.ptr + 0xa24)
        d.shot(name)


if __name__ == '__main__':
    Packed.folder.mkdir(parents=True, exist_ok=True)
    challenge_gallery(Packed)
    challenge_gallery(Tablet)
    round_start(Packed)
    round_start(Tablet)
    collections_gallery(Packed)
    collections_gallery(Tablet)
    sounds()
    local_setup(Packed)
    local_setup(Tablet)
    for device in (Tablet, Packed):
        network_match(device, True)
        network_match(device, False)
    connection_error(Packed)
    connection_error(Tablet)
    lobby(Packed)
    lobby(Tablet)
