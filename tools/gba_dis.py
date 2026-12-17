"""Thumb disassembly of a GBA ROM range with pc-relative literal loads resolved (data is skipped, not decoded).
usage: gba_dis.py <start hex rom offset> <end hex rom offset> [rom]"""
import sys, glob, struct, os
from capstone import Cs, CS_ARCH_ARM, CS_MODE_THUMB
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
rom = open(sys.argv[3] if len(sys.argv) > 3 else glob.glob(os.path.join(ROOT, 'analysis', 'extracted', 'gba', '*.gba'))[0], 'rb').read()
md = Cs(CS_ARCH_ARM, CS_MODE_THUMB); md.skipdata = True
a, b = int(sys.argv[1], 16) & 0xffffff, int(sys.argv[2], 16) & 0xffffff
for i in md.disasm(rom[a:b], 0x08000000 + a):
    s = i.op_str
    if i.mnemonic == 'ldr' and '[pc' in s:
        off = int(s.split('#')[-1].rstrip(']'), 16) if '#' in s else 0
        ad = ((i.address + 4) & ~3) + off - 0x08000000
        if 0 <= ad < len(rom) - 3: s += ' ; =%#x' % struct.unpack_from('<I', rom, ad)[0]
    print('%08x %-7s %s' % (i.address, i.mnemonic, s))
