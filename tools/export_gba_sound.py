"""Export the GBA version's tunes and sounds: the part of the user's own ROM that holds its songs, instruments and samples, unchanged.
game/app/gba_sound.hpp plays it. Output stays in the cache (git-ignored). If the ROM does not match, no file is written and a note is returned."""
import os, struct, sys
START, END, SONGS, COUNT = 0x28a00, 0x82200, 0x29858, 83


def export(rom_path, out_path):
    def fail(why):
        if os.path.exists(out_path): os.remove(out_path)
        return 'GBA music not exported: ' + why
    try:
        with open(rom_path, 'rb') as f: rom = f.read()
        if len(rom) < END: return fail('ROM too small (%d bytes)' % len(rom))
        if rom[0x28ba0:0x28ba8] != bytes(range(8)): return fail('the sound tables are not where they should be')
        for n in range(COUNT):
            at = struct.unpack_from('<I', rom, SONGS + 8 * n)[0] - 0x08000000
            if not START <= at < END - 8: return fail('song %d is outside the sound data' % n)
        with open(out_path + '.tmp', 'wb') as f: f.write(rom[START:END])
        os.replace(out_path + '.tmp', out_path); return None
    except OSError as e: return fail(str(e))


if __name__ == '__main__': print(export(sys.argv[1], sys.argv[2]) or 'ok ' + sys.argv[2])
