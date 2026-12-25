"""Export the GBA game's ending (staff roll, the words after it, the card for all 2500 puzzles): the part of the user's own ROM with their pictures, unchanged.
game/app/gba_ending_mode.hpp draws it. Output stays in the cache (git-ignored). If the ROM does not match, no file is written and a note is returned."""
import hashlib, os, sys
START, END = 0x350a38, 0x380518
SHA = 'd7e9d5dad200115c638cf83fd4885fe35de0b8996c03c38659020688ea02591d'


def export(rom_path, out_path):
    def fail(why):
        if os.path.exists(out_path): os.remove(out_path)
        return 'GBA ending not exported: ' + why
    try:
        with open(rom_path, 'rb') as f: rom = f.read()
        if hashlib.sha256(rom[START:END]).hexdigest() != SHA: return fail('the pictures are not where they should be')
        with open(out_path + '.tmp', 'wb') as f: f.write(rom[START:END])
        os.replace(out_path + '.tmp', out_path); return None
    except OSError as e: return fail(str(e))


if __name__ == '__main__': print(export(sys.argv[1], sys.argv[2]) or 'ok ' + sys.argv[2])
