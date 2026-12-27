"""Direct UI calls must survive alongside the high-level gameplay calls."""
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent / 'content'))
import mobile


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
  AppData::playSFX(self,2);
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
                              'BHLib_RenderTexture', 'BHLib_PrintString'])
            self.assertEqual(len({r[0] for r in first[2:] + other[2:]}), 10)
            self.assertTrue(all(r[3] == '1234' for r in first))


if __name__ == '__main__':
    unittest.main()
