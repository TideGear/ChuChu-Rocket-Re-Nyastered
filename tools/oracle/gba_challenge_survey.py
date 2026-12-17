"""GBA Stage Challenge reference survey: start each stage from the select screen with no input and record what the original does.
Per stage: the stage byte 0x03000210, mode byte 0x03000211 ((stage mod 5) + 2; 0 = final), the first frame the result byte 0x03002994 is set
(1 win, 2 loss; written by the loop at 0x08008188 / 0x080081dc and siblings) and the score halfwords 0x03002c10 +0 / +0x14 at that frame.
usage: gba_challenge_survey.py <first stage> <last stage> [frames=2400] > local/gba_challenge_survey.txt"""
import sys
from gba_session import boot_to_menu, run

def survey(stage, frames):
    g = boot_to_menu(cache=True)
    run(g, 240, {10: 'D', 30: 'D', 60: 'A'})                     # Mode Select -> Stage Challenge select (gba_challenge_failure.py)
    script = {10 + 16 * k: 'R' for k in range(stage)}
    start = 10 + 16 * stage + 30; script[start] = 'A'
    run(g, start + 1, script)
    result = None
    for f in range(frames):
        g.run_frames(1, 0)
        v = g.r8(0x03002994)
        if v and result is None: result = (f + 1, v, g.r16(0x03002c10), g.r16(0x03002c24))
        if result and f + 1 > result[0] + 5: break
    return g.r8(0x03000210), g.r8(0x03000211), result

if __name__ == '__main__':
    a, b = int(sys.argv[1]), int(sys.argv[2]); frames = int(sys.argv[3]) if len(sys.argv) > 3 else 2400
    for s in range(a, b + 1):
        sb, mode, r = survey(s, frames)
        print('stage %d byte %d mode %d result %s' % (s, sb, mode, 'none' if r is None else 'frame %d value %d scores %d %d' % r), flush=True)
