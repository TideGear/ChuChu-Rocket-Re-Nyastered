"""Export Android image slots (the ids Render::drawImage takes) for the phone layout, by the game's own mapping.
AppData::loadResources creates the texture of slot k from two keys, image A[k] and frame table B[k], each passed through
AppData::getActualResourceID (device table: the phone table when AppData +0x697c != 0, the A800 table when it is 0).
The result is a record number: below 576 in the main pack, from 576 on in the language pack (record - 576).
The table addresses are read from the instructions of those two functions (Android 1.15: A 0x6486c, B 0x64b28,
phone 0x6acb8, A800 0x77b08); a library whose instructions differ is skipped.
usage: export_android_images.py <android build dir (main_png/, libccrjni/)> <libccrjni.so> <ret_all dir> [ids...]
Writes <ret_all>/phone_img/and_<id>.{tex,frames}.bin (main pack) or <ret_all>/phone_<lang>/img_<id>.{tex,frames}.bin."""
import glob, os, struct, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from PIL import Image
from export_android_ui import write_sheet
from extract_android import elf_symbols
import textures

BASE_RECORDS = 576
LOCALES = ('en', 'fr', 'de', 'es', 'it', 'ja')


def thumb_literal(d, at):
    """Value loaded by a Thumb 'ldr rX, [pc, #imm]' at address at (0x48xx..0x4fxx)."""
    op, = struct.unpack_from('<H', d, at)
    if op >> 11 != 0b01001:
        raise ValueError('not a pc-relative ldr at %#x' % at)
    return struct.unpack_from('<I', d, ((at + 4) & ~3) + (op & 0xff) * 4)[0]


def is_add_pc(d, at, reg):
    op, = struct.unpack_from('<H', d, at)
    return op == 0x4478 + reg   # add rX, pc


def tables(d):
    syms, _ = elf_symbols(d)
    res = syms['_ZN7AppData19getActualResourceIDEi'][0] & ~1
    load = syms['_ZN7AppData13loadResourcesEv'][0] & ~1
    # getActualResourceID: ldr r2,[pc] ; ... add r2,pc ; ldr r2,[r2] (phone) / ldr r3,[pc] ; add r3,pc ; ldr r3,[r3] (A800)
    if not (is_add_pc(d, res + 6, 2) and is_add_pc(d, res + 0x16, 3)):
        raise ValueError('getActualResourceID layout differs')
    got = lambda lit_at, add_at: struct.unpack_from('<I', d, thumb_literal(d, lit_at) + add_at + 4)[0]
    phone, a800 = got(res, res + 6), got(res + 0x14, res + 0x16)
    # loadResources: ldr r4,[pc] (+0x50) ; ldr r6,[pc] (+0x54) ; add r4,pc (+0x58) ; add r6,pc (+0x5e) ; adds r6,#0x3c
    if not (is_add_pc(d, load + 0x58, 4) and is_add_pc(d, load + 0x5e, 6)):
        raise ValueError('loadResources layout differs')
    a = thumb_literal(d, load + 0x50) + load + 0x58 + 4
    b = thumb_literal(d, load + 0x54) + load + 0x5e + 4 + 0x3c
    return a, b, phone, a800


def main(root, lib, out, ids):
    d = open(lib, 'rb').read()
    try:
        a, b, phone, _ = tables(d)
    except (ValueError, KeyError) as error:
        print('skipped', lib, error)
        return
    u = lambda at: struct.unpack_from('<I', d, at)[0]
    packs = {}
    def sheets(pack):
        if pack not in packs:
            base = os.path.join(root, 'libccrjni', pack)
            packs[pack] = {t['rec']: t for t in textures.textures(base)} if os.path.isfile(os.path.join(base, 'index.json')) else {}
        return packs[pack]
    for name, key, slot in (('font0', 0x121, 0), ('font1', 0x122, 1), ('font2', 0x123, 2)):  # Japanese uses slot 1
        rec = u(phone + 4 * key)
        frames_rec = u(phone + 4 * u(b + 4 * slot))
        src = os.path.join(root, 'libccrjni', 'main', '%04d.bin' % rec)
        frames_path = os.path.join(root, 'libccrjni', 'main', '%04d.bin' % frames_rec)
        if rec >= BASE_RECORDS or frames_rec >= BASE_RECORDS or not (os.path.isfile(src) and os.path.isfile(frames_path)):
            continue
        frames_data = open(frames_path, 'rb').read()
        if len(frames_data) < 4:
            continue
        count, = struct.unpack_from('<I', frames_data)
        if not count or len(frames_data) != 4 + 36 * count or os.path.getsize(src) != count:
            print('%s widths: frame count mismatch' % name)
            continue
        os.makedirs(os.path.join(out, 'phone_img'), exist_ok=True)
        open(os.path.join(out, 'phone_img', name + '_widths.bin'), 'wb').write(open(src, 'rb').read())
        print('%s widths: main record %d' % (name, rec))
    for slot in ids:
        image, frames = u(phone + 4 * u(a + 4 * slot)), u(phone + 4 * u(b + 4 * slot))
        if image < BASE_RECORDS:
            targets = [('main', image, frames, os.path.join(out, 'phone_img'), 'and_%d' % slot)]
        else:
            targets = [(loc, image - BASE_RECORDS, frames - BASE_RECORDS, os.path.join(out, 'phone_' + loc), 'img_%d' % slot) for loc in LOCALES]
        for pack, rec, frec, dest, name in targets:
            png = glob.glob(os.path.join(root, 'main_png', '*_rec%04d_*.png' % rec)) if pack == 'main' else []
            if png:
                img = Image.open(png[0])
            elif rec in sheets(pack):
                img = textures.to_image(sheets(pack)[rec])
            else:
                continue
            data = open(os.path.join(root, 'libccrjni', pack, '%04d.bin' % frec), 'rb').read()
            count, = struct.unpack_from('<I', data)
            if not count or len(data) != 4 + 36 * count:
                print('slot %#x: record %d is not a frame table' % (slot, frec))
                continue
            os.makedirs(dest, exist_ok=True)
            write_sheet(dest, name, img, [struct.unpack_from('<9f', data, 4 + 36 * i) for i in range(count)])
            print('slot %#x -> %s record %d (%dx%d, %d frames) -> %s' % (slot, pack, rec, img.size[0], img.size[1], count, os.path.join(os.path.basename(dest), name)))


if __name__ == '__main__':
    ids = [int(x, 0) for x in sys.argv[4:]] or [int(x, 0) for x in open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'android_image_ids.txt')).read().split()]
    main(sys.argv[1], sys.argv[2], sys.argv[3], ids)
