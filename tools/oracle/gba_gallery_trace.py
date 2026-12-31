"""Replay gallery scripts without replacing pictures. Run after capturing originals."""
import hashlib
import json
from pathlib import Path
import runpy
import sys
from unittest.mock import patch

from PIL import Image
from unicorn import UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_R0
import gba_session


def replay(group):
    seen = set()
    matches = {}
    folder = Path('private') / ('gba_' + group)

    class Traced(gba_session.GBA):
        last = None

        def __init__(self, path):
            super().__init__(path)
            # 080006c2 loads the next callback from 030016a0. Take R0 at
            # the call, before that callback can install its successor.
            self.uc.hook_add(UC_HOOK_CODE, self.dispatch, begin=0x080006c4, end=0x080006c4)

        def dispatch(self, cpu, pc, size, data):
            address = f'{cpu.reg_read(UC_ARM_REG_R0) & ~1:08x}'
            self.last = self.frame, address
            seen.add(address)

        def load_state(self, state):
            super().load_state(state)
            self.last = None

    def compare(g, path):
        if path.parent != folder:
            raise ValueError(path)
        # A downloaded guest uses a different dispatcher. A paused frame
        # can also have no ROM dispatch. Never attribute a stale callback.
        im = gba_session.render(g).convert('RGB')
        with Image.open(path) as src:
            if im.size != src.size or im.tobytes() != src.convert('RGB').tobytes():
                raise ValueError(f'Replay differs from {path}')
        callback = g.last[1] if g.last and g.last[0] == g.frame - 1 else None
        matches[path.name] = dict(frame=g.frame, callback=callback,
                                  rgb=hashlib.sha256(im.tobytes()).hexdigest())

    with patch.object(gba_session, 'GBA', Traced), patch.object(gba_session, 'save_frame', compare):
        runpy.run_module(f'gba_{group}_gallery', run_name='__main__')
    report = dict(dispatched=sorted(seen), images=matches)
    (folder / 'dispatch.json').write_text(json.dumps(report, indent=2), encoding='utf8')
    print(group, len(seen), 'callbacks,', len(matches), 'identical images', flush=True)


if __name__ == '__main__':
    for group in sys.argv[1:] or ['help','stage','pause','link','boot']:
        if group not in ('help','stage','pause','link','boot'):
            raise ValueError(group)
        replay(group)
