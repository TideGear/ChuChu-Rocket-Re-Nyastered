"""Capture both editors from the ROM's Mode Select snapshot. No save files."""
from pathlib import Path

# Tool handlers 08013b48 through 08014128. Walk alternate rows in
# opposite directions, then try one more placement on the next free cell.
def placements(count, button='A'):
    return button + ''.join(('D' if i % 12 == 0 else 'L' if i//12 % 2 else 'R') + button
                            for i in range(1, count+1))


limits = {
    'Blue rocket limit': 'AS' + placements(1),
    'Red rocket limit': 'AS' + placements(1,'B'),
    'Yellow rocket limit': 'AS' + placements(1,'l'),
    'Green rocket limit': 'AS' + placements(1,'r'),
    'Team first pair limit': 'DAS' + placements(2),
    'Team second pair limit': 'DAS' + placements(2,'B'),
    'Soccer first pair limit': 'DDADDDDAS' + placements(2),
    'Soccer second pair limit': 'DDADDDDAS' + placements(2,'B'),
    'Stage hatch limit': 'ASS' + placements(4),
    'Stage cat limit': 'DDADASS' + placements(20),
    'Stage goal limit': 'DDAASS' + placements(30),
    'Stage mouse limit': 'DDAAS' + placements(100),
    'Puzzle editor play first': 'DDDASSSSSSA',
    'Puzzle editor no mice': 'DDDASSSSSSSA',
    'Puzzle editor mouse limit': 'DDDAS' + placements(100),
    'Puzzle editor cat limit': 'DDDASS' + placements(20),
    'Puzzle editor goal limit': 'DDDASSSS' + placements(30),
    'Puzzle editor arrow limit': 'DDDASSS' + placements(12),
}


def capture():
    from gba_session import boot_to_menu, save_frame, run
    out = Path('private/gba_stage')
    out.mkdir(parents=True, exist_ok=True)
    g = boot_to_menu()
    menu = g.save_state()

    def keys(script, frames=17):
        for key in script:
            run(g, frames, {0:key})

    def shot(name, loop):
        actual = g.r32(0x030016a0)
        assert actual == loop + 1, (name, hex(actual))
        save_frame(g, out / (name + '.png'))

    def symbols(prefix):
        # English keyboard, R at 0801a570 toggles the two pages.
        for script, suffix, page in [('r','symbols',1), ('RA','mark',1), ('r','restored',0)]:
            keys(script)
            assert g.r8(0x0300344c) == page
            shot(prefix+' '+suffix,0x0801a4e0)

    # 0800cb40 dispatch, 0801179c kind list and 080116b4 challenge list.
    g.uc.mem_write(0x03002ee8, bytes([5]))
    keys('A',85)
    start = g.save_state()
    # 08010ff8 and Create New (080132a8..080132e4) close all four edges.
    # Check the actual cells, since the frame alone can hide a missing wall.
    def check_edges():
        for y in range(9):
            for x in range(12):
                cell = g.r16(0x03002fa0 + 2*(12*y+x))
                assert cell == ((0x8000 if y == 0 else 0x2000 if y == 8 else 0) |
                                (0x4000 if x == 0 else 0x1000 if x == 11 else 0))

    for kind, script in enumerate(['A','DA','DDAA','DDADA','DDADDA','DDADDDA','DDADDDDA','DDDA']):
        g.load_state(start)
        keys(script)
        assert g.r8(0x03002f78) == kind
        check_edges()
        if kind < 7:
            name = ['Four player editor','Team editor'][kind] if kind < 2 else f'Challenge editor {kind-1}'
            shot(name,0x08010ff8)
    g.load_state(start)
    keys('AA')
    assert g.r16(0x03002fa0) == g.r16(0x03003060) == 0x4000
    keys('SSSSlA')
    check_edges()
    for name, script, callback in [('Stage warning','ASSSSA',0x080114c8),
                                   ('No stage files','ASSSSB',0x080114c8),
                                   ('Stage confirmation','ASSSSl',0x08011504),
                                   ('Stage pause','AT',0x08011600)]:
        g.load_state(start)
        keys(script)
        shot(name,callback)
    # Four rockets and four hatches facing up, down, left and right.
    # 08013d7c calls 080135d4 with the button-specific cell value.
    g.load_state(start)
    keys('ASARBRlRrSDDDDRARBRlRr')
    assert [g.r16(0x03002fa0 + 2*(48+x)) for x in range(4,8)] == [0x13,0x11,0x12,0x10]
    shot('Hatch directions',0x08010ff8)
    keys('SS')
    hatched = g.save_state()
    keys('A',64)
    # Save shows every destination. 0801c03c caps the cursor at row 5,
    # then 0801c06c advances the top index until the last file.
    first = g.save_state()
    for steps, name, top in [(6,'Stage seventh slot',1), (19,'Stage last slot',19)]:
        keys('D'*steps)
        assert (g.r8(0x03003518),g.r8(0x030034d4),g.r8(0x03003520)) == (5,top,25)
        shot(name,0x0801be1c)
    keys('A',100)
    keys('B',65)
    assert g.r8(0x03003520) == 1
    shot('Stage last read',0x0801be1c)
    g.load_state(first)
    keys('A',100)
    keys('B',65)
    shot('Hatch preview',0x0801be1c)
    g.load_state(hatched)
    keys('S')
    # Three frames from the button to the board's first movement (key, 0800c248,
    # then 0800c2ec), so 15 here is the port's twelfth tick.
    keys('A',15)
    shot('Hatch trial',0x0800c2ec)
    g.load_state(start)
    keys('DDAA')
    assert g.r8(0x03002f78) == 2
    # 08013b48 rightward mouse, 08013fc4 goal three spaces away.
    keys('SrRRRSASS')
    assert g.r16(0x03002fa0) == 0xc100 and g.r16(0x03002fa6) == 0x8020
    ready = g.save_state()
    keys('A',64)
    shot('Challenge save slots',0x0801be1c)
    keys('A',64)
    shot('Stage comment',0x0801a4e0)
    blank = g.save_state()
    symbols('Stage')
    g.load_state(blank)
    keys('DA')
    shot('Stage comment A',0x0801a4e0)
    keys('T',90)
    # File 08013308. B at 0801bc2c (overwrite) or 0801bc88 (delete)
    # returns to the list without changing the saved name or board.
    named = g.save_state()
    for button, action, prompt in [('A','overwrite',0x0801bb4c),('r','delete',0x0801bc4c)]:
        g.load_state(named)
        keys(button,65)
        keys('A',24)
        shot('Challenge '+action+' prompt',prompt)
        keys('B',24)
        shot('Challenge '+action+' cancelled',0x0801be1c)
    g.load_state(named)
    keys('B',65)
    shot('Challenge load preview',0x0801be1c)
    keys('A',65)
    shot('Challenge board loaded',0x08010ff8)
    assert g.r16(0x03002fa0) == 0xc100 and g.r16(0x03002fa6) == 0x8020

    # 0801343c accepts A or R for normal or fast playback.
    for button, name in [('r','Fast stage trial'),('A','Challenge stage trial')]:
        g.load_state(ready)
        keys('S')
        keys(button,15)   # as Hatch trial
        shot(name,0x0800c2ec)
    # 0800c31e counts down to the return to the board. No extra input.
    run(g,180,{})
    shot('Stage trial return',0x08010ff8)

    # File 08013308 and Play 0801343c raise 080126ac messages.
    for name, script in [('Four rockets needed','ASSASSA'),('Team rockets needed','DASSASSA'),
                         ('Soccer rockets needed','DDADDDDASSASSA'),('Stage trial needs mice','DDAASSSSSA')]:
        g.load_state(start)
        keys(script)
        shot(name,0x080114c8)

    for name, script in limits.items():
        g.load_state(start)
        keys(script)
        shot(name,0x080114c8)

    # 08014240 Select to File, 080151f8 A Save and B Read.
    g.load_state(menu)
    g.uc.mem_write(0x03002ee8, bytes([6]))
    keys('A',85)
    keys('SSSS')
    keys('A',64)
    shot('Empty character save',0x0801cfa0)
    keys('A',64)
    symbols('Character')
    keys('T',100)
    keys('B',65)
    shot('Character reread',0x0801cfa0)


if __name__ == '__main__':
    capture()
