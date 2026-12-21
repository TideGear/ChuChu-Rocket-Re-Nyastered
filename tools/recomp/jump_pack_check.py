"""Replay the 4P Jump Pack fixture in a fresh process with a copy of the supplied VMU."""
import ctypes
import os
from pathlib import Path
import shutil
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import boot
from play import jp_duration, jp_strength


def check(path):
    with tempfile.TemporaryDirectory() as tmp:
        card = Path(tmp) / 'pack.bin'
        shutil.copyfile(path, card)
        os.environ['RC_VMU'] = str(card)
        calls = []
        cursor = 0
        row = (ctypes.c_uint32 * 6)()

        def frame(lib, ram, tick):
            nonlocal cursor
            buttons = 8 if any(t <= tick <= t + 10 for t in range(1300, 1901, 150)) else 0
            if 2100 <= tick <= 2110:
                buttons |= 4
            lib.rc_set_pad(0, 0xffff ^ buttons, 0, 0, 128, 128)
            while lib.rc_trace_get(cursor, row):
                cursor += 1
                if row[0] == 0x8c01faba and row[3] == 0:
                    calls.append((tick, hex(row[1]), row[4], row[5]))

        result = boot.run(5800, quiet=True, trace_only=0x8c01faba, on_frame=frame)
        lib = result['L']
        events = []
        for index in range(lib.rc_vib_count()):
            assert lib.rc_vib_get(index, row)
            events.append((*row[:4], lib.rc_vib_word2(index)))
        print('player 1 calls (tick, PR, arg, index)', calls)
        print('commands', events)
        assert result['frames'] == 5800 and len(events) == 4
        assert len(calls) == 1 and calls[0][1:] == ('0x8c019666', 0, 1)
        assert calls[0][0] <= events[0][0]
        for offset, tick, block, condition, power, duration in (
                (0, 5416, 0x00000200, 0x00142011, 18724, 250),
                (2, 5742, 0x00020200, 0x00144011, 37448, 750)):
            assert events[offset] == (tick, 12, 0x10000, 0, block)
            assert events[offset + 1] == (tick + 1, 14, 0x10000, condition, 0)
            assert jp_strength(condition) == power
            assert jp_duration(condition, 250 * (1 + (block >> 16))) == duration
            print(tick + 1, power, duration, 'ms')


if __name__ == '__main__':
    check(sys.argv[1])
