"""Render both pause selections in the GBA game loop, using local snapshots."""
import pickle
from pathlib import Path

from gba_session import SNAPDIR, boot_to_menu, render, run


def selections(g, name):
    # 08001ab8 reads Start (8), sets 03002bd8 to 81 then 1. Right
    # (10 at 08001b38) selects 2. Left (20 at 08001b12) restores 1.
    out = Path('private/gba_pause')
    out.mkdir(parents=True, exist_ok=True)
    for key, expected, suffix in [('T', 1, 'pause'), ('R', 2, 'quit selected'),
                                  ('L', 1, None), ('A', 0, None)]:
        run(g, 24, {0: key})
        assert g.uc.mem_read(0x03002bd8, 1)[0] == expected, (name, key)
        if suffix:
            render(g).save(out / f'{name} {suffix}.png')
    print(name, 'pause, right, left and resume passed')


if __name__ == '__main__':
    g = boot_to_menu()
    with (Path(SNAPDIR) / 'pzplan.pkl').open('rb') as stream:
        g.load_state(pickle.load(stream))
    selections(g, 'Puzzle')
    g = boot_to_menu()
    g.uc.mem_write(0x03002ee8, bytes([3]))
    run(g, 700, {10: 'A', 100: 'A', 510: 'A'})
    selections(g, 'Challenge')
