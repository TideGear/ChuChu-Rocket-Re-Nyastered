"""Export the six ready-made characters of the GBA game's Download corner (Help) from the user's own ROM.
ROM file offset 0x3119D4, 0x248 bytes each, in the order of the page: Sonic Team Original 1 mice, 1 cats, 2 mice, 2 cats, 3 mice, 3 cats.
A record: name (20 halfwords: ASCII - 0x20, then kana), 16 BGR555 colours, four 16x16 boxes of 4bpp tiles (low nibble = left pixel).
Output: six files of the game's own character format (game/core/gba_char_edit.hpp) one after another: 2 header halfwords (1, 1),
16 colours, the boxes by rows, and 20 name bytes. The Japanese half of a name, in brackets, is left out: the port's fonts have no kana.
If the ROM does not match, no file is written, any stale file is removed, and export returns a note."""
import os, struct, sys

TABLE, RECORD, COUNT, NAME = 0x3119D4, 0x248, 6, 20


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


if __name__ == '__main__':
    note = export(sys.argv[1], sys.argv[2])
    print(note or 'ok ' + sys.argv[2])
