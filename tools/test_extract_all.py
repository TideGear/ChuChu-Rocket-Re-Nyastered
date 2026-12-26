"""Regression tests for rebuilding cached Dreamcast-derived assets."""
import pathlib
import sys
import tempfile
import types
import unittest
from unittest import mock

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import extract_all


class AndroidCopyTest(unittest.TestCase):
    def test_setup_copies_contents_only(self):   # Android refuses the labels copy2 and copytree copy along (Fire tablet, 2026-12-24)
        tools = pathlib.Path(extract_all.__file__).resolve().parent
        for name in ('extract_all.py', 'prepare.py'):
            source = (tools / name).read_text(encoding='utf-8')
            for call in ('shutil.copy2(', 'shutil.copytree(', 'shutil.copy(', 'copystat('):
                self.assertNotIn(call, source, name)
        with tempfile.TemporaryDirectory() as temporary, mock.patch('shutil.copystat', side_effect=PermissionError(13, 'Permission denied')):
            source, target = pathlib.Path(temporary, 'song'), pathlib.Path(temporary, 'out')
            (source / 'more').mkdir(parents=True)
            (source / 'M01.ogg').write_bytes(b'one')
            (source / 'more' / 'M02.ogg').write_bytes(b'two')
            extract_all.copy_folder(source, target)
            self.assertEqual((target / 'M01.ogg').read_bytes(), b'one')
            self.assertEqual((target / 'more' / 'M02.ogg').read_bytes(), b'two')


