"""Synthetic SurfaceFlinger samples for the tablet timing report."""
import unittest

from android_frame_times import display_intervals, read_frames


class Samples(unittest.TestCase):
    def test_two_missed_refreshes_in_one_gap(self):
        frames = {16: (0, 0), 32: (0, 12), 80: (0, 40), 112: (0, 105)}
        self.assertEqual(display_intervals(16, frames), ([16, 48, 32], 2, 3, 1))

    def test_pending_and_overlapping(self):
        period, frames = read_frames([
            '16', '0 0 0', '4 32 12', '18 48 9223372036854775807',
            '34 9223372036854775807 43', '', '16', '18 48 30', '34 80 43',
        ])
        self.assertEqual(period, 16)
        self.assertEqual(frames, {32: (4, 12), 48: (18, 30), 80: (34, 43)})

    def test_no_invented_gaps(self):
        for tail in (['16', '100 140 125'], ['8', '18 48 30'], ['16', '0 0 0']):
            with self.assertRaises(ValueError):
                read_frames(['16', '4 32 12', '18 48 30', '34 80 43'] + tail)


if __name__ == '__main__':
    unittest.main()
