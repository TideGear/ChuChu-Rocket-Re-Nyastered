"""Export the GBA roulette labels (Japanese, then English) from the user's own ROM to one raw file.
Layout: u32 width 128, u32 height 576 (little endian), then RGBA rows (alpha 255).
24 labels of 128x24 stacked: the 12 Japanese first, then the 12 English, in ROM order.
Each label is 16x3 tiles of 8x8, 4bpp, tiles row-major, low nibble = left pixel.
Pointers at 0x90ad4 (one per language) point to LZ77 blocks (type 0x10) of 0x4800 bytes.
Palettes: 3 banks of 16 BGR555 colours at 0x90adc. Label i uses bank map[i] >> 12, map at 0x90cbc.
Output stays in the cache (git-ignored): derived from the user's own ROM.
If the ROM does not match, no file is written, any stale file is removed, and export returns a note."""
import os, struct, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gba_lz import lz77

POINTERS, PALETTES, BANK_MAP = 0x90ad4, 0x90adc, 0x90cbc
ROM_BASE, LABEL_BYTES, LABELS, W, H = 0x08000000, 0x4800, 12, 128, 24


def export(rom_path, out_path):
    """Write out_path and return None, or return a note (and leave no file) when the ROM does not match."""
    def fail(why):
        if os.path.exists(out_path):
            os.remove(out_path)
        return 'GBA roulette labels not exported: ' + why
    try:
        rom = open(rom_path, 'rb').read()
        if len(rom) < BANK_MAP + 2 * LABELS:
            return fail('ROM too small (%d bytes)' % len(rom))
        pal = [struct.unpack_from('<H', rom, PALETTES + 2 * i)[0] for i in range(48)]
        banks = [struct.unpack_from('<H', rom, BANK_MAP + 2 * i)[0] >> 12 for i in range(LABELS)]
        if any(b > 2 for b in banks):
            return fail('palette bank out of range')
        image = bytearray(8 + W * H * LABELS * 2 * 4)
        struct.pack_into('<II', image, 0, W, H * LABELS * 2)
        for lang in range(2):
            ptr = struct.unpack_from('<I', rom, POINTERS + 4 * lang)[0]
            if ptr >> 24 != ROM_BASE >> 24 or (ptr - ROM_BASE) + 4 > len(rom):
                return fail('pointer 0x%x at 0x%x is not a ROM address' % (ptr, POINTERS + 4 * lang))
            got = lz77(rom, ptr - ROM_BASE)
            if got is None or len(got[0]) != LABEL_BYTES:
                return fail('block at 0x%x is not a %d-byte LZ77 block' % (ptr, LABEL_BYTES))
            block = got[0]
            for i in range(LABELS):
                n = lang * LABELS + i
                colours = pal[banks[i] * 16:banks[i] * 16 + 16]
                tile_bytes = block[i * 1536:(i + 1) * 1536]
                for t in range(48):
                    tx, ty = t % 16, t // 16
                    for y in range(8):
                        for x in range(8):
                            b = tile_bytes[t * 32 + y * 4 + x // 2]
                            c = colours[(b & 15) if x % 2 == 0 else (b >> 4)]
                            r, g, bl = c & 31, (c >> 5) & 31, (c >> 10) & 31
                            o = 8 + ((n * H + ty * 8 + y) * W + tx * 8 + x) * 4
                            image[o:o + 4] = bytes((r * 255 // 31, g * 255 // 31, bl * 255 // 31, 255))
        tmp = out_path + '.tmp'
        with open(tmp, 'wb') as f:
            f.write(image)
        os.replace(tmp, out_path)
        return None
    except (OSError, struct.error, IndexError, ValueError) as e:
        return fail(str(e))


if __name__ == '__main__':
    note = export(sys.argv[1], sys.argv[2])
    print(note or 'ok ' + sys.argv[2])
