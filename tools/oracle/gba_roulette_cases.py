"""Cases for the GBA battle roulette position roll (ROM routine 0x08007C0C), run on the user's own ROM under Unicorn.
Every answer is the ROM's own result: the random source 0x080054F4 returns the case's draws, the sound routine 0x08024930 returns at once.
Draw boundaries per time, rank and player come from a grid over 0..32767 plus bisection of each change.
Line: minutes seconds player rank previous draw1 draw2 position event special (draw2 is 0 unless the ROM rerolls).
usage: py -3 tools/oracle/gba_roulette_cases.py   -> local/oracle/gba_roulette_cases.txt"""
import hashlib, os, random, sys
from pathlib import Path
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gba_oracle import GBA, STOPADDR
from unicorn import UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_SP

ROOT = Path(__file__).resolve().parents[2]
ROUTINE, RANDOM, SOUND = 0x08007C0C, 0x080054F4, 0x08024930
TIMER, ROLL_PREV, ROLL_PLAYER, ROLL_RANK = 0x03002DB8, 0x03002DC4, 0x03002CB8, 0x03002C12
MODE, EVENT_TABLE_FLAG, SPECIAL = 0x03002990, 0x03002CC0, 0x03002CC8
OBJ = 0x02038000                                                     # 64-byte object in free EWRAM
TIMES = [(2, 30), (1, 0), (0, 59), (0, 30), (0, 29), (0, 0)]
RANKS = [-1, 0, 1, 2, 3]; PLAYERS = [0, 1, 2, 3]
LAST = 32767; GRID = 32
OUT = ROOT / 'local/oracle/gba_roulette_cases.txt'

g = GBA(str(ROOT / 'analysis/gba/ccr.gba')); uc = g.uc
snap = g.save_state()
st = {'draws': [0, 0], 'calls': 0}

def on_random(u, addr, size, data):                                  # returns the next draw in r0 and goes back to the caller
    i = st['calls']; st['calls'] += 1
    u.reg_write(UC_ARM_REG_R0, st['draws'][min(i, 1)]); u.reg_write(UC_ARM_REG_PC, u.reg_read(UC_ARM_REG_LR))
def on_sound(u, addr, size, data):
    u.reg_write(UC_ARM_REG_PC, u.reg_read(UC_ARM_REG_LR))
uc.hook_add(UC_HOOK_CODE, on_random, begin=RANDOM, end=RANDOM)
uc.hook_add(UC_HOOK_CODE, on_sound, begin=SOUND, end=SOUND)

def run(minutes, seconds, player, rank, previous, draw1, draw2=0):
    g.load_state(snap)                                              # every call starts from the same RAM
    st['draws'] = [draw1, draw2]; st['calls'] = 0
    uc.mem_write(OBJ, bytes(64)); uc.mem_write(OBJ + 3, bytes([1]))
    uc.mem_write(EVENT_TABLE_FLAG, bytes([0])); uc.mem_write(MODE, bytes([0]))
    uc.mem_write(TIMER, bytes([minutes, seconds])); uc.mem_write(ROLL_PLAYER, bytes([player]))
    uc.mem_write(ROLL_RANK + 20 * player, bytes([rank & 0xff])); uc.mem_write(ROLL_PREV, bytes([previous])); uc.mem_write(SPECIAL, bytes([0]))
    uc.reg_write(UC_ARM_REG_R0, OBJ); uc.reg_write(UC_ARM_REG_SP, 0x03007E00); uc.reg_write(UC_ARM_REG_LR, STOPADDR | 1)
    uc.emu_start(ROUTINE | 1, STOPADDR, count=100000)
    if uc.reg_read(UC_ARM_REG_PC) & ~1 != STOPADDR: raise RuntimeError('routine did not return')
    return {'position': g.r8(ROLL_PREV), 'event': uc.mem_read(OBJ + 0x19, 1)[0], 'special': g.r8(SPECIAL), 'calls': st['calls']}

def fmt(minutes, seconds, player, rank, previous, draw1, draw2, r):
    return '%d %d %d %d %d %d %d %d %d %d' % (minutes, seconds, player, rank, previous, draw1, draw2, r['position'], r['event'], r['special'])

def scan(minutes, seconds, player, rank):
    """Draws (with their results, previous 255) where the position changes, plus both ends of the range."""
    cache = {}
    def at(x):
        if x not in cache:
            r = run(minutes, seconds, player, rank, 255, x)
            if r['calls'] != 1: raise RuntimeError('unexpected random calls %d at draw %d' % (r['calls'], x))
            cache[x] = r
        return cache[x]
    def find(a, b):                                                 # change points x in [a, b) with position(x) != position(x+1)
        if at(a)['position'] == at(b)['position']: return []
        if b - a == 1: return [a]
        m = (a + b) // 2
        return find(a, m) + find(m, b)
    grid = list(range(0, LAST, GRID)) + [LAST]
    changes = [x for a, b in zip(grid, grid[1:]) for x in find(a, b)]
    return [(x, at(x)) for x in sorted({0, LAST} | {x for c in changes for x in (c, c + 1)})]

lines = []
for minutes, seconds in TIMES:
    for rank in RANKS:
        for player in PLAYERS:
            for x, r in scan(minutes, seconds, player, rank):
                lines.append(fmt(minutes, seconds, player, rank, 255, x, 0, r))

rng = random.Random(1)                                              # 200 random draws
for _ in range(200):
    minutes, seconds = rng.choice(TIMES); rank = rng.choice(RANKS); player = rng.choice(PLAYERS); draw = rng.randrange(LAST + 1)
    r = run(minutes, seconds, player, rank, 255, draw)
    if r['calls'] != 1: raise RuntimeError('unexpected random calls %d at draw %d' % (r['calls'], draw))
    lines.append(fmt(minutes, seconds, player, rank, 255, draw, 0, r))

rng = random.Random(2)                                              # 200 cases where the roll repeats the previous position
rerolls = 0
while rerolls < 200:
    minutes, seconds = rng.choice(TIMES); rank = rng.choice(RANKS); player = rng.choice(PLAYERS)
    draw1 = rng.randrange(LAST + 1); draw2 = rng.randrange(LAST + 1)
    p1 = run(minutes, seconds, player, rank, 255, draw1)['position']
    if run(minutes, seconds, player, rank, 255, draw2)['position'] == p1: continue     # the reroll would repeat p1 again
    r = run(minutes, seconds, player, rank, p1, draw1, draw2)
    if r['calls'] != 2 or r['position'] == p1: raise RuntimeError('reroll did not happen at draw %d' % draw1)
    lines.append(fmt(minutes, seconds, player, rank, p1, draw1, draw2, r)); rerolls += 1

OUT.parent.mkdir(parents=True, exist_ok=True)
OUT.write_text('\n'.join(lines) + '\n', encoding='utf-8', newline='\n')
counts = [0] * 13; event_of = {}; special_of = {}
for line in lines:
    v = [int(t) for t in line.split()]; pos = v[7]; counts[pos] += 1; event_of[pos] = v[8]; special_of[pos] = v[9]
print('cases', len(lines))
print('per position', ' '.join('%d:%d' % (p, c) for p, c in enumerate(counts)))
print('event per position', ' '.join('%d:%d' % (p, event_of.get(p, -1)) for p in range(13)))
print('special per position', ' '.join('%d:%d' % (p, special_of.get(p, -1)) for p in range(13)))
print('positions covered', sum(1 for c in counts if c), 'of 13')
print('sha256', hashlib.sha256(OUT.read_bytes()).hexdigest())
