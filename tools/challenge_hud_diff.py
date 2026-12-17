"""Compare the iPad Stage Challenge screens (HD 1.0 render nodes) with the port, call by call.

The original's drawStartChallenge (0x369c4), renderChallengeHud (0x37328), drawChallengeClear (0x363dc),
drawChallengeFailed (0x36f10) and clock2D (0x20e54) run under Unicorn (tools/oracle/hd_env.py) with the
game state they read replaced by hooks; Render::drawImage (0x1a250), Render::printString (0x1a19c) and
BHLib_RenderFilledRect (0xaae8) are logged. Render::drawFrame and Render::drawButton run for real.
The port prints the same calls with CCR_CHALLENGE_HUD_TRACE=1.
usage: challenge_hud_diff.py [ccr.exe]"""
import os
import struct
import subprocess
import sys
from pathlib import Path

from unicorn import UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_R0, UC_ARM_REG_SP

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / 'tools' / 'oracle'))
import hd_env  # noqa: E402
from ios_oracle import s32, u2f  # noqa: E402

DRAW_IMAGE, PRINT_STRING, FILLED_RECT = 0x1a250, 0x1a19c, 0xaae8
STAGE_NUMBER, BCD_TIME, GAME_BCD_TIME, CHALLENGE_TIME, GET_DATA = 0x159c8, 0x181f4, 0x1819c, 0x37144, 0x3bcb4
CHALLENGE_TYPE, MOUSE_COUNT, CAT_SCORE, TEAM_SCORE = 0x35794, 0x357a0, 0x357ac, 0x357c8
STAGE_GLOBAL, SPARKLE_GLOBAL, CLOCK_TOTAL = 0x259fc4, 0x251b38, 0x259b80


