"""Export the six ready-made characters of the GBA game's Download corner (Help) from the user's own ROM.
ROM file offset 0x3119D4, 0x248 bytes each, in the order of the page: Sonic Team Original 1 mice, 1 cats, 2 mice, 2 cats, 3 mice, 3 cats.
A record: name (20 halfwords: ASCII - 0x20, then kana), 16 BGR555 colours, four 16x16 boxes of 4bpp tiles (low nibble = left pixel).
Output: six files of the game's own character format (game/core/gba_char_edit.hpp) one after another: 2 header halfwords (1, 1),
16 colours, the boxes by rows, and 20 name bytes. The Japanese half of a name, in brackets, is left out: the port's fonts have no kana.
If the ROM does not match, no file is written, any stale file is removed, and export returns a note."""
import hashlib, os, struct, sys
from gba_lz import lz77

TABLE, RECORD, COUNT, NAME = 0x3119D4, 0x248, 6, 20
PICTURES = {   # 16x16 OBJ, four 4bpp tiles, not compressed: tiles, palette, SHA-256 of the tiles
    'pencil.bin': (0x1F9228, 0x1F9BE0, '9eb4a13398fa3ac2ca210c8e6c173a7f92813ced4da954a9ddbd1370e6853e00'),   # Character Edit, Write
    'hand.bin': (0x310D54, 0x310C34, '2947b4756a0f88072092397dba4a454f303a450eb1cd5a615a7f38ec22d3fba1'),   # the pointer of Help's pretend home page over a button (0x310CD4: its arrow elsewhere)
}


BUBBLE = (0x86014, 0x84234, '80cbbe74332fcaad3611bb29180d038fc30c37a680e6b8e1e129aa4be4496e50')   # special Mouse Mania's "Special!": LZ77 block of 32 tiles, two 32x32 OBJ side by side (also at 0x3E2C20), palette, SHA-256 of the tiles


def export(rom_path, out_path):
    """Write out_path and return None, or return a note (and leave no file) when the ROM does not match."""
    def fail(why):
        if os.path.exists(out_path):
            os.remove(out_path)
        return 'GBA characters not exported: ' + why
    try:
        with open(rom_path, 'rb') as f:
            rom = f.read()
        if len(rom) < TABLE + COUNT * RECORD:
            return fail('ROM too small (%d bytes)' % len(rom))
        out = bytearray()
        for n in range(COUNT):
            at = TABLE + n * RECORD
            codes = struct.unpack_from('<20H', rom, at)
            name = ''.join(chr(c + 0x20) if c < 0x5F else '?' for c in codes).split('(')[0].strip()
            if not name.isalpha():
                return fail('no name at 0x%x' % at)
            tiles = rom[at + 72:at + RECORD]
            out += struct.pack('<2H', 1, 1) + rom[at + 40:at + 72]
            for box in range(4):
                for y in range(16):
                    for half in range(2):
                        o = box * 128 + (y // 8 * 2 + half) * 32 + y % 8 * 4
                        out += tiles[o:o + 4]
            out += name.encode('ascii')[:NAME].ljust(NAME, b'\0')
        tmp = out_path + '.tmp'
        with open(tmp, 'wb') as f:
            f.write(out)
        os.replace(tmp, out_path)
        return None
    except (OSError, struct.error, IndexError, ValueError) as e:
        return fail(str(e))


def palette(rom, at):
    return [bytes((v >> s & 31) * 255 // 31 for s in (0, 5, 10)) for v in struct.unpack_from('<16H', rom, at)]


def export_pictures(rom_path, out_dir):
    """The two sprites above as 16x16 RGBA rows and the bubble as 64x32, color 0 see-through. Same rule as export for a ROM that does not match."""
    try:
        with open(rom_path, 'rb') as f:
            rom = f.read()
    except OSError as e:
        return str(e)
    notes = []
    for name, (at, colors, sha) in PICTURES.items():
        path, tiles = os.path.join(out_dir, name), rom[at:at + 128]
        if hashlib.sha256(tiles).hexdigest() != sha or len(rom) < colors + 32:
            if os.path.exists(path):
                os.remove(path)
            notes.append('GBA picture not exported: no %s at 0x%x' % (name, at))
            continue
        pal = palette(rom, colors)
        out = bytearray()
        for y in range(16):
            for x in range(16):
                c = tiles[(y // 8 * 2 + x // 8) * 32 + y % 8 * 4 + x % 8 // 2] >> (4 * (x & 1)) & 15
                out += pal[c or 1] + bytes((255 if c else 0,))   # see-through parts take the outline's color, not the marker green
        with open(path + '.tmp', 'wb') as f:
            f.write(out)
        os.replace(path + '.tmp', path)
    path, (at, colors, sha) = os.path.join(out_dir, 'special.bin'), BUBBLE
    block = lz77(rom, at) if at + 4 < len(rom) else None
    if not block or hashlib.sha256(block[0]).hexdigest() != sha or len(rom) < colors + 32:
        if os.path.exists(path):
            os.remove(path)
        notes.append('GBA picture not exported: no special.bin at 0x%x' % at)
    else:
        pal, out = palette(rom, colors), bytearray()
        for y in range(32):
            for x in range(64):
                c = block[0][(x // 32 * 16 + y // 8 * 4 + x % 32 // 8) * 32 + y % 8 * 4 + x % 8 // 2] >> (4 * (x & 1)) & 15
                out += pal[c or 1] + bytes((255 if c else 0,))
        with open(path + '.tmp', 'wb') as f:
            f.write(out)
        os.replace(path + '.tmp', path)
    return '; '.join(notes) or None


if __name__ == '__main__':
    note = export(sys.argv[1], sys.argv[2])
    print(note or 'ok ' + sys.argv[2])
    if len(sys.argv) > 3:
        print(export_pictures(sys.argv[1], sys.argv[3]) or 'ok ' + sys.argv[3])
