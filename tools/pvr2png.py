import array, functools, hashlib, operator, os, shutil, struct, sys
from concurrent.futures import ThreadPoolExecutor
from PIL import Image
from prs import unpack

def px(v, fmt):
    if fmt == 0:  # ARGB1555
        a = 255 if v & 0x8000 else 0
        return (((v >> 10) & 31) * 255 // 31, ((v >> 5) & 31) * 255 // 31, (v & 31) * 255 // 31, a)
    if fmt == 1:  # RGB565
        return (((v >> 11) & 31) * 255 // 31, ((v >> 5) & 63) * 255 // 63, (v & 31) * 255 // 31, 255)
    if fmt == 2:  # ARGB4444
        return (((v >> 8) & 15) * 17, ((v >> 4) & 15) * 17, (v & 15) * 17, ((v >> 12) & 15) * 17)
    raise ValueError(fmt)

# Pixels go through lookup tables a whole picture at a time (map and itemgetter run inside the interpreter), not one by one:
# about thirty times faster, which matters most on phones and tablets. tools/test_pvr.py compares this with the plain loops.
@functools.lru_cache(None)
def colors(fmt):
    """The RGBA bytes of all 65,536 values, each as one little-endian number."""
    return array.array('I', [int.from_bytes(bytes(px(v, fmt)), 'little') for v in range(65536)])

@functools.lru_cache(None)
def twiddled(w, h):
    """itemgetter that puts twiddled data of w x h in reading order."""
    spread = [sum(((v >> i) & 1) << (2 * i) for i in range(10)) for v in range(max(w, h))]
    return operator.itemgetter(*[x | y << 1 for y in spread[:h] for x in spread[:w]])

def halfwords(body, offset, count=None):
    part = body[offset:] if count is None else body[offset:offset + 2 * count]
    out = array.array('H', part[:len(part) & ~1])
    if sys.byteorder == 'big': out.byteswap()
    return out

def picture(values, w, h):
    if sys.byteorder == 'big': values.byteswap()
    return Image.frombytes('RGBA', (w, h), values.tobytes())

def decode(data):
    i = data.find(b'PVRT')
    if i < 0: return None
    pf, dt, _, w, h = struct.unpack('<BBHHH', data[i + 8:i + 16])
    body = data[i + 16:]
    if dt in (1, 2):    # twiddled (2 = with mips; mips stored smallest first)
        off = 0
        if dt == 2:
            # skip mip chain: sizes 1x1 .. w/2; plus 1x1 pad 2 bytes
            s = w >> 1; skip = 2
            while s >= 1: skip += s * s * 2; s >>= 1
            off = skip
        values = halfwords(body, off)
        values = (values[0],) if w * h == 1 else twiddled(w, h)(values)
        return picture(array.array('I', map(colors(pf).__getitem__, values)), w, h)
    if dt in (7, 9, 0x0D):  # linear/rectangle
        values = halfwords(body, 0, w * h)
        if len(values) < w * h: raise ValueError('short picture')
        return picture(array.array('I', map(colors(pf).__getitem__, values)), w, h)
    if dt in (3, 4, 0x10, 0x11):  # VQ
        ncode = 256
        if dt >= 0x10:
            ncode = 16 if w <= 16 else (32, 128, 256)[(w > 32) + (w > 64)] if dt == 0x10 else (64, 256)[w > 32]   # the small code books of the console's texture tool
        color, book = colors(pf), halfwords(body, 0, ncode * 4)
        if len(book) < ncode * 4: raise ValueError('short code book')
        idx_off = ncode * 8
        if dt in (4, 0x11):
            s = w >> 1; skip = 1
            while s >= 1: skip += max(1, (s // 2) * (s // 2)); s >>= 1
            idx_off += skip
        # a code's four pixels: (0,0), (0,1), (1,0), (1,1) as (x,y), so 0 and 2 are the upper pair
        upper = [struct.pack('<2I', color[book[k]], color[book[k + 2]]) for k in range(0, ncode * 4, 4)]
        lower = [struct.pack('<2I', color[book[k + 1]], color[book[k + 3]]) for k in range(0, ncode * 4, 4)]
        cw, ch = w // 2, h // 2
        codes = body[idx_off:]
        codes = (codes[0],) if cw * ch == 1 else twiddled(cw, ch)(codes)
        rows = []
        for y in range(0, cw * ch, cw):
            row = codes[y:y + cw]
            rows.append(b''.join(map(upper.__getitem__, row))); rows.append(b''.join(map(lower.__getitem__, row)))
        return Image.frombytes('RGBA', (w, h), b''.join(rows))
    return None

_done = {}   # SHA-256 of a file's data -> the picture written for it, or None: the disc's languages share most of their pictures. Call forget() before those files go away

def forget():
    _done.clear()

def convert(src, dst):
    """Every .PVR and .PRS under src as a PNG file in dst; returns (pictures, files without a picture)."""
    files = []
    for root, _, fs in os.walk(src):
        rel = os.path.relpath(root, src).replace(os.sep, '_').replace('/', '_').replace('\\', '_')   # also on Linux/macOS, where the separator is '/'
        for f in fs:
            if f.upper().endswith(('.PVR', '.PRS')):
                base = os.path.splitext(f)[0]
                files.append((os.path.join(root, f), os.path.join(dst, base + '.png' if rel == '.' else '%s__%s.png' % (rel, base))))   # files directly in the source folder keep their plain name (a '.__' prefix made hidden files)
    os.makedirs(dst, exist_ok=True)
    good, bad, copies, saves, written = 0, 0, [], [], set()
    with ThreadPoolExecutor(min(4, os.cpu_count() or 1)) as pool:   # packing a PNG and writing a file let other threads run
        for path, name in reversed(files):               # BATTLE.PRS and BATTLE.PVR have one name: the later file counts
            if name in written: continue
            with open(path, 'rb') as stream: data = stream.read()
            key = hashlib.sha256(data).digest() + path[-4:].upper().encode()
            if key in _done:
                if _done[key]: copies.append((_done[key], name))
            else:
                try: img = decode(unpack(data) if path.upper().endswith('.PRS') else data)
                except Exception: img = None
                _done[key] = name if img is not None else None
                if img is not None: saves.append(pool.submit(img.save, name, compress_level=1))
            if _done[key]: written.add(name); good += 1
            else: bad += 1
        for s in saves: s.result()
        for s in [pool.submit(shutil.copyfile, *pair) for pair in copies]: s.result()
    return good, bad

if __name__ == '__main__':
    print('decoded %d failed %d' % convert(sys.argv[1], sys.argv[2]))
