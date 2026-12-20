import sys,unittest
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parent))
import export_strings as strings

class JapaneseGlyphTest(unittest.TestCase):
    def test_glyphs_and_escaped_newline(self):
        codes = [32, 0x5c, 0x6e, 432, 0]
        data = b''.join(c.to_bytes(2, 'little') for c in codes)
        self.assertEqual(strings.japanese_glyphs(data), [32, 10, 432])

    def test_rejects_invalid_or_unterminated_codes(self):
        for data in (b'\x20', b'\x20\x00', b'\x01\x00\x00\x00', b'\xb1\x01\x00\x00', b'\x20\x00\x00\x00\x00\x00'):
            with self.subTest(data=data):
                self.assertIsNone(strings.japanese_glyphs(data))

if __name__ == '__main__':
    unittest.main()
