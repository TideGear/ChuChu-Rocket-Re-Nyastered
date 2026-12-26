"""Export the Android phone's screens in the form of tools/export_retina_images.py, so that the port's phone screens also work with only the Android game's files.
Android 1.15 has the iPhone's picture slots, texts and layout numbers in the same order; its phone art is drawn for 480 x 320, the screens here for 960 x 640.
usage: export_android_phone.py <android build dir (libccrjni/)> <libccrjni.so> <ret_all dir>
Writes <ret_all>/phone_and/img_<id>.{tex,frames}.bin, phone_and_<lang>/img_<id>..., tilemap<k>.bin, font<k>_widths.bin, text_<lang>.bin and layout.bin."""
import json, os, struct, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import textures
from export_android_images import BASE_RECORDS, LOCALES, tables
from export_android_ui import write_sheet
from extract_android import elf_symbols

SLOTS = 175
SAME_SIZE = {0, 1, 2, 7, 8, 9, 0xa, 0xb, 0x32, 0x6e, 0x6f, 0x71, 0x7c, 0x7d, 0x9f, 0xa2, 0xa3, 0xa4, 0xa5, 0xa7, 0xac}   # fonts and effects: as large as the iPhone's, and drawn at the iPhone's scale here
BACKGROUNDS = {6: 0xc, 7: 0x10, 8: 0x1a, 9: 0x24}   # tile map: its slot; one whole picture on Android
SCALES = {0x10, 0x14, 0x44, 0x4c, 0x54, 0x148, 0x1a0, 0x214, 0x220, 0x318, 0x404, 0x47c, 0x4a0, 0x4a4, 0x4b4, 0x54c, 0x550, 0x57c, 0x580, 0x584, 0x594, 0x5a8, 0x5ac, 0x5d0, 0x5d4, 0x5e8, 0x688, 0x6dc, 0x6e4, 0x704, 0x770, 0x774, 0x7b4}   # layout numbers that are sizes of 1, not places
FIRST_TEXT, TEXTS = 124, 287


def doubled(frame):   # size, box and anchor; the loader takes two off the size for the empty edge
    v = list(struct.unpack('<4f10h', frame))
    v[4:6] = [2 * n - 2 if n > 1 else n for n in v[4:6]]
    v[6:10] = [2 * n for n in v[6:10]]
    return struct.pack('<4f10h', *v)


def main(root, lib, out):
    d = open(lib, 'rb').read()
    try:
        a, b, phone, _ = tables(d)
        at, size = elf_symbols(d)[0]['dataPhone']
    except (ValueError, KeyError) as error:
        print('skipped', lib, error)
        return
    u = lambda o: struct.unpack_from('<I', d, o)[0]
    base = os.path.join(root, 'libccrjni'); dest = os.path.join(out, 'phone_and'); os.makedirs(dest, exist_ok=True); packs = {}; written = 0
    def sheets(pack):
        if pack not in packs: packs[pack] = {t['rec']: t for t in textures.textures(os.path.join(base, pack))} if os.path.isfile(os.path.join(base, pack, 'index.json')) else {}
        return packs[pack]
    for slot in range(SLOTS):
        if max(u(a + 4 * slot), u(b + 4 * slot)) > 1000: continue
        image, frames = u(phone + 4 * u(a + 4 * slot)), u(phone + 4 * u(b + 4 * slot))
        targets = [('main', image, frames, dest)] if image < BASE_RECORDS else [(lang, image - BASE_RECORDS, frames - BASE_RECORDS, os.path.join(out, 'phone_and_' + lang)) for lang in LOCALES]
        for pack, rec, frec, where in targets:
            table = os.path.join(base, pack, '%04d.bin' % frec); sheet = sheets(pack).get(rec)
            if not sheet or not os.path.isfile(table): continue
            data = open(table, 'rb').read(); n = struct.unpack_from('<I', data)[0] if len(data) >= 4 else 0
            if not n or len(data) != 4 + 36 * n: continue
            os.makedirs(where, exist_ok=True); written += 1
            rows = [data[4 + 36 * i:40 + 36 * i] for i in range(n)]
            write_sheet(where, 'img_%d' % slot, textures.to_image(sheet), rows if slot in SAME_SIZE else [doubled(r) for r in rows])
    record = lambda k: open(os.path.join(base, 'main', '%04d.bin' % u(phone + 4 * k)), 'rb').read()
    for k in range(2):   # the list's and the picture's box
        data = record(0x11e + k); w, h, tw, th = struct.unpack_from('<4I', data)
        open(os.path.join(dest, 'tilemap%d.bin' % k), 'wb').write(struct.pack('<4I', w, h, 2 * tw, 2 * th) + data[16:])
    for k in BACKGROUNDS: open(os.path.join(dest, 'tilemap%d.bin' % k), 'wb').write(struct.pack('<6I', 1, 1, 960, 640, 1, 0))
    for k in range(3): open(os.path.join(dest, 'font%d_widths.bin' % k), 'wb').write(record(0x121 + k))
    for lang in LOCALES:
        paths = [os.path.join(base, lang, '%04d.bin' % (FIRST_TEXT + k)) for k in range(TEXTS)]
        if not all(os.path.isfile(p) for p in paths): continue
        with open(os.path.join(dest, 'text_%s.bin' % lang), 'wb') as f:
            f.write(struct.pack('<I', TEXTS))
            for p in paths:
                data = open(p, 'rb').read(); codes = list(struct.unpack('<%dH' % (len(data) // 2), data[:len(data) // 2 * 2])) if lang == 'ja' else list(data)
                if 0 in codes: codes = codes[:codes.index(0)]
                text = []; i = 0
                while i < len(codes):   # a written \n is a line break
                    if lang == 'ja' and codes[i:i + 2] == [0x5c, 0x6e]: text.append(10); i += 2
                    else: text.append(codes[i]); i += 1
                f.write(struct.pack('<H%dH' % len(text), len(text), *text))
    numbers = [struct.unpack_from('<f', d, at + o)[0] for o in range(0, 0x800, 4)]
    with open(os.path.join(dest, 'layout.bin'), 'wb') as f: f.write(struct.pack('<512f', *[n if 4 * i in SCALES else 2 * n for i, n in enumerate(numbers)]))
    print('%d Android phone pictures' % written)


if __name__ == '__main__':
    main(*sys.argv[1:4])
