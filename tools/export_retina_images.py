"""Export the iPhone Retina image slots (iOS 1.1 / 1.1.2, pack ccrret) for the phone layout, by the game's own mapping.
AppData::loadResources creates the texture of slot k from two keys, image A[k] and frame table B[k], each passed through
AppData::getActualResourceID (table _ccrret_res on Retina iPhones). The slots are the ones Android's phone layout uses
(export_android_images.py), mostly at twice the size; the layout itself is the game's own 960x640 one.
A record number past the main pack's count is a record of the language pack.
The table addresses are read from loadResources' own instructions; a program whose instructions differ is skipped.
usage: export_retina_images.py <thin armv7> <extracted ccrret dir> <ret_all dir> [ids...]
Writes <ret_all>/phone_ret/img_<id>.{tex,frames}.bin and <ret_all>/phone_ret_<lang>/img_<id>.{tex,frames}.bin, the tile maps
phone_ret/tilemap<k>.bin (u32 width, height, tile width, tile height, frames, then a tile per cell: frame, bit 30 = mirrored, bit 29 = upside down) the font widths phone_ret/font<slot>_widths.bin
the text phone_ret/text_<lang>.bin (u32 count, then u16 length and u16 characters each) and the layout numbers phone_ret/layout.bin."""
import json, os, struct, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from export_android_ui import write_sheet
from macho import Macho
import textures as T

LAYOUT_AT, LAYOUT_SIZE = 0x70, 0x800
LAYOUT_MARK = struct.pack('<11f', 96, 132, 0, 112, 12, 140, 14, 0, 112, 56, 180)   # crowns, win rockets and score panels of the Battle HUD: only the Retina layout has them
LANGS = ('en', 'fr', 'de', 'es', 'it', 'ja')
MOV_R3 = {11: 0x465B, 10: 0x4653}   # mov r3, fp / mov r3, sl


class Tables:
    def __init__(self, thin, count):
        self.m = Macho(thin); self.count = count; self.syms = {n: a for n, a, _, _ in self.m.syms}
        load = self.syms['__ZN7AppData13loadResourcesEv'] & ~1
        body = struct.unpack('<94H', self.read(load, 188))
        literal, found, slots = {}, [], 0
        for i in range(len(body) - 2):
            if body[i] == 0xF8DF:   # ldr.w rX, [pc, #imm]
                literal[body[i + 1] >> 12] = self.u32(((load + 2 * i + 4) & ~3) + (body[i + 1] & 0xFFF))
            for reg, mov in MOV_R3.items():   # mov r3, rX ; add r3, pc
                if body[i] == mov and body[i + 1] == 0x447B and reg in literal:
                    found.append((literal[reg] + load + 2 * (i + 1) + 4) & 0xFFFFFFFF)
            if body[i] in (0xF1B6, 0xF5B6) and body[i + 1] & 0x8F00 == 0x0F00 and len(found) == 2 and not slots:   # cmp.w r6, #slots * 4
                imm = (body[i + 1] >> 12 & 7) << 8 | (body[i + 1] & 0xFF); value = 0x80 | imm & 0x7F; turn = imm >> 7 | (body[i] >> 10 & 1) << 4
                slots = ((value >> turn | value << (32 - turn)) & 0xFFFFFFFF) // 4
        if len(found) != 2 or not 170 <= slots <= 180:
            raise ValueError('loadResources layout differs')
        self.slots = slots
        self.image, self.frame = (struct.unpack('<%di' % slots, self.read(a, 4 * slots)) for a in found)
        self.resource = self.syms['_ccrret_res']
        maps = struct.unpack('<40H', self.read(self.syms['__ZN7AppData12loadTileMapsEv'] & ~1, 80))
        second = [maps[i + 1] & 0xFF for i in range(39) if maps[i] == 0xF240 and maps[i + 1] >> 8 == 0x11]   # movw r1, #key: the second of three tile maps, whose keys are odd ones out by version (1.1: 0x133, 1.1.2: 0x11f); the three fonts follow
        if len(second) != 1:
            raise ValueError('loadTileMaps layout differs')
        self.first_map = 0x100 + second[0] - 1
    def read(self, a, n):
        for _, vm, size, offset, _ in self.m.segs:
            if vm <= a < vm + size: return self.m.d[offset + a - vm:offset + a - vm + n]
        raise ValueError('address %#x outside the program' % a)
    def u32(self, a): return struct.unpack('<I', self.read(a, 4))[0]
    def record(self, key): return self.u32(self.resource + 4 * key)


