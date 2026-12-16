"""Every HD image id the game draws by number must be in tools/hd_image_ids.txt; setup exports only the ids listed there."""
import re, unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


class HdImageIds(unittest.TestCase):
    def test_drawn_ids_are_exported(self):
        listed = {int(x) for x in (ROOT / "tools/hd_image_ids.txt").read_text().split()}
        source = (ROOT / "game/app/main.cpp").read_text(encoding="utf-8")
        drawn = {int(x, 0) for x in re.findall(r"\b(?:drawImage|imgSheet)\((0x[0-9a-fA-F]+|\d+)", source)}
        drawn |= {107, 108, 109}   # battleCount picks these from a table
        self.assertGreater(len(drawn), 15)
        self.assertEqual(sorted(drawn - listed), [])


if __name__ == "__main__":
    unittest.main()
