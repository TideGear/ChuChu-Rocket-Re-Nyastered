"""Headless iOS 1.1.2 480x320 reference captures. Run from the repository root.

The editor class is unreachable in retail. Enter it directly and otherwise
drive original input and process routines. Replay just the axis-aligned
geometry used here. No GPU filtering or device fidelity claim.
"""
import struct
from pathlib import Path

from PIL import Image, ImageChops, ImageOps
from unicorn.arm_const import UC_ARM_REG_SP

from ios_screens import Retina
from ios_oracle import u2f
from textures import to_image

OUT = Path('private/phone480')


class Phone(Retina):
    folder = OUT
    FRAMEBUFFER = (480, 320)

    def __init__(self, screen):
        super().__init__(device=5)
        self.flush()
        self.fields = {}
        self.o.handlers['glTexSubImage2D'] = self.upload
        self.ptr = self.screen(screen + 'Screen', 0x20000)
        self.init(self.ptr)
        self.wait(140)

    def hook(self, name, handler):
        # Run the original vertex writers and text routines.
        if name.startswith('BHLib_RenderTexture') or name == 'BHLib_PrintString':
            return
        if 'flushRenderBuffers' in name:
            handler = lambda a: self.flush()
        super().hook(name, handler)

    def h_fill(self, args):
        self.flush()
        return super().h_fill(args)

    def h_afill(self, args):
        self.flush()
        # BHLib_RenderAlphaFilledRect (1.1.2, 074cc) takes RGB and
        # separate alpha values at the top and bottom of the list fade.
        self.log.append(('fade', *(u2f(args(i)) for i in range(4)),
                         *(args(i) & 255 for i in range(4, 9))))
        return 0

    def pending(self, slot):
        # The oracle uses one space per texture. Apply the same one-pixel
        # frame inset as BHLib_SetTextureAnchor, retaining actual UVs.
        if slot in self.anchored:
            return
        self.anchored.add(slot)
        tex = self.slot_tex(slot)
        table = self.o.u32(tex + 40)
        w, h = struct.unpack('<II', self.o.read(tex, 8))
        for i in range(self.o.u32(table)):
            entry = table + 4 + 36*i
            x, right, y, bottom = struct.unpack('<4h', self.o.read(entry + 28, 8))
            self.o.write(entry, struct.pack('<4f2h', (x+1)/w, (y+1)/h,
                         (right-1)/w, (bottom-1)/h, right-x-2, bottom-y-2))

    def flush(self):
        for suffix, fmt in (('', '<4f4B'), ('3', '<5f4B')):
            def addr(name):
                return self.sym('bh_' + name + suffix)
            n = self.o.u32(addr('num_polys'))
            if n:
                data = self.o.read(addr('gpu_buffer'), struct.calcsize(fmt)*4*n)
                vertices = list(struct.iter_unpack(fmt, data))
                for i in range(n):
                    self.log.append(('draw', self.bound, vertices[4*i:4*i+4]))
            self.o.write(addr('gpu_buffer_ptr'), struct.pack('<I', addr('gpu_buffer')))
            self.o.write(addr('indices_buffer_ptr'), struct.pack('<I', addr('index_buffer')))
            self.o.write(addr('num_polys'), bytes(4))

    def h_bind(self, args):
        self.flush()
        return super().h_bind(args)

    def upload(self, uc):
        sp = uc.reg_read(UC_ARM_REG_SP)
        w, h, fmt, kind, pixels = struct.unpack('<5I', self.o.read(sp, 20))
        assert pixels and 0 < w <= 2048 and 0 < h <= 2048
        self.fields[self.bound] = to_image(dict(w=w, h=h, data=self.o.read(pixels, w*h*2)))
        return 0

    def texture(self, slot):
        tex = self.slot_tex(slot)
        w, h = struct.unpack('<II', self.o.read(tex, 8))
        first = self.o.u32(tex + 32) + 1
        data = bytearray()
        i = first
        while len(data) < w*h*4:
            block = self.record(i)
            if len(data) == w*h*2 and len(block) != len(self.record(first)):
                break
            if not block:
                raise ValueError((slot, first, w, h))
            data.extend(block)
            i += 1
        if len(data) != w*h*4:
            data = data[:w*h*2]
        im = to_image(dict(w=w, h=h, data=bytes(data), bpp=len(data)//(w*h)))
        if slot in self.fields:
            im.paste(self.fields[slot], (1, 1))
        return im

    def capture(self, name):
        self.flush()
        self.render(self.ptr)
        self.flush()
        im = Image.new('RGBA', self.FRAMEBUFFER, 'black')
        cache = {}
        clip = None
        depth = 0
        for op in self.log:
            # Stage picker brackets its list with push/pop. Actual matrix
            # transformations still fall through to the unsupported-op check.
            if op[0] in ('glPushMatrix', 'glPopMatrix'):
                depth += 1 if op[0] == 'glPushMatrix' else -1
                assert depth >= 0
                continue
            if op[0] == 'scissor':
                x, y, w, h = op[1:]
                scissor = x, im.height-y-h, x+w, im.height-y
                continue
            if op == ('glEnable', '0xc11'):
                clip = scissor
                continue
            if op == ('glDisable', '0xc11'):
                clip = None
                continue
            if op[0] == 'fade':
                x, y, w, h = map(round, op[1:5])
                top, bottom = op[8:]
                fade = Image.new('RGBA', (w, h), op[5:8])
                fade.putalpha(Image.frombytes('L', (1, h), bytes(
                    round(top + (bottom-top)*(i+0.5)/h) for i in range(h))).resize((w, h)))
                im.alpha_composite(fade, (x, y))
                continue
            if op[0] == 'fill':
                x, y, w, h = map(round, op[1:5])
                if w > 0 and h > 0:
                    im.alpha_composite(Image.new('RGBA', (w, h), op[5:9]), (x, y))
                continue
            if op[0] != 'draw':
                raise ValueError(op)
            _, slot, vertices = op
            if slot not in cache:
                cache[slot] = self.texture(slot)
            tex = cache[slot]
            xs, ys = zip(*[(p[0], p[1]) for p in vertices])
            u, v = zip(*[(p[-6]*tex.width, p[-5]*tex.height) for p in vertices])
            x, y, right, bottom = map(round, (min(xs), min(ys), max(xs), max(ys)))
            box = tuple(map(round, (min(u), min(v), max(u), max(v))))
            if right <= x or bottom <= y or box[2] <= box[0] or box[3] <= box[1]:
                continue
            tile = tex.crop(box).resize((right-x, bottom-y))
            if (u[1]-u[0])*(xs[1]-xs[0]) < 0:
                tile = ImageOps.mirror(tile)
            if (v[2]-v[0])*(ys[2]-ys[0]) < 0:
                tile = ImageOps.flip(tile)
            tint = vertices[0][-4:]
            if min(tint) < 255:
                tile = ImageChops.multiply(tile, Image.new('RGBA', tile.size, tint))
            if clip is not None:
                left, upper = max(x, clip[0]), max(y, clip[1])
                right, bottom = min(right, clip[2]), min(bottom, clip[3])
                if left >= right or upper >= bottom:
                    continue
                tile = tile.crop((left-x, upper-y, right-x, bottom-y))
                x, y = left, upper
            im.alpha_composite(tile, (x, y))
        assert depth == 0 and clip is None
        im.convert('RGB').save(self.folder / (name + '.png'))

    def wait(self, frames):
        for _ in range(frames):
            self.process(self.ptr)

    def tap(self, x, y, dx=0):
        self.touch(self.ptr, x, y, 0)
        self.wait(2)
        if dx:
            self.touch(self.ptr, x+dx, y, 1)
        self.touch(self.ptr, x+dx, y, 2)
        self.wait(12)


def editor(clear):
    # 48278 dispatches the 46d2c board only for the standard phone.
    # 47cd0 selects a tool on press and edits the field on release.
    d = Phone('EditorGame')
    if clear:
        d.capture('Editor tools')
        d.tap(20, 25)
        assert d.o.u32(d.ptr + 0xbdc) == 0x20
        d.capture('Puzzle editor no mice')
        d.tap(260, 171)
        d.wait(30)
    for i, tool in enumerate(('Walls', 'Mice', 'Cats', 'Holes', 'Rockets', 'Solution'), 1):
        d.tap(24, 78+39*(i % 6))
        assert d.o.u32(d.ptr + 0xa20) == i % 6
        # The mouse goes right. Place the hole on its path for failure.
        y = 210 if i == 3 or (clear and i == 4) else 125
        d.tap(76+35*i, y, 0 if i in (4, 5) else 22)
        if clear:
            d.capture('Puzzle editor - ' + tool)
    d.tap(20, 25)
    assert d.o.u32(d.ptr + 0xa20) == 6
    d.wait(31)
    d.capture('Puzzle editor trial' if clear else 'Editor pit')
    d.wait(150)
    assert d.o.u32(d.ptr + 0xbdc) == (0x80 if clear else 0x40)
    d.capture('Editor solved' if clear else 'Editor failed')


def sounds():
    # 23b54 builds the sound items. 22dfc uses AppData+6d3c for text.
    d = Phone('HelpOptions')
    item = d.items(d.ptr)[1]
    d.tap(item[4]+item[6]//2, item[5]+item[7]//2)
    d.wait(93)
    d.capture('Sounds')


if __name__ == '__main__':
    OUT.mkdir(parents=True, exist_ok=True)
    sounds()
    editor(True)
    editor(False)
