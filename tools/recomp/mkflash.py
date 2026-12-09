"""Build a synthetic 128 KiB Dreamcast flash image for the recomp runtime's flash-ROM HLE (docs/recomp.md).
The game's own flash library (KATANA_FLASH partitions, 64-byte blocks, CRC16 over 62 bytes, a bitmap in the last block) refuses an
all-0xff flash, so this writes what a fresh console holds: the five partition headers, a factory block, and system-config records
(block id 5: date, language, audio, autostart). Layout (the part 0-4 {start, size}) matches the real chip: 64K,32K,8K,8K,16K sectors.
Output stays under local/. usage: mkflash.py [out.bin] [language 0 JP,1 EN,2 DE,3 FR,4 ES,5 IT]"""
import os, struct, sys
HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.dirname(os.path.dirname(HERE))
PARTS = {0: (0x1a000, 0x2000), 1: (0x18000, 0x2000), 2: (0x1c000, 0x4000), 3: (0x10000, 0x8000), 4: (0x00000, 0x10000)}
BLK = 64


def crc(b):
    n = 0xffff
    for x in b[:62]:
        n ^= x << 8
        for _ in range(8): n = ((n << 1) ^ 0x1021) & 0xffff if n & 0x8000 else (n << 1) & 0xffff
    return ~n & 0xffff


def build(lang=1):
    f = bytearray(b'\xff' * 0x20000)
    for p in (2, 3, 4):                       # block-allocated partitions: header block 'KATANA_FLASH____' + partition id + 0x00
        s, n = PARTS[p]; f[s:s + 16] = b'KATANA_FLASH____'; f[s + 16] = p; f[s + 17] = 0
        bm = (n + 0x7fff) // 0x8000                    # bitmap blocks at the end: bit 0 = allocated, LSB first
        last = s + n - bm * BLK
        f[last:last + bm * BLK] = b'\xff' * (bm * BLK)
    s, n = PARTS[2]
    for k in range(1, 9):                     # eight identical system-config records (block id 5), all marked allocated
        b = bytearray(b'\xff' * BLK); b[0:2] = struct.pack('<H', 5); b[2:6] = struct.pack('<I', 0x5e90eabc); b[6] = 0xff; b[7] = lang; b[8] = 0; b[9] = 1
        b[62:64] = struct.pack('<H', crc(b)); f[s + k * BLK:s + (k + 1) * BLK] = b
    f[s + n - BLK] = 0x00                     # first 8 data blocks allocated
    s, _ = PARTS[0]
    f[s:s + 0x40] = (b'00111Dreamcast  ' + b' ' * 32 + b'19970200').ljust(0x40, b'\xff')
    f[s + 0x56:s + 0x5e] = bytes.fromhex('d02f800417c324ad')   # a fixed fake console id
    return bytes(f)


if __name__ == '__main__':
    out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, 'local/recomp/flash.bin')
    os.makedirs(os.path.dirname(out), exist_ok=True)
    open(out, 'wb').write(build(int(sys.argv[2]) if len(sys.argv) > 2 else 1)); print('wrote', os.path.relpath(out, ROOT))
