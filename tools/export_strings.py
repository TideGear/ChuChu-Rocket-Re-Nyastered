"""Export the localized UI strings of an extracted Android build (resource .bin files per language folder) to one JSON table {resource id: {lang: text}}.
Text resources are null-terminated UTF-8 (en/fr/de/es/it); the Japanese resources are 16-bit little-endian glyph codes into the Japanese font sheet and are stored as {"glyphs": [codes]}.
usage: export_strings.py <libccrjni dir> <out.json> [tsv dir: writes Latin <lang>.tsv and phone ja_glyphs.tsv with hex glyph codes] (derived data, never committed)"""
import glob, json, os, sys

NUL = bytes([0])
# Android 1.14/1.15 phone getFirstTextID/getLastTextID: 700..988;
# language-pack records start at resource ID 576. These are glyph codes, not Unicode.
JA_PHONE_TEXT_FIRST = 700 - 576
JA_PHONE_TEXT_LAST = 988 - 576
JA_FONT_GLYPHS = 401


def japanese_glyphs(data):
    if len(data) < 2 or len(data) % 2 or not data.endswith(b'\0\0'):
        return None
    codes = [int.from_bytes(data[i:i + 2], 'little') for i in range(0, len(data) - 2, 2)]
    if any(c not in (10, 32) and not 32 <= c < 32 + JA_FONT_GLYPHS for c in codes):
        return None
    # AppData::loadStrings turns the two glyph codes backslash + n into a newline.
    out = []
    i = 0
    while i < len(codes):
        if codes[i:i + 2] == [0x5c, 0x6e]:
            out.append(10)
            i += 2
        else:
            out.append(codes[i])
            i += 1
    return out

def decode(d):
    if not d or len(d) > 4096:
        return None
    body = d[:-1] if d.endswith(NUL) else d
    if NUL in body:                                                    # 16-bit glyph codes
        if len(d) % 2 or not d.endswith(NUL + NUL):
            return None
        return {'glyphs': [int.from_bytes(d[i:i + 2], 'little') for i in range(0, len(d) - 2, 2)]}
    try:
        t = body.decode('utf-8')
    except UnicodeDecodeError:
        try:
            t = body.decode('cp1252')                                  # fr/es/de/it accented text is Latin-1 style single bytes
        except UnicodeDecodeError:
            return None
    if any(ord(c) < 32 and c not in '\n\t' for c in t):
        return None
    return t if any(c.isalpha() for c in t) else None

def main(root, out):
    table = {}
    langs = sorted(l for l in os.listdir(root) if os.path.isdir(os.path.join(root, l)) and l != 'main')
    for lang in langs:
        for f in sorted(glob.glob(os.path.join(root, lang, '*.bin'))):
            rid = os.path.splitext(os.path.basename(f))[0]
            t = decode(open(f, 'rb').read())
            if t:
                table.setdefault(rid, {})[lang] = t
    json.dump(table, open(out, 'w', encoding='utf-8'), ensure_ascii=False, indent=1)
    if len(sys.argv) > 3:
        os.makedirs(sys.argv[3], exist_ok=True)
        for lang in langs:
            with open(os.path.join(sys.argv[3], lang + '.tsv'), 'w', encoding='utf-8', newline='\n') as f:
                for rid, v in sorted(table.items()):
                    if isinstance(v.get(lang), str):
                        f.write(rid + '\t' + v[lang].replace('\n', '\\n') + '\n')
        # Keep the original phone glyph codes separate from the UTF-8 Latin TSVs.
        if 'ja' in langs:
            with open(os.path.join(sys.argv[3], 'ja_glyphs.tsv'), 'w', encoding='ascii', newline='\n') as f:
                for rec in range(JA_PHONE_TEXT_FIRST, JA_PHONE_TEXT_LAST + 1):
                    path = os.path.join(root, 'ja', '%04d.bin' % rec)
                    if not os.path.isfile(path):
                        continue
                    glyphs = japanese_glyphs(open(path, 'rb').read())
                    if glyphs is not None:
                        f.write('%04d\t%s\n' % (rec, ','.join('%04x' % c for c in glyphs)))
    both = sum(1 for v in table.values() if len(v) == len(langs))
    print('languages', langs, '| text resources', len(table), '| present in all languages', both, '->', out)

if __name__ == '__main__':
    main(sys.argv[1], sys.argv[2])
