"""Build a sector-addressable ISO9660 data track from the user's extracted Dreamcast files, for the recomp runtime's GD-ROM HLE
(docs/recomp.md). The original game reads its disc by sector through BIOS calls and parses ISO9660 itself, so the runtime serves
sectors of this image. Output stays under local/ (it holds the user's own data).

usage: mkdisc.py [files dir] [out.iso]   -> out.iso, out.iso.json (path -> start sector, size)"""
import json, os, struct, sys
HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
SECTOR = 2048
BASE = 45000   # the high-density track starts at LBA 45000 and its ISO9660 extents are absolute, so GDFS finds the root at LBA 45000+x


def both32(v): return struct.pack('<I', v) + struct.pack('>I', v)
def both16(v): return struct.pack('<H', v) + struct.pack('>H', v)
def date7(): return bytes([126, 12, 8, 0, 0, 0, 0])   # 2026-12-08


def record(name, extent, size, is_dir):
    extent += BASE if extent else 0
    nm = name if isinstance(name, bytes) else name.encode('ascii')
    n = 33 + len(nm); pad = n & 1
    return struct.pack('<BB', n + pad, 0) + both32(extent) + both32(size) + date7() + struct.pack('<BBB', 2 if is_dir else 0, 0, 0) + both16(1) + struct.pack('<B', len(nm)) + nm + b'\0' * pad


def build(src, out):
    dirs = []   # (path tuple, [(name, is_dir, fullpath)])
    def walk(path):
        ents = []
        for nm in sorted(os.listdir(os.path.join(src, *path)), key=lambda s: s.upper()):
            full = os.path.join(src, *path, nm); ents.append((nm.upper(), os.path.isdir(full), full))
        dirs.append((path, ents))
        for nm, isd, _ in ents:
            if isd: walk(path + (nm,))
    # directory names keep their original spelling
    def walk2(path, real):
        ents = []
        for nm in sorted(os.listdir(os.path.join(src, *real)), key=lambda s: s.upper()):
            full = os.path.join(src, *real, nm); ents.append((nm.upper(), os.path.isdir(full), full, nm))
        dirs.append((path, real, ents))
        for up, isd, _, nm in ents:
            if isd: walk2(path + (up,), real + (nm,))
    walk2((), ())
    # sector plan: 0-15 system area, 16 PVD, 17 terminator, 18/19 path tables, then directories, then files
    nxt = 20; dir_ext = {}; dir_size = {}
    for path, real, ents in dirs:
        size = 68 + sum(len(record(n + ('' if d else ';1'), 0, 0, d)) for n, d, _, _ in ents)
        # records must not span sectors
        used = 68; secs = 1
        for n, d, _, _ in ents:
            l = len(record(n + ('' if d else ';1'), 0, 0, d))
            if used + l > SECTOR: secs += 1; used = 0
            used += l
        dir_ext[path] = nxt; dir_size[path] = secs * SECTOR; nxt += secs
    file_ext = {}
    for path, real, ents in dirs:
        for up, isd, full, nm in ents:
            if not isd:
                file_ext[full] = nxt; nxt += max(1, (os.path.getsize(full) + SECTOR - 1) // SECTOR)
    total = nxt
    img = bytearray(total * SECTOR)
    # directories
    manifest = {}
    order = {p: i + 1 for i, (p, _, _) in enumerate(dirs)}
    for path, real, ents in dirs:
        parent = path[:-1]
        recs = [record(b'\0', dir_ext[path], dir_size[path], True), record(b'\1', dir_ext[parent] if path else dir_ext[path], dir_size[parent] if path else dir_size[path], True)]
        for up, isd, full, nm in ents:
            if isd: recs.append(record(up, dir_ext[path + (up,)], dir_size[path + (up,)], True))
            else:
                sz = os.path.getsize(full); recs.append(record(up + ';1', file_ext[full], sz, False))
                manifest['/'.join(path + (up,))] = [file_ext[full], sz]
        pos = dir_ext[path] * SECTOR; used = 0
        for r in recs:
            if used + len(r) > SECTOR: pos += SECTOR; used = 0   # records never span a sector: the next one starts the next sector
            img[pos + used:pos + used + len(r)] = r; used += len(r)
    for full, ext in file_ext.items():
        d = open(full, 'rb').read(); img[ext * SECTOR:ext * SECTOR + len(d)] = d
    # path tables
    def ptable(little):
        pk16 = (lambda v: struct.pack('<H', v)) if little else (lambda v: struct.pack('>H', v))
        pk32 = (lambda v: struct.pack('<I', v)) if little else (lambda v: struct.pack('>I', v))
        t = b''
        for path, _, _ in dirs:
            nm = path[-1].encode() if path else b'\0'
            e = struct.pack('<BB', len(nm), 0) + pk32(dir_ext[path] + BASE) + pk16(order[path[:-1]] if path else 1) + nm
            t += e + (b'\0' if len(e) & 1 else b'')
        return t
    lt, mt = ptable(True), ptable(False)
    img[18 * SECTOR:18 * SECTOR + len(lt)] = lt; img[19 * SECTOR:19 * SECTOR + len(mt)] = mt
    pvd = bytearray(SECTOR); pvd[0] = 1; pvd[1:6] = b'CD001'; pvd[6] = 1
    pvd[8:40] = b'SEGA ENTERPRISES'.ljust(32); pvd[40:72] = b'CHUCHU'.ljust(32)
    pvd[80:88] = both32(total + BASE); pvd[120:124] = both16(1); pvd[124:128] = both16(1); pvd[128:132] = both16(SECTOR)
    pvd[132:140] = both32(len(lt)); pvd[140:144] = struct.pack('<I', 18 + BASE); pvd[148:152] = struct.pack('>I', 19 + BASE)
    pvd[156:190] = record(b'\0', dir_ext[()], dir_size[()], True)[:34]
    pvd[881] = 1
    img[16 * SECTOR:17 * SECTOR] = pvd
    img[17 * SECTOR] = 255; img[17 * SECTOR + 1:17 * SECTOR + 6] = b'CD001'; img[17 * SECTOR + 6] = 1
    open(out, 'wb').write(img)
    json.dump({'sectors': total, 'base': BASE, 'files': manifest}, open(out + '.json', 'w'))
    return total, len(manifest)


if __name__ == '__main__':
    src = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, 'local/cache/assets/dreamcast/files')
    out = sys.argv[2] if len(sys.argv) > 2 else os.path.join(ROOT, 'local/recomp/disc.iso')
    os.makedirs(os.path.dirname(out), exist_ok=True)
    n, f = build(src, out)
    print('built %s: %d sectors (%d MiB), %d files' % (os.path.relpath(out, ROOT), n, n * SECTOR // (1 << 20), f))
