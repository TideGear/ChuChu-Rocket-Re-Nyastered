"""Render both pause selections in the GBA game loop, using local snapshots."""
import pickle
from pathlib import Path

from gba_session import SNAPDIR, boot_to_menu, run, save_frame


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
            save_frame(g, out / f'{name} {suffix}.png')
    print(name, 'pause, right, left and resume passed')


def objectives():
    out = Path('private/gba_pause')
    out.mkdir(parents=True, exist_ok=True)
    g = boot_to_menu()
    run(g, 240, {10: 'D', 30: 'D', 60: 'A'})
    menu = g.save_state()
    for stage, label in [(1, 'B1'), (2, 'C1'), (3, 'D1'), (4, 'E1'), (24, 'Final')]:
        g.load_state(menu)
        if stage == 24:
            # 0800f22c checks the first 24 clears before accepting the last row.
            g.w32(0x030042a8, 0xffffff)
        moves = 'R' * (stage % 5) + 'D' * (stage // 5)
        run(g, 180, {10+16*i: key for i, key in enumerate(moves)})
        run(g, 160, {0: 'A'})
        save_frame(g, out / f'{label} intro.png')
        run(g, 270, {0: 'A'})
        save_frame(g, out / f'{label} play.png')
        run(g, 30, {0: 'T'})
        assert g.uc.mem_read(0x03002bd8, 1)[0] == 1, label
        save_frame(g, out / f'{label} pause.png')
        print(label, flush=True)


if __name__ == '__main__':
    objectives()
    g = boot_to_menu()
    with (Path(SNAPDIR) / 'pzplan.pkl').open('rb') as stream:
        g.load_state(pickle.load(stream))
    selections(g, 'Puzzle')
    g = boot_to_menu()
    g.uc.mem_write(0x03002ee8, bytes([3]))
    run(g, 700, {10: 'A', 100: 'A', 510: 'A'})
    selections(g, 'Challenge')