class DreamcastCacheTest(unittest.TestCase):
    def test_failed_disc_extract_preserves_existing_cache(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = pathlib.Path(temporary)
            assets, work = root / 'assets', root / 'work'
            files = assets / 'dreamcast' / 'files'
            files.mkdir(parents=True)
            work.mkdir()
            (files / 'old.bin').write_bytes(b'working cache')
            (assets / 'ret_all' / 'r0930.tex.bin').parent.mkdir(parents=True)
            (assets / 'ret_all' / 'r0930.tex.bin').write_bytes(b'mobile')
            def fail(*args):
                raise ValueError('bad ISO')
            with mock.patch.dict(sys.modules, {'gdi_extract': types.SimpleNamespace(extract=fail)}):
                with self.assertRaisesRegex(ValueError, 'bad ISO'):
                    extract_all.refresh_dreamcast_files(root / 'bad.gdi', str(work), str(assets))
            self.assertEqual((files / 'old.bin').read_bytes(), b'working cache')
            self.assertEqual((assets / 'ret_all' / 'r0930.tex.bin').read_bytes(), b'mobile')

    def test_successful_extract_replaces_only_dreamcast_cache(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = pathlib.Path(temporary)
            assets, work = root / 'assets', root / 'work'
            files = assets / 'dreamcast' / 'files'
            files.mkdir(parents=True)
            work.mkdir()
            (files / 'old.bin').write_bytes(b'stale')
            (assets / 'dreamcast' / 'models.bin').write_bytes(b'stale model')
            (assets / 'ret_all' / 'dc_options.tex.bin').parent.mkdir(parents=True)
            (assets / 'ret_all' / 'dc_options.tex.bin').write_bytes(b'stale DC')
            (assets / 'ret_all' / 'r0930.tex.bin').write_bytes(b'mobile')
            def extract(src, output, gap):
                pathlib.Path(output, 'NEW.BIN').write_bytes(b'fresh disc')
                return ['track']
            with mock.patch.dict(sys.modules, {'gdi_extract': types.SimpleNamespace(extract=extract)}):
                tracks, refreshed = extract_all.refresh_dreamcast_files(root / 'disc.gdi', str(work), str(assets))
            self.assertEqual(tracks, ['track'])
            self.assertEqual(pathlib.Path(refreshed, 'NEW.BIN').read_bytes(), b'fresh disc')
            self.assertFalse((pathlib.Path(refreshed) / 'old.bin').exists())
            self.assertFalse((assets / 'dreamcast' / 'models.bin').exists())
            self.assertFalse((assets / 'ret_all' / 'dc_options.tex.bin').exists())
            self.assertEqual((assets / 'ret_all' / 'r0930.tex.bin').read_bytes(), b'mobile')

    def test_clears_generated_stage_packs_before_current_sources_are_exported(self):
        with tempfile.TemporaryDirectory() as temporary:
            assets = pathlib.Path(temporary) / 'assets'
            assets.mkdir()
            for name in ('battle_stages.bin', 'dreamcast_puzzles.bin', 'mobile_puzzles.bin', 'mobile_extra.bin', 'mobile_tutorial.bin', 'gba/dlc_stages.bin'):
                path = assets / name
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_bytes(b'stale pack')
            (assets / 'challenge.bin').write_bytes(b'user save')
            extract_all.clear_derived_stage_packs(str(assets))
            self.assertFalse((assets / 'battle_stages.bin').exists())
            self.assertFalse((assets / 'dreamcast_puzzles.bin').exists())
            self.assertFalse((assets / 'mobile_puzzles.bin').exists())
            self.assertFalse((assets / 'mobile_extra.bin').exists())
            self.assertFalse((assets / 'mobile_tutorial.bin').exists())
            self.assertFalse((assets / 'gba' / 'dlc_stages.bin').exists())
            self.assertEqual((assets / 'challenge.bin').read_bytes(), b'user save')

    def test_clears_stale_dreamcast_outputs_and_preserves_other_assets(self):
        with tempfile.TemporaryDirectory() as temporary:
            assets = pathlib.Path(temporary) / 'assets'
            dreamcast = assets / 'dreamcast'
            ret = assets / 'ret_all'
            for name in ('files/ENGLISH', 'png', 'prs', 'prs_png', 'prs_fr', 'prs_png_ja', 'models', 'objects', 'audio', 'sfx'):
                (dreamcast / name).mkdir(parents=True, exist_ok=True)
                (dreamcast / name / 'stale.bin').write_bytes(b'stale')
            (dreamcast / 'models.bin').write_bytes(b'stale model pack')
            (ret / 'dc_options.tex.bin').parent.mkdir(parents=True, exist_ok=True)
            (ret / 'dc_options.tex.bin').write_bytes(b'stale Dreamcast atlas')
            (ret / 'dc_assets_version.txt').write_text('5', encoding='ascii')
            (ret / 'r0930.tex.bin').write_bytes(b'mobile atlas')
            (assets / 'challenge.bin').write_bytes(b'user save')

            extract_all.clear_dreamcast_cache(str(assets))

            self.assertFalse(dreamcast.exists() and any(dreamcast.iterdir()))
            self.assertFalse((ret / 'dc_options.tex.bin').exists())
            self.assertFalse((ret / 'dc_assets_version.txt').exists())
            self.assertEqual((ret / 'r0930.tex.bin').read_bytes(), b'mobile atlas')
            self.assertEqual((assets / 'challenge.bin').read_bytes(), b'user save')

    def test_one_complete_disc_is_enough(self):
        discs = [('dreamcast', n, n) for n in 'abc']
        for good, order in (('c', 'c'), ('b', 'cb'), ('abc', 'c'), ('', 'cbac')):   # none complete: the last one counts, as if each had replaced the one before
            tried = []
            def run(kind, path, label):
                tried.append(label)
                return {'kind': kind, 'file': label, 'model_pack': True, **({} if label in good else {'sfx_error': 'x'})}
            entries = extract_all.extract_discs(discs, run)
            self.assertEqual(''.join(tried), order)
            self.assertEqual([e['file'] for e in entries], list('abc'))
            self.assertEqual([e['file'] for e in entries if 'skipped' in e], [n for n in 'abc' if n not in tried])

    def test_version_marker_is_published_only_after_successful_complete_export(self):
        with tempfile.TemporaryDirectory() as temporary:
            assets = pathlib.Path(temporary) / 'assets'
            ret = assets / 'ret_all'
            ret.mkdir(parents=True)
            marker = ret / 'dc_assets_version.txt'
            marker.write_text('stale', encoding='ascii')
            extract_all.clear_dreamcast_cache(str(assets))
            entry = {'model_pack': True, 'sfx_error': 'render failed'}
            self.assertFalse(extract_all.publish_dc_asset_version(str(assets), entry))
            self.assertFalse(marker.exists())
            entry.pop('sfx_error')
            sfx = assets / 'dreamcast' / 'sfx'
            sfx.mkdir(parents=True)
            (sfx / 'cues.json').write_text('{}', encoding='ascii')
            self.assertTrue(extract_all.publish_dc_asset_version(str(assets), entry))
            self.assertEqual(marker.read_text(encoding='ascii'), '26')


class FrameTableTest(unittest.TestCase):
    def test_original_frame_records_are_copied_byte_for_byte(self):
        """Offsets -95 / -128..-65 look like a signalling NaN when a record is read as floats."""
        import struct
        from PIL import Image
        import export_android_ui
        record = struct.pack('<4f10h', 0, 0, 1, 1, 386, 191, 386, 191, -193, -95, 0, 0, 0, 0)
        with tempfile.TemporaryDirectory() as tmp:
            pack = pathlib.Path(tmp, 'libccrjni', 'en'); pack.mkdir(parents=True)
            (pack / '0093.bin').write_bytes(struct.pack('<I', 1) + record)
            with mock.patch('builtins.print'):
                export_android_ui.write_atlas(tmp, tmp, 'en', 89, 93, 'pause_title', Image.new('RGBA', (2, 2)))
            self.assertEqual(pathlib.Path(tmp, 'pause_title.frames.bin').read_bytes()[4:], record)


class RetinaLayoutTest(unittest.TestCase):
    def test_layout_is_found_once_or_not_at_all(self):
        import export_retina_images as retina
        table = b'\1' * retina.LAYOUT_AT + retina.LAYOUT_MARK + b'\2' * (retina.LAYOUT_SIZE - retina.LAYOUT_AT - len(retina.LAYOUT_MARK))
        self.assertEqual(retina.layout(b'\3' * 999 + table + b'\4' * 99), table)
        self.assertIsNone(retina.layout(b'\3' * 4096))
        self.assertIsNone(retina.layout(table + table))   # two candidates: do not guess

    def test_android_pictures_get_the_iphone_sizes(self):
        import struct
        import export_android_phone as phone
        tile = struct.pack('<4f10h', 0, 0, 1, 1, 18, 18, 18, 18, -9, -9, 77, 95, 0, 18)
        self.assertEqual(struct.unpack('<4f10h', phone.doubled(tile))[4:], (34, 34, 36, 36, -18, -18, 77, 95, 0, 18))


if __name__ == '__main__':
    unittest.main()
