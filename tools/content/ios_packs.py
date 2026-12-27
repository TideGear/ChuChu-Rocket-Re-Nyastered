"""Read iOS pack directories from the matching executable, including aliased records."""
from pathlib import Path
import re
import struct

import bhunpack
from extract_packs import macho_symbols


def ranges(entries, length):
    """Validate physical coverage while preserving all logical IDs for shared data."""
    spans = []
    for flags, size, packed, _ in entries:
        start = flags & 0x07ffffff
        end = start + (packed if flags & 0x80000000 else size)
        if end > length or end <= start:
            raise ValueError(f'Invalid record [{start},{end}) in {length} bytes')
        spans.append((start, end))
    cursor = 0
    for start, end in sorted(set(spans)):
        if start != cursor:
            raise ValueError(f'Gap or partial overlap at {cursor}, next record starts at {start}')
        cursor = end
    if cursor != length:
        raise ValueError(f'Unassigned bytes after {cursor} of {length}')
    return spans


class Pack:
    def __init__(self, path, program, table, size):
        self.path = path
        self.data = path.read_bytes()
        if size % 16 or table + size > len(program):
            raise ValueError(f'Invalid directory size for {path}')
        self.entries = list(struct.iter_unpack('<4I', program[table:table + size]))
        self.spans = ranges(self.entries, len(self.data))

    def record(self, i):
        start, end = self.spans[i]
        raw = self.data[start:end]
        flags, size, _, _ = self.entries[i]
        data = bhunpack.unpack(raw, size) if flags & 0x80000000 else raw
        if len(data) != size:
            raise ValueError(f'{self.path} record {i} size mismatch')
        return data

    def pictures(self, name, stop):
        # Same texture layout as tools/textures.py. Read chunk lengths from the
        # original index so a stale or incomplete extraction cannot hide a record.
        for i in range(stop):
            flags, size, _, _ = self.entries[i]
            if size != 8 or flags & 0x80000000:
                continue
            w, h = struct.unpack('<2I', self.record(i))
            if not (0 < w <= 4096 and 0 < h <= 4096):
                continue
            total = 0
            for j in range(i + 1, stop):
                chunk = self.entries[j][1]
                if chunk <= 8:
                    break
                total += chunk
                if total in (w * h * 2, w * h * 4):
                    yield f'picture/{name}/{i:04d}', 'picture', f'{w} x {h}', f'record {i}'
                    break
                if total > w * h * 4:
                    break


def packs(exe, payload, family):
    program = Path(exe).read_bytes()
    symbols, offset = macho_symbols(program)
    app, = Path(payload).glob('*.app')

    def table(suffix):
        return offset(symbols['_' + family + suffix])

    main = table('0')
    _, size, locale_size = struct.unpack_from('<3I', program, main)
    shared = Pack(app / family, program, main + 12, size)
    yield shared, len(shared.entries)
    first = struct.unpack_from('<I', program, table('_first_string'))[0] - len(shared.entries)
    count = struct.unpack_from('<I', program, table('_num_strings'))[0]
    if first < 0 or (first + count) * 16 != locale_size:
        raise ValueError(f'{family} string table disagrees with locale directory')
    files = {p.name for p in app.glob(family + '_??')}
    expected = {family + k[len('_' + family + '0'):] for k in symbols
                if k.startswith('_' + family + '0_') and len(k) == len(family) + 5}
    if files != expected or family + '_en' not in files:
        raise ValueError(f'{family} locale files and tables disagree: {files ^ expected}')
    for name in sorted(files):
        header = table('0' + name[len(family):])
        if struct.unpack_from('<I', program, header)[0] != locale_size:
            raise ValueError(f'{name} has the wrong directory size')
        yield Pack(app / name, program, header + 4, locale_size), first


def items(exe, payload, families, prefix='', report=None):
    """Compare all translations before sharing a text row within a single build."""
    app, = Path(payload).glob('*.app')
    found = {p.name for p in app.iterdir() if p.is_file() and re.fullmatch('ccr[a-z]{3}', p.name)}
    if found != set(families):
        raise ValueError(f'Unaccounted or missing packs in {app}: {found ^ set(families)}')
    reference = {}
    for family in families:
        translations = {}
        for pack, first in packs(exe, payload, family):
            name = prefix + pack.path.name
            yield from pack.pictures(name, first)
            for i in range(first):
                pack.record(i)  # validate even non-picture records and compressed chunks
            if report is not None:
                report(pack, first)
            if first < len(pack.entries):
                lang = name[-2:]
                translations[lang] = [pack.record(i) for i in range(first, len(pack.entries))]
                if lang == 'en':
                    base, offset = name, first
        for i, data in enumerate(translations['en']):
            variants = {lang: records[i] for lang, records in translations.items()}
            if reference.get(i) == variants:
                continue
            reference.setdefault(i, variants)
            number = '%04d' % (offset + i)
            text = data.split(b'\0', 1)[0]
            yield f'text/{base}/{number}', 'text', f'{len(text)} characters', f'record {number}'
