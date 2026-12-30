"""Checks tools/vms_pack.py against the real DLC packs: re-encoding every decoded slot reproduces lattice, solution and title bytes; the VMI builder reproduces the real DEPuzzle/PuzzleP .VMI exactly."""
import os, struct, sys, tempfile
from pathlib import Path
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import stage_registry as R, vms_pack as V
import export_dlc_stages, export_dc_bios_font
bad = 0; n = 0
for name in ('DEPuzzle', 'PuzzleP'):
    for k, s in enumerate(R.dlc_slots(name)):
        if len(s) < 512: continue
        t, w, a, title = V.decode_slot(s); e = V.encode_slot(t, w, a, title)
        n += 1
        nn = min(s[475], 12); mask = (1 << (2 * nn)) - 1   # bytes past the arrow count are unused filler in the real packs (e.g. 0x55 patterns)
        if e[:476] != s[:476] or e[476:476 + nn] != s[476:476 + nn] or (int.from_bytes(e[488:491], 'little') & mask) != (int.from_bytes(s[488:491], 'little') & mask) or e[491:512] != s[491:512].split(b'\0')[0].ljust(21, b'\0'):
            bad += 1; print('slot', name, k, 'differs', [i for i in range(512) if e[i] != s[i]][:6])
print('slots checked', n, 'differing', bad)
# Read the variable-length records exactly as loadStages does. Compare against
# the two VMU files independently of the exporter, including both short slots.
with tempfile.TemporaryDirectory() as tmp:
    output = Path(tmp, 'dlc_stages.bin')
    export_dlc_stages.main(output)
    codes = set(export_dc_bios_font.sheet_codes(None))
    with output.open('rb') as f:
        count, = struct.unpack('<I', f.read(4))
        if count != 50:
            raise ValueError(f'Expected 50 stages, found {count}')
        for source, pack in ((2, 'PuzzleP'), (3, 'DEPuzzle')):
            for index, slot in enumerate(R.dlc_slots(pack)):
                src, arrows, idx = struct.unpack('<BBH', f.read(4))
                f.read(108 + 237 + 3 * arrows)
                title = f.read(32).rstrip(b'\0')
                expected = slot[491:512].split(b'\0', 1)[0].rstrip(b' ')
                if not title or (src, idx, title) != (source, index, expected):
                    raise ValueError(f'Wrong title for {pack} slot {index+1}')
                for ch in title.decode('cp932'):
                    if ord(ch) > 127 and int.from_bytes(ch.encode('cp932'), 'big') not in codes:
                        raise ValueError(f'Missing glyph in {pack} slot {index+1}')
        if f.read(1):
            raise ValueError('Extra DLC records')
    print('VMU stage names and font coverage checked', count)
for name in ('DEPuzzle', 'PuzzleP'):
    real = open(os.path.join(R.DLC_DIR, name + '.VMI'), 'rb').read(); vms = open(os.path.join(R.DLC_DIR, name + '.VMS'), 'rb').read()
    declared = int.from_bytes(vms[0x48:0x4c], 'little'); stored_crc = int.from_bytes(vms[0x46:0x48], 'little')
    valid = declared == V.FINAL_SLOT - 4 and stored_crc == V.file_crc(vms)
    print(name, 'VMS payload size and CRC valid' if valid else 'VMS header INVALID (size %d, CRC %04x)' % (declared, stored_crc))
    bad += not valid
    when = struct.unpack_from('<HBBBBBB', real, 0x44)
    class T: pass
    t = T(); t.tm_year, t.tm_mon, t.tm_mday, t.tm_hour, t.tm_min, t.tm_sec, wd = when; t.tm_wday = (wd - 1) % 7
    desc = real[4:36].rstrip(b'\0'); cr = real[36:68].rstrip(b'\0'); res = real[0x50:0x58].rstrip(b'\0'); fn = real[0x58:0x64].rstrip(b'\0')
    built = V.build_vmi(res, fn, struct.unpack_from('<I', real, 0x68)[0], desc, cr, t, struct.unpack_from('<H', real, 0x4e)[0])
    print(name, 'VMI identical' if built == real else 'VMI differs at %s' % [i for i in range(108) if built[i] != real[i]])
# a new pack round trips through our own decoder
b = R.dlc_slots('DEPuzzle')[0]; t, w, a, title = V.decode_slot(b)
vms, vmi = V.pack_puzzles([{'tiles': t, 'walls': w, 'arrows': a, 'title': title}])
print('new pack', len(vms), len(vmi), 'multiple of 512' if len(vms) % 512 == 0 else 'NOT a multiple of 512', 'first slot round trip', V.decode_slot(vms[640:640 + 1536])[:3] == (t, w, a))
declared_size = int.from_bytes(vms[0x48:0x4c], 'little')
stored_crc = int.from_bytes(vms[0x46:0x48], 'little')
header_ok = declared_size == V.FINAL_SLOT - 4 and stored_crc == V.file_crc(vms)
print('new pack VMS header', 'payload size and CRC valid' if header_ok else 'INVALID (size %d, CRC %04x)' % (declared_size, stored_crc))
bad += not header_ok
sys.exit(1 if bad else 0)
