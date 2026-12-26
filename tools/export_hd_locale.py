"""Per-language HD 1.0 assets: the language-pack sheets (puzzle HUD strip, pause banner, stage-select / menu / options headers) and the text table of every language pack,
written to <assets>/ret_all/loc_<lang>/ (hd_<name>.tex.bin / .frames.bin, hd_text.tsv). usage: export_hd_locale.py <HD 1.0 app dir> <thin armv7> <ccrpad extracted dir> <ret_all dir>
Language order of the original: 0 en, 1 fr, 2 it, 3 de, 4 es, 5 ja."""
import os, shutil, struct, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
LANGS = ['en', 'fr', 'it', 'de', 'es', 'ja']
LOCALE_SHEETS = {'hd_phud5c': (27, 31), 'hd_pause79': (65, 70), 'hd_ss_hdr': (20, 26), 'hd_mn_deco': (7, 9), 'hd_op_hdr': (14, 16)}   # (texture record, frame record) inside the language pack
def glyphs(data):
    """Japanese: 16-bit glyph numbers of font image 1 (record 4), written as two bytes each: 1 to 4, then 0x80 to 0xff. "\\n" in the text is a new line (0x0b here, as below)."""
    w = struct.unpack('<%dH' % (len(data) // 2), data[:len(data) // 2 * 2]); w = w[:w.index(0)] if 0 in w else w; out = bytearray(); i = 0
    while i < len(w):
        if w[i] == 10 or w[i] == 0x5c and w[i + 1:i + 2] == (0x6e,): out.append(11); i += 1 if w[i] == 10 else 2; continue
        if w[i] >= 512: raise ValueError('glyph %#x' % w[i])
        out += bytes([1 + (w[i] >> 7), 0x80 | w[i] & 0x7f]); i += 1
    return bytes(out)
def main(app, thin, pack, out, count=885):
    import extract_ios_locale, textures as T
    for lg in LANGS:
        lp = pack + '_' + lg
        if not os.path.isdir(lp) or not os.listdir(lp):
            try: extract_ios_locale.main(thin, app, 'ccrpad', lg, lp)
            except KeyError: print('no pack', lg); continue
        dst = os.path.join(out, 'loc_' + lg); os.makedirs(dst, exist_ok=True)
        ls = {t['rec']: t for t in T.textures(lp)}
        for name, (tx, fr) in LOCALE_SHEETS.items():
            t = ls[tx]; im = T.to_image(t).convert('RGBA')
            with open(os.path.join(dst, name + '.tex.bin'), 'wb') as f: f.write(struct.pack('<2I', t['w'], t['h'])); f.write(im.tobytes())
            shutil.copyfile(os.path.join(lp, '%04d.bin' % fr), os.path.join(dst, name + '.frames.bin'))
        rows = []
        for r in range(965 - count, 1220 - count):
            f = os.path.join(lp, '%04d.bin' % r)
            if os.path.exists(f) and lg == 'ja': rows.append(b'%d\t%s' % (r + count, glyphs(open(f, 'rb').read())))
            elif os.path.exists(f): rows.append('%d%s%s' % (r + count, chr(9), open(f, 'rb').read().split(bytes(1))[0].decode('latin-1').replace(chr(10), chr(11))))   # real newlines are stored as 0x0b (the table is line based)
        open(os.path.join(dst, 'hd_text.tsv'), 'wb').write(b''.join((x if isinstance(x, bytes) else x.encode('latin-1')) + b'\n' for x in rows)); print(lg, len(rows), 'texts')
if __name__ == '__main__': main(*sys.argv[1:5])