def layout(program):   # the struct CoreSettingsInit selects for a Retina iPhone (1.1.2: 0x1324a8), found by its Battle HUD numbers
    at = program.find(LAYOUT_MARK)
    return program[at - LAYOUT_AT:at - LAYOUT_AT + LAYOUT_SIZE] if at >= LAYOUT_AT and program.count(LAYOUT_MARK) == 1 else None


def main(thin, pack, out, ids):
    count = len(json.load(open(os.path.join(pack, 'index.json')))['records'])
    try:
        t = Tables(thin, count)
    except (ValueError, KeyError) as error:
        print('skipped', thin, error)
        return
    sheets = {}
    def records(folder):
        if folder not in sheets: sheets[folder] = {x['rec']: x for x in T.textures(folder)} if os.path.isfile(os.path.join(folder, 'index.json')) else {}
        return sheets[folder]
    dest = os.path.join(out, 'phone_ret'); os.makedirs(dest, exist_ok=True); written = 0
    for slot in ids or range(t.slots):
        image, frames = t.record(t.image[slot]), t.record(t.frame[slot])
        targets = [(pack, image, frames, dest)] if image < count else [(pack + '_' + lang, image - count, frames - count, os.path.join(out, 'phone_ret_' + lang)) for lang in LANGS]
        for folder, rec, frec, where in targets:
            sheet = records(folder).get(rec); table = os.path.join(folder, '%04d.bin' % frec)
            if not sheet or frec < 0 or not os.path.isfile(table): continue
            data = open(table, 'rb').read(); n = struct.unpack_from('<I', data)[0] if len(data) >= 4 else 0
            if not n or len(data) != 4 + 36 * n:
                print('slot %#x: record %d is not a frame table' % (slot, frec)); continue
            os.makedirs(where, exist_ok=True); written += 1
            write_sheet(where, 'img_%d' % slot, T.to_image(sheet), [data[4 + 36 * i:40 + 36 * i] for i in range(n)])
    for k in (0, 1, 2, 6, 7, 8, 9):   # AppData::loadTileMaps (0..2: the box frames); 6..9 = the backgrounds of Title, Menu, Options and Help, Stage Select
        rec = t.record(t.first_map + k)
        if rec < count: open(os.path.join(dest, 'tilemap%d.bin' % k), 'wb').write(open(os.path.join(pack, '%04d.bin' % rec), 'rb').read())
    for slot in range(3):   # AppData::loadStrings: the fonts' glyph widths
        rec = t.record(t.first_map + 3 + slot)
        if rec < count: open(os.path.join(dest, 'font%d_widths.bin' % slot), 'wb').write(open(os.path.join(pack, '%04d.bin' % rec), 'rb').read())
    first, number = t.u32(t.syms['_ccrret_first_string']) - count, t.u32(t.syms['_ccrret_num_strings'])
    for lang in LANGS:   # the game's own text in its order (1.1.2: key 0x18e = 0, "Tutorial"): bytes of the glyph sheet, 16-bit in Japanese
        paths = [os.path.join(pack + '_' + lang, '%04d.bin' % (first + k)) for k in range(number)]
        if not all(os.path.isfile(p) for p in paths): continue
        with open(os.path.join(dest, 'text_%s.bin' % lang), 'wb') as f:
            f.write(struct.pack('<I', number))
            for p in paths:
                data = open(p, 'rb').read(); codes = list(struct.unpack('<%dH' % (len(data) // 2), data[:len(data) // 2 * 2])) if lang == 'ja' else list(data)
                if 0 in codes: codes = codes[:codes.index(0)]
                if lang == 'ja':   # AppData::loadStrings: a written \\n is a line break
                    while any(codes[i:i + 2] == [0x5c, 0x6e] for i in range(len(codes))): i = next(i for i in range(len(codes)) if codes[i:i + 2] == [0x5c, 0x6e]); codes[i:i + 2] = [10]
                f.write(struct.pack('<H%dH' % len(codes), len(codes), *codes))
    numbers = layout(open(thin, 'rb').read())
    if numbers:
        with open(os.path.join(dest, 'layout.bin'), 'wb') as f: f.write(numbers)
    print('%d slots, %d pictures, %d texts' % (t.slots, written, number))


if __name__ == '__main__':
    main(sys.argv[1], sys.argv[2], sys.argv[3], [int(x, 0) for x in sys.argv[4:]])
