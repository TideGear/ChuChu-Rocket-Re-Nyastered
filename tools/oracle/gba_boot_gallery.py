"""Capture US GBA start-up, language question, idle demo and credits. Run from repo root.

Cold boot, so the ROM's own order of callbacks is seen: each loader runs one
frame and installs the loop that shows its screen."""
from pathlib import Path

import gba_session

OUT = Path('private/gba_boot')


def main():
    OUT.mkdir(parents=True, exist_ok=True)

    def shot(g, name):
        gba_session.save_frame(g, OUT / (name + '.png'))

    g = gba_session.GBA(gba_session.ROM)
    g.run_frames(249, 0)
    shot(g, 'First language choice')
    # A takes the marked language. No key after that: 900 frames of title,
    # then 1200 of the demo at 0801e70c, then the logos again.
    gba_session.run(g, 400, {171: 'A', 271: 'A'})
    shot(g, 'Startup')
    g.run_frames(200, 0)
    shot(g, 'Studio')
    g.run_frames(300, 0)
    shot(g, 'Title')
    g.run_frames(950, 0)
    shot(g, 'Demo')
    # 0801ba38 loads the credits, as after the last puzzle or challenge.
    g = gba_session.boot_to_menu()
    g.w32(0x030016a0, 0x0801ba39)
    g.run_frames(242, 0)
    shot(g, 'GBA credits')


if __name__ == '__main__':
    main()