def bcd(seconds):
    return (seconds // 60) << 16 | (seconds % 60 // 10) << 12 | (seconds % 10) << 8


def main():
    exe = Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT / 'build/game/ccr.exe'
    env = hd_env.make()
    o = env.o
    state = {}
    calls = []

    def ret(uc, value):
        uc.reg_write(UC_ARM_REG_R0, value & 0xffffffff)
        uc.reg_write(UC_ARM_REG_PC, uc.reg_read(UC_ARM_REG_LR))

    def hook(uc, address, size, data):
        a = address & ~1
        r = [uc.reg_read(UC_ARM_REG_R0 + i) for i in range(4)]
        sp = uc.reg_read(UC_ARM_REG_SP)
        st = lambda k: struct.unpack('<I', bytes(uc.mem_read(sp + 4 * k, 4)))[0]
        if a == DRAW_IMAGE:
            calls.append(f'drawImage {r[0]} {r[1]} {u2f(r[2]):.2f} {u2f(r[3]):.2f} {st(0)} {u2f(st(1)):.3f} {st(2)}')
        elif a == PRINT_STRING:
            text = bytearray()
            p = r[0]
            while (c := bytes(uc.mem_read(p, 1))[0]):
                text.append(c)
                p += 1
            assert st(4) == 0 and st(5) & 0xff == 1, (text, st(4), st(5))
            font = 1 if s32(st(6)) == 2 else 0
            calls.append(f'printString {text.decode("latin-1")} {u2f(r[1]):.2f} {u2f(r[2]):.2f} '
                         f'{r[3] & 0xff} {st(0) & 0xff} {st(1) & 0xff} {st(2) & 0xff} {u2f(st(3)):.3f} {font}')
        elif a == FILLED_RECT:
            assert (u2f(r[0]), u2f(r[1]), u2f(r[2]), u2f(r[3])) == (0, 0, 1024, 768) and st(0) == st(1) == st(2) == 0
            calls.append(f'fillRect {st(3)}')
        elif a == STAGE_NUMBER:
            return ret(uc, state['stage'])
        elif a == BCD_TIME:
            return ret(uc, state['bcd'])
        elif a == GAME_BCD_TIME:
            return ret(uc, state['game_bcd'])
        elif a == CHALLENGE_TIME:
            return ret(uc, state['times'][r[0]])
        elif a == GET_DATA:
            return ret(uc, state['sel'] if r[0] == 0 else 0)
        elif a == CHALLENGE_TYPE:
            return ret(uc, state['type'])
        elif a == MOUSE_COUNT:
            return ret(uc, state['mice'])
        elif a in (CAT_SCORE, TEAM_SCORE):
            return ret(uc, state['scores'][r[0]])
        else:
            return
        ret(uc, 0)

    for a in (DRAW_IMAGE, PRINT_STRING, FILLED_RECT, STAGE_NUMBER, BCD_TIME, GAME_BCD_TIME, CHALLENGE_TIME, GET_DATA,
              CHALLENGE_TYPE, MOUSE_COUNT, CAT_SCORE, TEAM_SCORE):
        o.uc.hook_add(UC_HOOK_CODE, hook, begin=a, end=a)

    def run(function, request, **values):
        state.update(values)
        o.write(STAGE_GLOBAL, struct.pack('<i', state.get('stage', 0)))
        o.write(SPARKLE_GLOBAL, struct.pack('<i', state.get('sparkle', 0)))
        o.write(CLOCK_TOTAL, struct.pack('<i', state.get('total', 30)))
        calls.clear()
        o.call(function, 0)
        cases.append((request, list(calls)))

    cases = []
    for stage in range(25):
        run(0x369c4, f'S {stage}', stage=stage)
    for kind in range(6):
        for mice, s0, s1 in ((0, 0, 0), (7, 20, 19), (100, 5, 13), (123, 999, 100), (48, 0, 20)):
            run(0x37328, f'H {kind} {mice} {s0} {s1}', type=kind, mice=mice, scores=(s0, s1))
    for stage in (0, 7, 13, 23, 24):
        limit = 60 if stage == 24 else 30
        for clear in (1, 17, limit - 1):
            for previous in (0, 95, 3725):
                for sel, sparkle in ((0, 0), (1, 5), (0, 11), (2, 3)):
                    times = [0] * 25
                    times[stage] = 7
                    times[(stage + 1) % 25] = previous
                    run(0x363dc, f'C {stage} {clear} {previous} {sel} {sparkle}', stage=stage, bcd=bcd(limit - clear),
                        times=times, sel=sel, sparkle=sparkle)
        for sel, sparkle in ((0, 0), (1, 7), (2, 11)):
            run(0x36f10, f'F {stage} {sel} {sparkle}', stage=stage, sel=sel, sparkle=sparkle)
    for total in (30, 60):
        for left in sorted({0, 1, 2, 3, 9, 10, 17, 29, 30, total - 1, total}):
            game_left = min(total, left + 1)
            run(0x20e54, f'K {bcd(game_left)} {bcd(left)} {total}', game_bcd=bcd(game_left), bcd=bcd(left), total=total)

    port = subprocess.run([str(exe), str(ROOT / 'local/cache/assets')],
                          env=dict(os.environ, CCR_HEADLESS='1', CCR_CHALLENGE_HUD_TRACE='1'),
                          capture_output=True, text=True, encoding='latin-1',
                          input='\n'.join(request for request, _ in cases) + '\n').stdout.splitlines()
    rows = 0
    for request, expected in cases:
        actual = []
        while port and port[0] != 'end':
            actual.append(port.pop(0))
        if port:
            port.pop(0)
        if actual != expected:
            for n, (ref, got) in enumerate(zip(expected + ['(none)'] * len(actual), actual + ['(none)'] * len(expected)), 1):
                if ref != got:
                    raise SystemExit(f'{request}: call {n}: HD {ref} | port {got}')
        rows += len(expected)
    print(f'{len(cases)} iPad Challenge screens and {rows} draw calls match')


if __name__ == '__main__':
    main()
