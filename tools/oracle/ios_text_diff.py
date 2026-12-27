"""Compare the HD setup tables and iOS screen recorder with raw packs and ARM lookups.

Run from the repo root with the path to an existing ret_all directory. The new
key map is generated in scratch space so a stale setup cannot mask an overread.
"""
import argparse
from pathlib import Path
from tempfile import TemporaryDirectory

from ios_screens import LANGS, Pad, Retina
from content.ios_packs import packs
from export_hd_geometry import textmap


def rows(path):
    result = {}
    for line in path.read_bytes().split(b'\n'):
        if line:
            k, value = line.split(b'\t', 1)
            if int(k) in result:
                raise ValueError(f'{path}: duplicate key {k}')
            result[int(k)] = value
    return result


def decode_ja(value):
    # Reverse the port's two-byte glyph encoding, retaining line breaks.
    codes = []
    it = iter(value)
    for hi in it:
        if hi == 11:
            codes.append(10)
        else:
            lo = next(it)
            if not 1 <= hi <= 4 or lo < 128:
                raise ValueError('Invalid Japanese glyph')
            codes.append((hi - 1) * 128 + lo - 128)
    return b''.join(c.to_bytes(2, 'little') for c in codes)


def check(recorder, family, assets):
    hd = isinstance(recorder, Pad)
    build = 'hd10' if hd else 'v112'
    exe = Path('analysis/thin') / recorder.LIB
    directories = packs(exe, f'analysis/extracted/ios_{build}/Payload', family)
    shared, boundary = next(directories)
    first = recorder.call('_ZN7AppData14getFirstTextIDEv', recorder.app)
    count = recorder.o.u32(recorder.sym(family + '_num_strings'))
    if recorder.packs != family or recorder.shared != boundary or first != recorder.o.u32(recorder.sym(family + '_first_string')):
        raise ValueError(f'{build}/{family}: incorrect pack selection or locale boundary')
    if recorder.record(boundary - 1) != shared.record(boundary - 1):
        raise ValueError(f'{build}/{family}: wrong final shared record')
    size = (recorder.sym(family + '_first_string') - recorder.sym(family + '_res')) // 4
    mapping = {}
    for key in range(size):
        rid = recorder.call('_ZN7AppData19getActualResourceIDEi', recorder.app, key)
        if rid != recorder.o.u32(recorder.sym(family + '_res') + 4 * key):
            raise ValueError(f'{build}/{family}: wrong table for key {key}')
        if first <= rid < first + count:
            mapping[key] = rid
    if set(mapping.values()) != set(range(first, first + count)):
        raise ValueError(f'{build}/{family}: unreachable text record')
    if hd and family == 'ccrpad':
        with TemporaryDirectory() as temp:
            textmap(exe, temp)
            exported = rows(Path(temp) / 'hd_textmap.tsv')
            if {k: int(v) for k, v in exported.items()} != mapping:
                raise ValueError('HD export disagrees with getActualResourceID')
    languages = set()
    for pack, start in directories:
        lang = pack.path.name[-2:]
        languages.add(lang)
        recorder.lang = lang
        recorder.raw.clear()
        if boundary + start != first or len(pack.entries) != start + count:
            raise ValueError(f'{pack.path}: incorrect text range')
        table = rows(assets / ('loc_' + lang) / 'hd_text.tsv') if hd else {}
        if hd and set(table) != set(range(965, 1220)):
            raise ValueError(f'{lang}: wrong set of HD text IDs')
        for i in range(len(pack.entries)):
            raw = pack.record(i)
            if recorder.record(boundary + i) != raw:
                raise ValueError(f'{pack.path}: oracle record {i} differs')
            if hd and i >= start:
                value = table[965 + i - start]
                if lang == 'ja':
                    actual = decode_ja(value)
                    expected = raw.removesuffix(b'\0\0').replace(b'\\\x00n\x00', b'\n\x00')
                else:
                    actual = value.replace(b'\x0b', b'\n')
                    expected = raw.removesuffix(b'\0')
                if actual != expected:
                    raise ValueError(f'{pack.path}: setup text {i} differs ({len(actual)} vs {len(expected)} bytes)')
    if languages != {'en', 'fr', 'de', 'it', 'es', 'ja'}:
        raise ValueError(f'{build}/{family}: incomplete language coverage')
    # Capture the directory pointer passed by AppData::setLocale. Start at
    # French because the program skips reloading the current language.
    selected = []
    recorder.hook('BHLib_ChangeResourceLocale', lambda a: selected.append(a(1)) or 0)
    recorder.hook('BHLib_ReplaceTexture', lambda a: 0)
    recorder.hook('_ZN7AppData11loadStringsEv', lambda a: 0)
    for language in (1, 2, 3, 4, 5, 0):
        recorder.call('_ZN7AppData9setLocaleEi', recorder.app, language)
        if selected != [recorder.sym(family + '0_' + LANGS[language])]:
            raise ValueError(f'{build}/{family}: wrong locale for language {language}')
        selected.clear()
    print(f'{build}/{family}: {size} lookups, {len(mapping)} keys, {count} texts x 6 languages')
    return {key: rid - first for key, rid in mapping.items()}


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('ret_all', type=Path)
    assets = parser.parse_args().ret_all
    if check(Pad(), 'ccrpad', assets) != check(Pad(unknown=True), 'ccrphn', assets):
        raise ValueError('HD layouts disagree on text ordinals')
    if check(Retina(), 'ccrret', assets) != check(Retina(device=0), 'ccrphn', assets):
        raise ValueError('Phone layouts disagree on text ordinals')
