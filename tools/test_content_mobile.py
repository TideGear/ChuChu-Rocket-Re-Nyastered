"""Direct UI calls must survive alongside the high-level gameplay calls."""
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parent / 'content'))
import mobile
import ios_packs


class PackDirectory(unittest.TestCase):
    def test_aliases_and_compression(self):
        # The last record reuses the first range, and the second stores 3 of 64 bytes.
        entries = [(0, 5, 0, 0), (0x80000005, 64, 3, 0), (0, 5, 0, 0)]
        self.assertEqual(ios_packs.ranges(entries, 8), [(0, 5), (5, 8), (0, 5)])

    def test_bad_ranges(self):
        for start, size in [(6, 2), (4, 4), (5, 2), (5, 4), (5, 0)]:
            with self.subTest(start=start, size=size), self.assertRaises(ValueError):
                ios_packs.ranges([(0, 5, 0, 0), (start, size, 0, 0)], 8)

    def test_identical_english_is_insufficient(self):
        class Sample:
            def __init__(self, name, records):
                self.path = Path(name)
                self.entries = records

            def record(self, i):
                return self.entries[i]

            def pictures(self, name, stop):
                return ()

        def tables(exe, payload, family):
            yield Sample(family + '_en', [b'!?', b'---']), 0
            yield Sample(family + '_ja', [b'same', family.encode()]), 0

        with tempfile.TemporaryDirectory() as folder, patch.object(ios_packs, 'packs', tables):
            app = Path(folder) / 'test.app'
            app.mkdir()
            families = ('ccrpad', 'ccrphn')
            for family in families:
                (app / family).touch()
            ids = [r[0] for r in ios_packs.items(None, folder, families)]
            self.assertEqual(ids, ['text/ccrpad_en/0000', 'text/ccrpad_en/0001', 'text/ccrphn_en/0001'])


class ScreenCalls(unittest.TestCase):
    def test_each_site_and_build(self):
        with tempfile.TemporaryDirectory() as folder:
            source = Path(folder) / 'screen.c'
            source.write_text("""
// ==== handleInput @ 00001234
/* Menu::handleInput(int) */
void handleInput(int index)
{
  AppData::playSFX((AppData *)get(a,b),2);
  AppData::stopSong(self);
  AppData::playSFX(self,2);
  AppData::setSongVolume(self,v);
  AppData::stopAllSFX(self);
  AppData::stopSong(self);
  AppData::playSong(self,index);
  _BHLib_RenderTexture
      (x,y,w,h);
  BHLib_PrintString(font,label);
  Render::drawImage(0x35,0);
  ChuSECall(3);
}
// ==== ignored @ 00005678
void ignored()
{
  AppData::playSFX(self,5);
}
""", encoding='ascii')
            def rows(version):
                return list(mobile.calls(source, lambda a, n: a == 0x1234, version))
            first = rows('1.1.2/')
            other = rows('1.0.2/')
            self.assertEqual([r[0] for r in first[:2]],
                             ['draw/Menu::handleInput/drawImage(0x35,0)', 'cue/Menu::handleInput/ChuSECall(3)'])
            self.assertEqual([r[0].split('/')[-1] for r in first[2:]],
                             ['AppData::playSFX(2)', 'AppData::playSFX(2)', 'AppData::playSong(?)',
                              'BHLib_RenderTexture', 'BHLib_PrintString', 'AppData::stopSong',
                              'AppData::setSongVolume', 'AppData::stopAllSFX', 'AppData::stopSong'])
            self.assertIn('/002/AppData::playSFX(2)', first[3][0])
            self.assertEqual(len({r[0] for r in first[2:] + other[2:]}), 18)
            self.assertTrue(all(r[3] == '1234' for r in first))


if __name__ == '__main__':
    unittest.main()
