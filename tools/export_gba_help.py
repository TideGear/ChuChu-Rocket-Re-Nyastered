"""Export the pages of the GBA game's Help (a pretend home page): the part of the user's own ROM with their pictures, unchanged.
game/app/gba_help_mode.hpp draws it. Output stays in the cache (git-ignored). If the ROM does not match, no file is written and a note is returned."""
import hashlib, os, sys
START, END = 0x23d878, 0x338a00
MAPS, SHA = 0x310ab4, '7fc9ddd18362824bd515fcd2415adca743af54082dfdb3b7166b2c6461861cdf'   # palettes and pointer pictures, up to the characters of the Download corner
MAPS_END = 0x3119d4


def export(rom_path, out_path):
    def fail(why):
        if os.path.exists(out_path): os.remove(out_path)
        return 'GBA Help pages not exported: ' + why
    try:
        with open(rom_path, 'rb') as f: rom = f.read()
        if len(rom) < END: return fail('ROM too small (%d bytes)' % len(rom))
        if hashlib.sha256(rom[MAPS:MAPS_END]).hexdigest() != SHA: return fail('the pictures are not where they should be')
        with open(out_path + '.tmp', 'wb') as f: f.write(rom[START:END])
        os.replace(out_path + '.tmp', out_path); return None
    except OSError as e: return fail(str(e))


if __name__ == '__main__': print(export(sys.argv[1], sys.argv[2]) or 'ok ' + sys.argv[2])
