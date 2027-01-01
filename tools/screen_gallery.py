"""Local, offline screen comparison. Run from repo root with the full asset cache.

py -3.12 tools/oracle/dc_offline_gallery.py
py -3.12 tools/oracle/gba_link_gallery.py
py -3.12 tools/oracle/gba_help_gallery.py
py -3.12 tools/oracle/gba_stage_gallery.py
py -3.12 tools/oracle/gba_pause_gallery.py
py -3.12 tools/oracle/gba_gallery_trace.py
py -3.12 tools/oracle/ios_phone_gallery.py
py -3.12 tools/oracle/ios_lobby_gallery.py
py -3.12 tools/oracle/ios_pause_gallery.py
py -3.12 tools/screen_gallery.py capture --refresh
py -3.12 tools/screen_gallery.py wide capture --refresh
py -3.12 tools/screen_gallery.py wide build
py -3.12 tools/screen_gallery.py build
py -3.12 tools/screen_gallery.py audit
py -3.12 tools/screen_gallery.py wide audit

Capture reuses cached shots unless refreshed or selected by screen name.
Requires build/game/ccr.exe, local/cache/assets, local/setup_speed/as2 and local/kbcap/E01_AB.bin.
Build requires local oracle outputs listed in screen_references.json.
Keep all media and generated pages local.
"""
from pathlib import Path
from html import escape
import shutil, os, sys, subprocess, json, concurrent.futures, tempfile, time
from PIL import Image, ImageDraw, ImageFont

if __package__:
    from .oracle.gba_stage_gallery import limits
    from .screen_inventory import inventory
else:
    from oracle.gba_stage_gallery import limits
    from screen_inventory import inventory

# Absolute, since some shells set NoDefaultCurrentDirectoryInExePath and Windows
# then refuses to start a program from a relative path.
EXE = str(Path('build/game/ccr.exe').resolve())
OUT = Path('private/comparison')
OUT.mkdir(parents=True, exist_ok=True)
looks = {'dc': ('dreamcast', 'pad', '640x480'), 'pad': ('mobile', 'pad', '1024x768'), 'phone': ('mobile', 'phone', '960x640')}
cases = {}

# Create a Stage has the disc's button places in the Dreamcast look and the GBA's in the others.
# Its recipes name the action: ^ _ < > face up, down, left, right; 1 Save, 2 Load, 3 Create New, 4 Delete, 5 fast.
gba_buttons = str.maketrans('^_<>12345', 'ExcvExcvv')
stage_buttons = {'dc': str.maketrans('^_<>12345', 'vEcxvcExc'), 'pad': gba_buttons, 'phone': gba_buttons}

def add(name, mode, ticks=60, keys='', tick=5, versions=looks, **env):
    if keys:
        env.update(KEYS=keys, KEY_TICK=tick)
    for v in versions:
        own = env.copy()
        if mode == 'DC_EDIT':
            own.update({k:own[k].translate(stage_buttons[v]) for k in ('KEYS','KEYS2') if k in own})
        cases[name, v] = mode, ticks, own

add('Startup', 'STARTUP', 50)
add('Studio', 'STARTUP', 200)
add('Title', 'DC_TITLE')
add('Memory card', 'DC_VMU_SELECT', versions=['dc'])
add('Main menu', 'MENU')
add('Demo', 'DC_DEMO', 480, versions=['dc'])
add('Puzzle select', 'STAGES', 90)
add('Puzzle planning', 'puzzle 0')
for v,swipe in zip(looks,['30:342,75>342,12','30:543,115>543,20','30:500,105>500,10']):
    add('Puzzle placed','puzzle 0',65,versions=[v],CLICKS=swipe)
add('Team ranking','battle 0 1 3,3,3',5050,MINUTES=1,TEAM=1,NO_INTRO=0)
add('Puzzle running', 'puzzle 0', 88, ' ', 30)
add('Puzzle pause', 'puzzle 0', 120, 'p', 60)
add('Puzzle quit selected', 'puzzle 0', 120, 'p', 60, KEYS2='R', KEY_TICK2=100)
add('Puzzle clear', 'puzzle 0', 335, FORCE_CLEAR_TICK=20)
add('Puzzle failure', 'puzzle 29', 647, ' ', 108, ['dc'])
add('Puzzle failure', 'puzzle 20', 90, ' ', 30, ['pad','phone'])
add('Challenge select', 'CHALLENGE_SELECT', 90)
for i in range(5):
    for v in looks:
        moves = 'D'*(i*5+4) if v=='phone' else 'RRRR'+'D'*i
        name = 'Challenge Final' if i==4 else f'Challenge E{i+1}'
        add(name,'CHALLENGE_SELECT',170,moves,90,[v])
        add('GBA Final' if i==4 else f'GBA E{i+1}','CHALLENGE_SELECT',170,moves,90,[v],CHALLENGE_BOARDS='gba')
add('Challenge start', 'challenge 0', 45, NO_INTRO=0)
add('Challenge play', 'challenge 0', 500)
add('Challenge pause', 'challenge 0', 550, 'p', 480)
add('Challenge quit selected', 'challenge 0', 550, 'p', 480, KEYS2='R', KEY_TICK2=530)
objectives = {1:'B1', 2:'C1', 3:'D1', 4:'E1', 24:'Final'}
for stage,label in objectives.items():
    for prefix,boards in [('Challenge','dreamcast'),('GBA','gba')]:
        add(f'{prefix} {label} intro', f'challenge {stage}', 45, NO_INTRO=0, CHALLENGE_BOARDS=boards)
        add(f'{prefix} {label} play', f'challenge {stage}', 500, CHALLENGE_BOARDS=boards)
        add(f'{prefix} {label} pause', f'challenge {stage}', 550, 'p', 480, CHALLENGE_BOARDS=boards)
add('Challenge clear', 'challenge 0', 880, FORCE_CLEAR_TICK=100)
add('Challenge timeout', 'challenge 0', 2450)
add('Players', 'BATTLE', 90)
add('Battle settings', 'BATTLE', 155, 'E', 90, ['pad','phone'])
add('Team players', 'TEAM_BATTLE', 90, versions=['dc'])
for n,t in [('Battle start',60),('Battle play',900),('Battle final seconds',3900),('Battle countdown',4348),('Battle ranking',5050)]:
    add(n,'battle 0 1 3,3,3',t,MINUTES=1,NO_INTRO=0)
add('Battle pause','battle 0 1 3,3,3',750,' ',690)
for n,flags in [('Team start',dict(TEAM=1)),('Split start',dict(SPLIT=1)),('Split team start',dict(SPLIT=1,TEAM=1))]:
    add(n,'battle 0 1 3,3,3',108,versions=['pad','phone'] if 'Split' in n else looks,**flags)
add('Team battle','battle 0 1 3,3,3',900,TEAM=1)
add('Team pause','battle 0 1 3,3,3',750,' ',690,TEAM=1)
add('Puzzle editor','DC_PUZZLE_EDIT')
for n,k in [('Stage types',''),('Challenge types','DDE'),('Four player editor','E'),('Team editor','DE'),('No stage files','Eqq2'),('Stage files','ETERxRcRvRT^qqqq1'),('Stage confirmation','Eqq3'),('Stage pause','Ep'),('Stage trial','ETERxRcRvRT^qqqq1ETE'),('Stage warning','Eqq1')]:
    add(n,'DC_EDIT',12,k)
for i in range(5):
    add('Challenge editor '+str(i+1),'DC_EDIT',12,'DDE'+'D'*i+'E')
for n,k in [('Character editor',''),('Character file','q'),('Character colors','T'),('Character animation','TT'),('Character copy','TTT'),('Paste character','TTTE'),('Character pause','p'),('Character files','qc'),('Character save','qv'),('New character','qE'),('Character name','qvE'),('Editor downloads','qcc'),('Download destination','qccRE')]:
    add(n,'GBA_CHAR_EDIT',12,k,CLEAR_ALL=1)
add('Help','HELP')
for i,(topic,dc,mob) in enumerate([
        ('Basics',6,6),('Battle',2,1),('Team',1,1),('Challenge',2,2),('Puzzle',2,2),
        ('Puzzle editor',2,0),('Network',4,0),('Homepage',1,0),('Options',1,1)]):
    for j in range(max(dc,mob)):
        title=f'Help - {topic} {j+1}'
        if j<dc:
            add(title,'HELP',120,'D'*(i+(i>0)+(i==8))+'E'*(j+1),30,['dc'])
        if j<mob:
            for v in ['pad','phone']:
                add(title,'HELP',185,('E' if v=='phone' else '')+'D'*[0,3,4,2,1,0,0,0,5][i]+'E',65,[v],KEYS2='R'*j,KEY_TICK2=162)
add('Tutorial','BASICS',150,versions=['pad','phone'])
add('Options','OPTIONS')
for i,n in enumerate(['General','Battle rules','Records','Language','Keyboard','Phrase','Phrase prompt']):
    add(n,'OPTIONS',100,versions=['dc'],OPTIONS_SUB=10+i)
for i,n in enumerate(['Sounds','Language','Settings','Costumes'],1):
    add(n,'OPTIONS',200,versions=['pad','phone'],OPTIONS_SUB=i)
add('Settings','OPTIONS',100,versions=['dc'],OPTIONS_SUB=3)
for r in (8,16,23):
    add('Settings row '+str(r+1),'OPTIONS',150,OPTIONS_SUB=f'3,{r}')
add('Split battle','battle 0 1 3,3,3',700,versions=['pad','phone'],SPLIT=1)
add('Split team','battle 0 1 3,3,3',700,versions=['pad','phone'],SPLIT=1,TEAM=1)
add('Battle stages','DC_BATTLE_STAGES',100,versions=['dc'])
add('Puzzle intro','puzzle 1',3,NO_INTRO=0)
add('GBA unlock','GBA_ENDING',60,GBA_ENDING=1,GBA_ROLL=2657)
add('GBA completion','GBA_ENDING',90,GBA_ENDING=2,GBA_ROLL=2657)
for i in range(5):
    add('Unlock '+str(i+1),'DC_STAFFROLL_CHAO' if i==4 else 'DC_STAFFROLL',4900,versions=['dc'],CLEAR_GROUPS=(1<<(i+1))-1)
    add('Unlock '+str(i+1),'UNLOCK_'+str(i),35,versions=['pad','phone'])
add('Online','DC_NET_LOBBY')
for i,v in enumerate(looks):
    # Test mode binds to loopback. Leave each port without a host to exercise
    # discovery, the cancellable wait and the client's eight-second timeout.
    port = 30180+i
    add('Server search','DC_NET_LOBBY',64,'D',25,[v],NET_PAGE=1,ONLINE='find,1',NET_PORT=port)
    add('Connecting','DC_NET_LOBBY',64,versions=[v],NET_PAGE=1,ONLINE='join,1',NET_PORT=port+4)
    add('Online connection error','DC_NET_LOBBY',540,versions=[v],NET_PAGE=1,ONLINE='join,1',NET_PORT=port+8)
    add('After timeout','DC_NET_LOBBY',565,'E',530,[v],NET_PAGE=1,ONLINE='join,1',NET_PORT=port+12)
    add('Waiting for guests','DC_NET_LOBBY',90,versions=[v],NET_PAGE=3,ONLINE='host,1,0',NET_PORT=port+16,NET_NAME='Alice')
for i,n in enumerate('Servers Rooms Room Seat Rules Leave History Player Report Warning'.split(),1):
    add('Online '+n,'DC_NET_LOBBY',12,NET_PAGE=i)
add('Recent players','DC_NET_LOBBY',12,NET_PAGE=7)
add('Known player','DC_NET_LOBBY',12,NET_PAGE=8)
add('Blocked player','DC_NET_LOBBY',12,NET_PAGE=8)
add('Credits','CREDITS',300,versions=['pad','phone'])
add('Staff roll','DC_STAFFROLL',315,versions=['dc'])
add('Staff roll alternate','DC_STAFFROLL_CHAO',1046,versions=['dc'])
add('GBA credits','GBA_ENDING',35,GBA_ROLL=555)
add('GBA connection','GBA_HELP',65)
add('GBA connected','GBA_HELP',160)
add('GBA home','GBA_HELP',165,'E',155,CLEAR_ALL=1)
add('Download Corner 2','GBA_HELP_BACK',10)
help_route = ['Snow destination','Fire destination','Saved pair']
parade = [f'Cat parade {phase+1}' for phase in range(4)]
for phase,n in enumerate(parade):
    add(n,'GBA_HELP',158+phase*8,'xTp',154,DLC_SKIN='GBA_CUSTOM')
for i,(x,y,count) in enumerate([(30,33,2),(30,49,4),(30,65,5),(180,33,1),(180,49,1),(30,81,2),(30,97,4),(30,113,1),(30,129,2)]):
    for j in range(count):
        for v,(_,_,size) in looks.items():
            w,h=map(int,size.split('x'))
            def pos(x,y):
                return f'{round(w/2+(x-120)*w/240)},{round(h/2+(y-80)*w/240)}'
            if i==7:
                # Press the lower half of both red buttons. Confirm, return
                # through GBA_HELP_BACK and re-open the populated pair.
                path=['158:'+pos(x,y),'160:'+pos(60,128)]
                for step,n in enumerate(help_route):
                    path.append(f'{162+4*step}:'+pos(208 if step==1 else 168,115))
                    add(n,'GBA_HELP',164+4*step,'E',154,[v],CLEAR_ALL=1,CLICKS=';'.join(path))
                    path.append(f'{164+4*step}:-1,0')
            clicks=['158:'+pos(x,y)]+[str(160+k)+':'+pos(60,128) for k in range(j)]
            add('Download Corner 1' if i==7 else f'GBA help {i+1}.{j+1}','GBA_HELP',170,'E',154,[v],CLEAR_ALL=1,CLICKS=';'.join(clicks))

for i,n in [(3,'play first'),(1,'load'),(2,'delete'),(4,'empty'),(5,'warning'),(6,'no mice'),(7,'save'),(8,'saving')]:
    add('Puzzle editor '+n,'DC_PUZZLE_EDIT',40,EDIT_FILES=i)
for tool,title in enumerate('Play Walls Mice Cats Solution Rockets Holes'.split(),1):
    add('Puzzle editor - '+title,'DC_PUZZLE_EDIT',8,EDIT_TOOL=tool)
for tool,title,limit in [(3,'mouse',100),(4,'cat',20),(5,'arrow',12),(6,'goal',30)]:
    moves=[]
    for i in range(limit+1):
        row,col=divmod(i,12)
        moves.append(f'{tool},{11-col if row%2 else col},{row},A')
    add('Puzzle editor '+title+' limit','DC_PUZZLE_EDIT',20,EDIT_SCRIPT=';'.join(moves))
add('Editor wraparound','DC_PUZZLE_EDIT',10,EDIT_SCRIPT='2,11,8,A;2,11,8,B')
add('Puzzle editor comment','DC_PUZZLE_EDIT',40,EDIT_KEYBOARD='16,0,')
add('Puzzle editor pause','DC_PUZZLE_EDIT',40,EDIT_PAUSE=1)
# local/modecap/play/keys.txt places a right-facing mouse five cells from the rocket.
# The pit fixture uses the same cells. Port failure starts on tick 51, clear on 52.
for title,tool,tick in [('Puzzle editor trial',6,45),('Editor pit',7,91),('Editor launch',6,105),
                        ('Editor failed',7,200),('Editor solved',6,195)]:
    add(title,'DC_PUZZLE_EDIT',tick,EDIT_SCRIPT=f'3,2,3,B;{tool},7,3,A;1,7,3,A')
add('Roulette','battle 0 1 3,3,3',322,ROULETTE_FORCE=1)
add('Battle go','battle 0 1 3,3,3',108)
add('GBA 100 mice','challenge 23',45,NO_INTRO=0,CHALLENGE_BOARDS='gba')
add('GBA cat soccer','challenge 4',45,NO_INTRO=0,CHALLENGE_BOARDS='gba')
add('Puzzle editor confirmation','DC_PUZZLE_EDIT',40,'E')
for n,i in [('overwrite',7),('load confirm',1),('delete confirm',2)]:
    add('Puzzle editor '+n,'DC_PUZZLE_EDIT',40,EDIT_FILES=f'{i},0,1')
add('Puzzle editor populated','DC_PUZZLE_EDIT',40,EDIT_FILES=7)
add('Battle parade','battle 0 1 3,3,3',5800,MINUTES=1)

add('Studio','STARTUP',440,versions=['pad','phone'])
add('Binary Hammer','STARTUP',250,versions=['pad','phone'])
add('Team players','BATTLE',110,'R',85,['pad','phone'])
add('Puzzle loading','STAGES',130,'EE',90,['pad','phone'])
add('Challenge loading','CHALLENGE_SELECT',130,'EE',90,['pad','phone'])
add('Tutorial pause','BASICS',210,'p',165,['pad','phone'])
add('Staff thanks','DC_STAFFROLL_PLAIN',4900,versions=['dc'])
add('Team stages','TEAM_BATTLE',125,'T',90,['dc'])
add('Team stages','BATTLE',200,'R',85,['pad','phone'],KEYS2='E',KEY_TICK2=130)
# Seed 4 produces the same solo winner as prize_04280 without forcing the result.
add('Battle sign','battle 0 4 3,3,3',5900,versions=['dc'],MINUTES=1,WINS='2,2,2,2')
add('Battle sign','battle 0 1 3,3,3',5900,versions=['pad','phone'],MINUTES=1,WINS='2,2,2,2')
add('Team sign','battle 0 1 3,3,3',5900,MINUTES=1,WINS='2,2,2,2',TEAM=1)
for n,k in [('Stage save populated','1'),('Stage overwrite','1E'),('Stage delete prompt','4E'),('Stage load','2')]:
    add(n,'DC_EDIT',12,'ETERxRcRvRT^qqqq1E'+k)
for n,k in [('Character overwrite','qvE'),('Character delete prompt','qxE'),('Character loaded','qcE')]:
    add(n,'GBA_CHAR_EDIT',12,k,CLEAR_ALL=1)


# Challenge stage with a rightward mouse at (0,0) and a goal at (3,0).
# Release Right before the trial so the cursor doesn't repeat on return.
stage_ready = 'DDEET>RRRTETT'
# GbaCharEditMode::keyRect, key row 2 column 0. Tablet offset (32,98).
stage_key_a = {'dc':'57,269','pad':'107,460','phone':'75,362'}
file_prompts = {'Challenge overwrite prompt':'1E', 'Challenge overwrite cancelled':'1E',
                'Challenge delete prompt':'4E', 'Challenge delete cancelled':'4E'}
for n,suffix in file_prompts.items():
    for v,key_a in stage_key_a.items():
        clicks = '7:'+key_a
        if n.endswith('cancelled'):
            # No on the named-file dialog, including the tablet canvas offset.
            clicks += ';12:' + {'dc':'443,377','pad':'614,584','phone':'582,486'}[v]
        add(n,'DC_EDIT',16,stage_ready+'1E',versions=[v],CLICKS=clicks,KEYS2='E'+suffix,KEY_TICK2=9)
stage_route = ['Challenge save slots','Stage comment','Stage comment A','Challenge load preview',
               'Challenge board loaded','Fast stage trial','Challenge stage trial','Stage trial return']
for j,n in enumerate(stage_route[:5]):
    for v,key_a in stage_key_a.items():
        opts = {'CLICKS':'7:'+key_a} if j>=2 else {}
        if j>=3:
            opts.update(KEYS2='E2' if j==3 else 'E2E',KEY_TICK2=9)
        add(n,'DC_EDIT',12,stage_ready+('1' if j==0 else '1E'),versions=[v],**opts)
for n,k,t in zip(stage_route[5:],('T5','TE','TE'),(12,12,192)):
    add(n,'DC_EDIT',t,stage_ready+k,0,KEYS_UP='R',KEYUP_TICK=1)
stage_errors = {'Four rockets needed':'ETT^TT1','Team rockets needed':'DETT^TT1',
                'Soccer rockets needed':'DDEDDDDETT^TT1','Stage trial needs mice':'DDEETTTTTE'}
# Full cache routes Puzzle through DC_PUZZLE_EDIT, already captured above.
stage_limits = [n for n in limits if not n.startswith('Puzzle editor ')]
for n in stage_limits:
    add(n,'DC_EDIT',12,limits[n].translate(str.maketrans('ABSlr','ExTcv')))
hatches = 'ETERxRcRvT' + 'DDDDR^R_R<R>'
slot_pages = {'Stage seventh slot':'D'*6, 'Stage last slot':'D'*24, 'Stage last read':'D'*24+'E2'}
for n,suffix in slot_pages.items():
    add(n,'DC_EDIT',12,hatches+'TT1'+suffix,0,KEYS_UP='D',KEYUP_TICK=1)
hatch_states = {'Hatch directions':'', 'Hatch preview':'TT1E2', 'Hatch trial':'TTTE'}
for n,suffix in hatch_states.items():
    # Capture the trial before randomly timed spawns obscure the hatches.
    add(n,'DC_EDIT',1 if n == 'Hatch trial' else 12,hatches+suffix,0,KEYS_UP='R',KEYUP_TICK=1)
keyboards = ['Stage symbols','Stage mark','Stage restored','Empty character save',
             'Character symbols','Character mark','Character restored','Character reread']
add('Empty character save','GBA_CHAR_EDIT',15,'qv',CLEAR_ALL=1)
for v in looks:
    switch,bang = {'dc':('550,454','92,227'),'pad':('878,694','161,404'),'phone':('846,596','129,306')}[v]
    clicks = ['7:'+switch,'9:'+bang,'11:'+switch]
    for j,n in enumerate(keyboards[:3],1):
        add(n,'DC_EDIT',16,stage_ready+'1E',versions=[v],CLICKS=';'.join(clicks[:j]))
    for j,n in enumerate(keyboards[4:],1):
        opts = dict(KEYS2='Ec',KEY_TICK2=13) if n == 'Character reread' else {}
        add(n,'GBA_CHAR_EDIT',16,'qvE',versions=[v],CLEAR_ALL=1,CLICKS=';'.join(clicks[:j]),**opts)
for n,k in stage_errors.items():
    add(n,'DC_EDIT',12,k)

# GBA team setup. Switch seat two to Human, then back to Computer to show skill.
for name,key in [('Linked players','RE'),('Linked CPU choice','REDE'),('Linked stage','RET')]:
    add(name,'TEAM_BATTLE',140,key,90,['dc'],BATTLE_BOARDS='gba')
    for v,human,cpu in [('pad','437,232','437,293'),('phone','360,185','360,272')]:
        clicks='100:'+human
        if name=='Linked CPU choice':
            clicks+=';115:'+cpu
        start={}
        if name=='Linked stage':
            start=dict(KEYS2='E',KEY_TICK2=130)
            clicks+=';185:'+('553,270' if v=='pad' else '526,134')
        add(name,'BATTLE',200,'R',85,[v],BATTLE_BOARDS='gba',CLICKS=clicks,**start)

# GBA board indices 0 and 8 match the two ROM opening layouts. Seeds select
# indices 1 and 2 on the next draw using BattleMode::nextBoard.
for name,board,ticks in [
    ('Linked round',0,45), ('Linked team play',0,240), ('Linked pause',0,350),
    ('Linked team countdown',0,8100), ('Linked team winner',0,8390),
    ('Linked team next round',0,8545), ('Linked four player',8,470),
    ('Linked countdown',8,7804), ('Linked winner',8,8170), ('Linked next round',8,8545)]:
    opts = dict(BATTLE_BOARDS='gba', BATTLE_FIELD='gba', CPU='gba', GBA_ROULETTE=1,
                BATTLE_CATS='gba', NEXT_BOARD='random', HUMANS=2, MINUTES=2)
    if board == 0:
        opts['TEAM']=1
    if name=='Linked pause':
        opts.update(KEYS=' ', KEY_TICK=290)
    if name.endswith('next round'):
        opts.update(KEYS='E', KEY_TICK=8500)
    add(name, f'battle {board} {37 if board==0 else 27} 0,0,0', ticks, **opts)

for name,mode in [('Custom battle','BATTLE'),('Custom team','TEAM_BATTLE')]:
    add(name,mode,155,'TT',90,['dc'])
    add(name,'BATTLE',205,'RE' if mode=='TEAM_BATTLE' else 'E',90,['pad','phone'],KEYS2='T',KEY_TICK2=180)
add('Custom challenge','CHALLENGE_SELECT',160,'T',105)
add('Custom puzzle','STAGES',160,'N',105,['dc'])
add('Custom puzzle','STAGES',170,'TTTTT',110,['pad','phone'],EDIT_FILES=1)
# X (T) goes from set to set: the Dreamcast look has the GBA's boards last, the others second.
def set_taps(v, taps): return {2: 4, 3: 2, 4: 3}.get(taps, taps) if v=='dc' else taps
for v in looks: add('User puzzles','STAGES',170,'T'*set_taps(v,2),110,[v])
for v in looks:
    add('User intro','STAGES',190 if v=='dc' else 266,'T'*set_taps(v,2),110,[v],KEYS2='E',KEY_TICK2=145,NO_INTRO=0)
for v in looks: add('User planning','STAGES',360,'T'*set_taps(v,2),110,[v],KEYS2='E',KEY_TICK2=145,NO_INTRO=0)
for page,name in enumerate(('Hard puzzles','Special puzzles','Mania puzzles'),1):
    add(name,'STAGES',165,'N'*page,110,CLEAR_GROUPS=(1<<page)-1)
for taps,name in [(1,'Mobile Extra'),(3,'PuzzleP'),(4,'DEPuzzle')]:
    for v in looks: add(name,'STAGES',170,'T'*set_taps(v,taps),110,[v])
    if name in ('PuzzleP','DEPuzzle'):
        for v in looks:
            add(name+' intro','STAGES',190 if v=='dc' else 266,'T'*set_taps(v,taps),110,[v],KEYS2='E',KEY_TICK2=145,NO_INTRO=0)
        for step in (1,2):
            for v in looks:
                move = 'D'*12 if v=='phone' else 'DDRR'
                add(name+' '+str(1+12*step),'STAGES',220,'T'*set_taps(v,taps),110,[v],KEYS2=move*step,KEY_TICK2=145)
        for v in looks: add(name+' planning','STAGES',360,'T'*set_taps(v,taps),110,[v],KEYS2='E',KEY_TICK2=145,NO_INTRO=0)

# DC opens OPTIONS_SUB at draw time, after the headless key sequence.
add('Control method','OPTIONS',150,'UUE'+'D'*16+'L',110,versions=['dc'])
add('Control method','OPTIONS',150,'EE',110,versions=['pad','phone'],OPTIONS_SUB='3,16')
for side, direction in enumerate(('up','right','down','left')):
    add('Sign cat '+direction,'battle 0 1 3,3,3',55,CONGRA=side)

# local/cache/assets has the console's BIOS fonts but older sheets, and
# local/setup_speed/as2 has newer sheets but only the look-alike fonts. A full
# install has both, so the captures read one folder of hard links to them.
ASSETS = Path('local/gallery_assets')
def assets(make=False):
    if make or not ASSETS.exists():
        base, newer = Path('local/cache/assets'), Path('local/setup_speed/as2')
        files = {f.relative_to(base): f for f in base.rglob('*') if f.is_file()}
        for f in newer.rglob('*'):
            r = f.relative_to(newer)
            bios = r.name.startswith(('dc_bios_ansi', 'dc_bios_wide', 'dc_bios_sjis')) and r in files
            if f.is_file() and r.parts[0] != 'puzzle_edit' and r.as_posix() not in ('progress.bin', 'gba/dlc_stages.bin') and not bios:
                files[r] = f
        part = ASSETS.with_name('gallery_assets.part')
        shutil.rmtree(part, ignore_errors=True)
        for r,f in files.items():
            (part/r).parent.mkdir(parents=True, exist_ok=True)
            os.link(f, part/r)
        shutil.rmtree(ASSETS, ignore_errors=True)
        part.rename(ASSETS)
    return str(ASSETS)

def capture(item, force=False):
    (name,v),(mode,ticks,opts)=item
    look,layout,size=looks[v]
    path=OUT/f'{name}.{v}.png'
    if path.exists() and not force and '--refresh' not in sys.argv and name not in sys.argv:
        return
    with tempfile.TemporaryDirectory(dir=OUT) as tmp:
        bmp=Path(tmp)/'shot.bmp'
        env=dict(HEADLESS=1,SHOT=bmp,TICKS=ticks,TEST_SAVE_DIR=tmp,PRESENTATION=look,LAYOUT=layout,SIZE=size,NO_INTRO=1,MODELS=int(v=='dc'))
        env.update(opts)
        if not env['NO_INTRO']:
            del env['NO_INTRO']
        if name in ('Recent players','Known player','Blocked player'):
            # Online::read, isolated test profile. Put the selected person first.
            names = ('Bob','Alice') if name == 'Blocked player' else ('Alice','Bob')
            ids = {'Alice':1,'Bob':2}
            lines = [f'met={ids[n]:016x} {n}' for n in names]
            (Path(tmp)/'online.txt').write_text('\n'.join(lines+['block=0000000000000002 Bob','']),encoding='ascii')
        if name in ('Challenge Final','GBA Final'):
            profile = 'challenge_gba.bin' if name=='GBA Final' else 'challenge.bin'
            (Path(tmp)/profile).write_bytes((0xffffff).to_bytes(4,'little') + bytes(100))
        if name in parade:
            data=Path('local/cache/assets/gba/characters.bin').read_bytes()
            stride=len(data)//6
            for k in (0,1):
                (Path(tmp)/f'gba_char_slot{k}.bin').write_bytes(data[(4+k)*stride:(5+k)*stride])
        if name in ('Character overwrite','Character delete prompt','Character loaded'):
            data=Path('local/cache/assets/gba/characters.bin').read_bytes()
            (Path(tmp)/'gba_char_slot0.bin').write_bytes(data[:len(data)//6])
        if 'EDIT_FILES' in opts and name not in ('Puzzle editor empty','Puzzle editor save'):
            folder = Path(tmp)/'puzzle_edit'
            folder.mkdir()
            shutil.copyfile('local/kbcap/E01_AB.bin',folder/'CCRE01.VMS')
        run=subprocess.run([EXE,assets(),*mode.split()],env={**{k:v for k,v in os.environ.items() if not k.startswith("CCR_")},'SDL_AUDIODRIVER':'dummy',**{'CCR_'+k:str(x) for k,x in env.items()}},capture_output=True,timeout=180)
        if run.returncode or not bmp.exists():
            raise RuntimeError((name,v,run.returncode,run.stdout[-200:],run.stderr[-200:]))
        if opts.get('SHOT_BEFORE_ROSTER') and b'shot before roster' not in run.stdout:
            raise RuntimeError(f'{v} did not reach the guest join request')
        with Image.open(bmp) as im:
            im.convert('RGB').save(path)

# Each group shares one loopback port. Keep its host alive while the guest
# joins, with isolated profiles for every process and no external address.
sessions = [
    ('Host room','Host closed','Discovered game'),
    ('Open seat','Guest leave'),
    ('Locked host','Password entry'),
    ('Match host','Match guest'),
    ('Occupied seat','Seat disconnected'),
    ('Team lobby','_team guest'),
    ('Full lobby','_full guest'),
    ('_team host','Guest room'),
    ('_full host','Full guest'),
    ('_three host','Waiting for host'),
    ('_roster host','Before roster'),
]
for i,group in enumerate(sessions):
    for j,v in enumerate(looks):
        port=29784+16*i+4*j
        if group[0]=='_roster host':
            add(group[0],'DC_NET_LOBBY',180,versions=[v],NET_PORT=port,ONLINE='host,1,0',NET_PAGE=3)
            add(group[1],'DC_NET_LOBBY',120,versions=[v],NET_PORT=port,ONLINE='join,1',NET_PAGE=1,SHOT_BEFORE_ROSTER=1)
            continue
        if group[0].startswith('_') or group[1].startswith('_'):
            # CCR_SHOT closes its peer on capture. Run each perspective
            # separately and leave the supporting peer up for another second.
            team = group[0] in ('Team lobby','_team host')
            people = 2 if group[0] in ('Full lobby','_full host') else 1
            host = f'host,{people},0' + (',team' if team else '')
            add(group[0],'DC_NET_LOBBY',300 if group[0].startswith('_') else 175,
                versions=[v],NET_PORT=port,ONLINE=host,NET_NAME='Alexandria',NET_PAGE=1 if team else 3)
            add(group[1],'DC_NET_LOBBY',270 if group[1].startswith('_') else 160,
                versions=[v],NET_PORT=port,ONLINE='join,2',NET_NAME='Christopher',NET_PAGE=1)
            continue
        # CCR_SHOT exits the process after its final frame. Capture the
        # occupied host first for disconnect cases and the guest first otherwise.
        closing=group[1] in ('Host closed','Seat disconnected')
        host='host,1,2' if group[0]=='Match host' else 'host,1,0'
        # Enter via Servers to inherit the host's team and stage settings.
        page=4 if group[0].endswith('seat') else 1 if group[0]=='Match host' else 3
        add(group[0],'DC_NET_LOBBY',155 if closing else 300,versions=[v],NET_PORT=port,
            ONLINE=host,NET_NAME='Alexandria',NET_PAGE=page,
            NET_PASSWORD='test' if group[0]=='Locked host' else '')
        add(group[1],'DC_NET_LOBBY',210 if closing else 160,versions=[v],NET_PORT=port,
            ONLINE='join,2',NET_NAME='Christopher',NET_PAGE=6 if group[1]=='Guest leave' else 1)
        if len(group)>2:
            add(group[2],'DC_NET_LOBBY',105,versions=[v],NET_PAGE=1,NET_PORT=port)
# Both host-first sessions produce the same closed-game dialog.
live_names=[name for group in sessions for name in group if not name.startswith('_')
            and name not in ('Seat disconnected','Full guest','Full lobby','Waiting for host','Before roster')]
session_names={name for group in sessions for name in group}

def capture_session(group,v):
    if '--refresh' not in sys.argv and all((OUT/f'{n}.{v}.png').exists() and n not in sys.argv for n in group):
        return
    with concurrent.futures.ThreadPoolExecutor(len(group)) as pool:
        jobs=[]
        for i,n in enumerate(group):
            if i==1:
                time.sleep(.55)
            jobs.append(pool.submit(capture,((n,v),cases[n,v]),True))
        for job in jobs:
            job.result()

if 'wide' in sys.argv:
    OUT = Path('private/wide')
    OUT.mkdir(exist_ok=True)
    for v,size in zip(looks,('1920x1080','1920x1200','2340x1080')):
        looks[v]=(*looks[v][:2],size)
    sample = ['Title','Main menu','Puzzle select','Puzzle planning','Puzzle pause','Challenge select',
              'Challenge play','Players','Battle play','Split battle','Puzzle editor','Four player editor',
              'Character editor','Stage types','Settings','Help','Help - Basics 1','Download Corner 2',
              'Character files','Online','Tutorial','Options','Battle settings','Puzzle clear','Challenge start']
    cases={k:c for k,c in cases.items() if k[0] in sample}

if __name__=='__main__' and 'capture' in sys.argv:
    assets(True)
    with concurrent.futures.ThreadPoolExecutor(min(12, max(2, (os.cpu_count() or 2)//2))) as pool:
        list(pool.map(capture,(item for item in cases.items() if item[0][0] not in session_names)))
    if 'wide' not in sys.argv:
        for group in sessions:
            with concurrent.futures.ThreadPoolExecutor(3) as pool:
                list(pool.map(lambda v:capture_session(group,v),looks))

# Originals are intentionally local. The JSON lists paths only.
GALLERY = Path('private/screens')
if 'wide' in sys.argv:
    GALLERY /= 'wide'
labels = {'fly':'Dreamcast / Flycast', 'gba':'GBA / ROM', 'guest':'GBA / downloaded client', 'ipad':'iPad / draw replay',
          'iphone':'iPhone / draw replay', 'ph480':'iPhone 480 / draw replay', 'dc':'Port / Dreamcast',
          'pad':'Port / Tablet', 'phone':'Port / Phone'}
linked = ['Linked download', 'Linked players', 'Linked CPU choice',
          'Linked stage', 'Linked round', 'Linked team play',
          'Linked pause', 'Linked team countdown', 'Linked team winner',
          'Linked team next round', 'Linked quick start',
          'Linked four player', 'Linked countdown', 'Linked winner', 'Linked next round']
sections = {
    'Start': 'Dreamcast BIOS|First language choice|Startup|Binary Hammer|Studio|Title|Memory card|Memory card setup|Main menu|Demo|Tutorial|Tutorial pause',
    'Puzzle': 'Puzzle select|Puzzle loading|Puzzle intro|Puzzle planning|Puzzle placed|Puzzle running|Puzzle pause|Puzzle failure|Puzzle clear',
    'Challenge': 'Challenge select|Challenge loading|Challenge start|Challenge play|Challenge pause|Challenge timeout|Challenge clear|GBA 100 mice|GBA cat soccer',
    'Battle': 'Start method|Players|Battle settings|Battle stages|Battle start|Battle go|Battle play|Roulette|Battle pause|Battle final seconds|Battle countdown|Battle ranking|Battle parade|Battle sign|Team players|Team stages|Team start|Team battle|Team pause|Team ranking|Team sign|Split start|Split battle|Split team start|Split team',
    'Puzzle editor': 'Puzzle editor|Editor tools',
    'Stage editor': 'Stage types|Challenge types|Four player editor|Team editor|Stage overwrite|Stage save populated',
    'Character editor': 'Character editor|Character overwrite|Character delete prompt|Paste character|New character',
    'Options': 'Options|General|Battle rules|Control method|Records|Language|Keyboard|Phrase|Phrase prompt|Sounds|Costumes|Settings',
    'Help': 'Help',
    'GBA Help': 'GBA connection|GBA connected|GBA home',
    'Data exchange': 'Exchange data|Exchange contents|Waiting link|Link search',
    'Online': 'Game Center',
    'Endings': 'Staff roll|Staff roll alternate|Staff thanks|Credits|GBA credits|GBA unlock|GBA completion|Upsell',
    'Local sessions': '|'.join(live_names),
    'GBA link': 'Program transfer|Program transfer error|Stage to send|Character to send|Sending|Receiving|Sent|Stage destination|Stage received|Character destination|Character received|Send failure|Receive failure',
    'GBA linked battle': '|'.join(linked),
    'Editor trials': 'Editor pit|Editor failed|Editor solved',
    'Mobile sessions': 'Host choices|Join choices|Server search|Waiting for host|Full lobby',
    'Dreamcast network': 'Network confirmation|Homepage memory card|Disc homepage',
    'Editor outcomes and walls': 'Editor launch|Editor wraparound',
    'Stage collections': 'Custom battle|Custom team|Custom challenge|Custom puzzle|Download puzzles|User regions|User blocks|User puzzles|User intro|User planning|Hard puzzles|Mobile Extra|PuzzleP|DEPuzzle|Special puzzles|Mania puzzles',
    'Full room': 'Full guest',
    'GBA bonuses': 'Sign cat up|Sign cat right|Sign cat down|Sign cat left',
    'Dreamcast packs': 'Pack prompt|Pack extraction|VMU read|PuzzleP intro|PuzzleP planning|DEPuzzle intro|DEPuzzle planning|PuzzleP 13|PuzzleP 25|DEPuzzle 13|DEPuzzle 25',
    'Challenge teams': 'Challenge E1|Challenge E2|Challenge E3|Challenge E4|Challenge Final|GBA E1|GBA E2|GBA E3|GBA E4|GBA Final',
    'Connection flow': 'Waiting for guests|Connecting|Before roster|After timeout',
    'Pause selection': 'Puzzle quit selected|Challenge quit selected',
    'Challenge objectives': '|'.join(f'{p} {label} pause' for label in objectives.values()
                                     for p in ('Challenge','GBA')),
}
for phase in ('intro', 'play'):
    sections['Challenge ' + phase + ' boards'] = sections['Challenge objectives'].replace(' pause', ' ' + phase)

sections['Player management'] = 'Recent players|Known player|Blocked player'

sections['Help downloads and parade'] = '|'.join(help_route + parade)

sections['Challenge stage files and trials'] = '|'.join(stage_route)
sections['Stage requirements'] = '|'.join(stage_errors)
sections['Stage placement limits'] = '|'.join(stage_limits)
sections['Hatch directions'] = '|'.join(hatch_states)
sections['Editor keyboards'] = '|'.join(keyboards)
sections['Stage file scrolling'] = '|'.join(slot_pages)
sections['Stage confirmation dialogs'] = '|'.join(file_prompts)

def grouping(names):
    groups = {g:s.split('|') for g,s in sections.items()}
    known = {n for group in groups.values() for n in group}
    for n in names:
        if n in known:
            continue
        for prefix,g in [('Puzzle editor','Puzzle editor'),('Stage','Stage editor'),('Challenge editor','Stage editor'),
                         ('No stage','Stage editor'),('Character','Character editor'),('Editor downloads','Character editor'),
                         ('Settings','Options'),('Help','Help'),('GBA help','GBA Help'),
                         ('Download','GBA Help'),('Online','Online'),('Unlock','Endings')]:
            if n.startswith(prefix):
                groups[g].append(n)
                break
        else:
            raise ValueError(n)
    return groups

def note(name):
    if name in file_prompts:
        return 'Choose No. The saved comment A and the board should still appear in the first slot.'
    if name in slot_pages:
        return 'Save scrolls after six entries and stops at 25. Read lists just the occupied file, still numbered 25.'
    if name in keyboards:
        return 'English keyboard. Switch pages, enter ! and switch back. Compare the empty character list with Read after Save.'
    if name in hatch_states:
        return 'The four middle hatches face up, down, left and right. Only the editing board shows their arrows.'
    if name in stage_route:
        return 'Create a Stage, first Challenge type. One mouse faces a goal three cells away. The trial returns without input.'
    if name in stage_limits:
        return 'Create a Stage. Fill the allowed slots, then try one more placement on an empty cell.'
    if name in stage_errors:
        return 'Save with a hatch but no rockets, or start a Challenge trial without a mouse.'
    if name in parade:
        return 'Custom pair 1 with Fire selected. Hold B, Select and Start on Connected. The four poses advance every eight ticks.'
    if name in help_route:
        return 'Help route through Download Corner 2. Save Snow, then Fire and revisit the list. Port selects the matching slot type.'
    if any(name in sections[key].split('|') for key in (
            'Challenge objectives', 'Challenge intro boards', 'Challenge play boards')):
        if name.startswith('GBA'):
            return 'ROM and GBA boards in the port. Temporary clear mask for Final. Timers and positions differ.'
        return 'Flycast and iOS screen replays. Direct iOS stage entry and temporary Flycast clears for Final.'
    if name in ('Challenge Final','GBA Final'):
        return 'First 24 clears set in memory or a temporary profile. Zero elapsed time.'
    if name.startswith('GBA E') and name[-1].isdigit():
        return 'GBA Challenge boards selected in all three port layouts.'
    if name=='Control method':
        return 'GBA separates Puzzle controls from other modes. The port shares one controller setting.'
    if name.startswith('Sign cat '):
        return 'GBA Select bonus at full reach. Scripted ROM result entry and forced port direction.'
    if name=='Custom puzzle':
        return 'Empty Original page on DC. Mobile requires a saved puzzle. Both mobile profiles contain the same AB file.'
    if name in ('Pack prompt','Pack extraction','VMU read'):
        return 'Flycast with a private VMU. The port installs both packs at setup and skips card access.'
    if name.startswith(('PuzzleP','DEPuzzle')):
        return 'Dreamcast Download on separate VMUs. The port keeps both packs installed and uses the VMU titles.'
    if name=='Download puzzles':
        return 'Empty Dreamcast Download page. The port lists installed packs separately.'
    if name in ('User regions','User blocks'):
        return 'GBA User selection. The port combines these two menus into a single group number.'
    if name in ('User puzzles','User intro','User planning'):
        return 'GBA User 1A01 maps to GBA 2500, group 1, stage 01.'
    if name in ('Hard puzzles','Special puzzles','Mania puzzles'):
        return 'iOS replay unlocks the page selector. The port marks earlier groups clear on a temporary profile.'
    if name=='Mobile Extra':
        return 'iPhone Extra 1 opens Go around. The earlier iPad build has four standard groups.'
    if name=='Editor downloads':
        return 'GBA Help reference reused here. The port adds a shortcut from Character Edit and character previews.'
    if name=='Network confirmation':
        return 'Dreamcast after player count selection. No dial attempt. The port uses its own room browser.'
    if name in ('Homepage memory card','Disc homepage'):
        return 'Dream Passport on the original disc. Offline only. Homepage is intentionally absent from the port.'
    if name in linked:
        if name=='Linked CPU choice':
            return 'Seat two switches to Computer. GBA uses simulated cable, iOS and port use local menus.'
        if name in ('Linked players','Linked stage'):
            return 'GBA host and client via simulated cable. Port uses local team setup with GBA boards.'
        if (name,'dc') in cases:
            return 'GBA host and client via simulated cable. Port uses two local players and GBA rules. Scores and events vary.'
        return 'Two GBA emulators. Simulated boot and cable. Host on the left, downloaded client on the right.'
    if name in sections['GBA link'].split('|'):
        if name.startswith('Program'):
            return 'ROM multiboot with simulated discovery, followed by a cable error. No guest on this run.'
        if name=='Send failure':
            return 'ROM sender with the emulator cable disconnected.'
        if name=='Receive failure':
            return 'ROM receiver with packets interrupted mid-transfer.'
        return 'Two ROM loops with a simulated packet transport. Stage and character data checked after saving.'
    if name=='Host closed':
        return 'After disconnect, iOS resets player selection. The port shows a notice in the server browser.'
    if name in ('Host room','Team lobby','Guest room','Full lobby','Full guest','Waiting for host'):
        return 'iOS with simulated peers above, local port sessions below. Names, teams and occupancy can differ.'
    if name=='Server search':
        return 'iOS searches with a Cancel button. The port keeps address entry available while looking for games.'
    if name=='Waiting for guests':
        return 'One host and no guests. iOS uses simulated service availability. The port hosts on loopback.'
    if name=='Connecting':
        return 'Port connecting to a loopback address with no host, before timeout.'
    if name=='Before roster':
        return 'iOS after the connection callback. Loopback guest accepted by the server with a pending room join. Both await player data.'
    if name=='After timeout':
        return 'iOS requests Player Select despite the Main Menu message. Port returns to Servers with the last address.'
    if name.endswith(' quit selected'):
        return 'Quit highlighted before confirmation. Compare focus with the default pause screen. Gameplay timing differs.'
    if name in sections['Mobile sessions'].split('|'):
        return 'Offline iOS replay with simulated service availability and player callbacks.'
    if name in ('Match host', 'Match guest'):
        return 'iOS network battle with simulated startup and no peer input. Port uses loopback. Three humans and one CPU.'
    if name in live_names:
        return 'Port only. Local loopback with isolated profiles. Timing and ping vary.'
    if name=='Online connection error':
        return 'iOS battle entry with receive stubbed offline. Port join with no loopback host after eight seconds.'
    if name in ('Recent players','Known player','Blocked player'):
        return 'Port only. Isolated history with Alice and Bob. Bob is blocked. Reporting requires a server that accepts reports.'
    if name.startswith('Online'):
        return 'Port lobby in offline test mode. Room and player lists can be empty.'
    if name=='Battle countdown':
        return 'Flycast and iOS timers shortened. All clocks show three seconds. Scores and animation timing vary.'
    if name in ('Battle final seconds','Battle ranking','Team ranking'):
        return 'Mobile replay uses the original timer set to six seconds.'
    if name=='Editor tools':
        return 'Unreachable iOS editor. Only the 480 x 320 branch draws the board.'
    if name=='Editor wraparound':
        return 'Opening the bottom and right edges also opens the matching top and left edges.'
    if name=='Editor launch':
        return 'Rocket launch after the mouse reaches home. Animation times may differ.'
    if name in sections['Editor trials'].split('|') or name=='Puzzle editor trial':
        return 'Same board in Flycast and port. Hidden iPhone editor uses another board and a Continue prompt after play.'
    if name=='Puzzle editor no mice' or (
            name.startswith('Puzzle editor - ') and name != 'Puzzle editor - Play'):
        return 'iPhone 480 runs an editor absent from the retail menus. Stages and selected tools may differ.'
    if name=='Sounds':
        return 'Retina uses the original texture packing routine. Compare the two phone scales.'
    if name.startswith('GBA ') and name in ('GBA completion','GBA unlock'):
        return 'ROM renderer has limited sprite blending.'
    if name=='Puzzle editor warning':
        return 'Port only. The puzzle file could not be written to disk.'
    if name == 'Battle sign':
        return 'Two wins each. DC port seed 4 matches Player 4. Isolated iOS banners and direct GBA result entry.'
    if name == 'Team sign':
        return 'Flycast and port start with two wins per side. Mobile originals show isolated banner draws.'
    if name=='Link search':
        return 'GBA link discovery animation. No linked second console.'
    if name=='Tutorial pause':
        return 'iPad replay uses the original pause controller directly.'
    if name=='Challenge clear':
        return 'Scripted results. ROM C1 uses catch flags, iOS uses its rocket transition, port uses the clear hook.'
    if name=='Puzzle clear':
        return 'Port result triggered with the headless clear hook.'
    return ''

def font(px,bold=False):
    for family in (('arialbd.ttf','DejaVuSans-Bold.ttf') if bold else ('arial.ttf','DejaVuSans.ttf')):
        try:
            return ImageFont.truetype(family,px)
        except OSError:
            pass
    return ImageFont.load_default(size=px)

def check_pack_intro(frame):
    # Flycast frames 3940, plate interior x=265..440. The DC port uses
    # the pack name in place of Download. No second plate below Cancel.
    ink = [x for x in range(265,440) for y in range(79,102)
           if max(frame.getpixel((x,y))) < 80]
    if not ink or abs((min(ink)+max(ink))/2 - 352) > 2:
        raise ValueError('Dreamcast pack name is missing or off center')
    if sum(frame.crop((8,241,104,271)).convert('L').histogram()[230:]) > 1000:
        raise ValueError('Duplicate Dreamcast group plate below Cancel')


def check_d1_goals(frame, version):
    # FI_GetFieldCollision in both iOS builds gives owner 0 for all four
    # cells (10,7)..(11,8). Look for the blue upper lid inside each cell.
    step, top = (64, 513) if version in ('pad', 'ipad') else (70, 532)
    for x in (856, 856 + step):
        for y in (top, top + step):
            lid = frame.crop((x-14, y-16, x+14, y-2))
            if not any(b > r + 60 and b > g + 30 for r,g,b in lid.getdata()):
                raise ValueError(f'D1 missing goal at {x},{y} on {version}')


def check_pause(frame, name, version):
    # Sample the button backgrounds outside the labels. A valid pause
    # capture has one orange selection and one purple alternative.
    challenge = name.startswith('Challenge') or name in sections['Challenge objectives'].split('|')
    left, right, y = {
        'dc': (143, 470, 250 if challenge else 220),
        'pad': (160, 820, 360),
        'phone': (120, 815, 365 if challenge else 320),
    }[version]
    if name.endswith('quit selected'):
        left, right = right, left
    r, g, b = frame.getpixel((left, y))
    if not (r > 200 and g > 100 and b < 70):
        raise ValueError(f'{name} missing selected button on {version}')
    r, g, b = frame.getpixel((right, y))
    if not (b > max(r, g) + 40):
        raise ValueError(f'{name} missing inactive button on {version}')
    if challenge and version == 'dc':
        ink = frame.crop((204, 110, 445, 140)).convert('L').histogram()
        if sum(ink[:85]) < 350:
            raise ValueError(f'Dreamcast pause objective missing for {name}')
        # Older caches can lack dc_challenge_score. Sample the panel above
        # the Player 1 overlay at y=400 (0x8c0bd010 / 0x8c0bd060).
        if name.endswith(('D1 pause', 'E1 pause', 'Final pause')):
            if not frame.crop((380, 380, 475, 400)).getbbox():
                raise ValueError(f'{name} missing score panel. Rerun setup.')


def check_downloads(frame, name, version):
    # GbaCharEditMode::rowRect and the four preview boxes in each row.
    x,y,w,h = {'dc':(320,54,168,46),'pad':(540,178,224,58),'phone':(508,82,224,58)}[version]
    for row in range(2):
        for col in range(4):
            box = frame.crop((x+col*w//4,y+row*h,x+(col+1)*w//4,y+(row+1)*h))
            colors = box.getcolors(box.width*box.height)
            white = any(min(rgb)>230 for _,rgb in colors)
            orange = any(r>235 and b<90 for _,(r,g,b) in colors)
            # Snow has white and orange pixels. Fire has orange only.
            filled = row < help_route.index(name)
            if (white,orange) != (filled and row==0,filled):
                raise ValueError(f'{name} incorrect character in {version} row {row} pose {col}')


def check_parade(frame, source, name, version):
    # Compare at logical GBA pixel centers, excluding the surrounding page.
    scale = frame.width/240
    top = (frame.height-160*scale)/2
    with Image.open(source) as ref:
        ref = ref.convert('RGB')
        for x,y,w,h in ((34,118,16,16),(68,110,24,23),(108,102,32,32),(152,110,24,23),(186,118,16,16)):
            error = 0
            for i in range(x,x+w):
                for j in range(y,y+h):
                    p = frame.getpixel((int((i+.5)*scale),int(top+(j+.5)*scale)))
                    error += sum(abs(a-b) for a,b in zip(p,ref.getpixel((i,j))))
            if error > 3*w*h:
                raise ValueError(f'{name} {version} sprite at {x},{y} mean RGB error {error/(3*w*h):.3f}')


def check_hatches(im, v, editing):
    # GbaStageEditMode::field and boardZoom. Probe across each arrow
    # perpendicular to its expected heading, away from the cursor brackets.
    left,top,cell = {'dc':(120.5,25.2,498.8/12), 'pad':(236,102,64),
                     'phone':(260/1.2,46/1.2,70/1.2)}[v]
    for i,(dx,dy) in enumerate(((0,-1),(0,1),(-1,0),(1,0))):
        x,y = left+(4.5+i)*cell, top+4.5*cell
        radius = round(cell/4)
        def width(offset):
            return sum(min(im.getpixel((round(x+dx*offset-dy*b),round(y+dy*offset+dx*b)))) > 240
                       for b in range(-radius,radius+1))
        head,shaft = width(2),width(-2)
        if (editing and not head > shaft > 0) or (not editing and (head or shaft)):
            raise ValueError(f'{v} hatch {i} has unexpected direction marker ({head}, {shaft})')

def sheet(job):
    number,group,name,sources=job
    key=f'{number:03}'
    originals=[v for v in sources if v not in looks]
    ports=[v for v in sources if v in looks]
    rows=[row for row in (originals,ports) if row]
    width=1920
    height=108+len(rows)*454
    canvas=Image.new('RGB',(width,height),'#101923')
    d=ImageDraw.Draw(canvas)
    d.text((32,16),key+'    '+group.upper(),font=font(19,True),fill='#79dfc9')
    d.text((30,43),name,font=font(38,True),fill='white')
    d.text((width-32,66),note(name),font=font(20),fill='#f9cd88',anchor='rm')
    for r,row in enumerate(rows):
        w=min(668,(width-48)//len(row))
        for j,v in enumerate(row):
            x=(width-w*len(row))//2+j*w
            y=102+454*r
            d.rounded_rectangle((x+7,y,x+w-7,y+435),10,'#1b2939')
            with Image.open(sources[v]) as src:
                im=src.convert('RGB')
            if v in looks and name in help_route:
                check_downloads(im, name, v)
            if v in looks and name in parade:
                check_parade(im, sources['gba'], name, v)
            if v in looks and name in ('Hatch directions','Hatch trial'):
                check_hatches(im, v, name == 'Hatch directions')
            if v in looks and name in file_prompts:
                # The saved comment must be just as legible before and after No.
                box = {'dc':(352,168,624,212), 'pad':(552,224,936,284), 'phone':(520,126,904,186)}[v]
                with Image.open(OUT/f'Challenge load preview.{v}.png') as saved:
                    saved = saved.convert('RGB')
                    if im.crop(box).tobytes() != saved.crop(box).tobytes():
                        raise ValueError(f'{name}: {v} saved comment changed or covered')
                    if name.endswith('cancelled'):
                        # Compare the restored board below the animated first tile.
                        board = {'dc':(364,246,616,414), 'pad':(552,304,936,604), 'phone':(520,206,904,506)}[v]
                        if im.crop(board).tobytes() != saved.crop(board).tobytes():
                            raise ValueError(f'{name}: {v} No did not restore the saved board')
            if v == 'phone' and name in ('Challenge load preview', 'Stage trial return'):
                # Below the occupied first row only the floor should be visible.
                preview = name == 'Challenge load preview'
                box = (540,256,880,480) if preview else (220,100,912,558)
                background = (0,0,0) if preview else (248,248,152)
                if any(rgb == background for _,rgb in im.crop(box).getcolors(1 << 20)):
                    raise ValueError(f'{name}: background visible between phone tiles')
            if v == 'pad' and name in ('GBA Final intro', 'Challenge Final intro'):
                # Both round lengths start with all nine rockets lit (HD clock2D).
                for k in range(9):
                    red, green, _ = im.getpixel((80, 295 + 44*k))
                    if max(red, green) < 180:
                        raise ValueError(f'{name} starts with dim timer rocket {k}')
            if name == 'Challenge D1 play' and v in ('ipad','iphone','pad','phone'):
                check_d1_goals(im, v)
            if v=='dc' and name in ('PuzzleP intro','DEPuzzle intro','User intro') and im.size==(640,480):
                check_pack_intro(im)
            if v in looks and 'wide' not in sys.argv and (
                    name in sections['Challenge objectives'].split('|') or name in (
                    'Puzzle pause', 'Tutorial pause', 'Challenge pause',
                    'Puzzle quit selected', 'Challenge quit selected')):
                check_pause(im, name, v)
            if v in ('pad','phone') and 'wide' not in sys.argv and name in ('Puzzle select','Challenge select'):
                # First rocket in Where to go? and the A1 goal, distinct from the black pit.
                goal = ((600,386),(603,307)) if name=='Puzzle select' else ((636,442),(660,391))
                red,green,blue=im.getpixel(goal[v=='phone'])
                if blue < 90 or blue < max(red,green)+40:
                    raise ValueError(f'{name} missing blue preview lid on {v}')
            im.save(GALLERY/'frames'/f'{key}-{v}.png',compress_level=2)
            d.text((x+22,y+12),labels[v],font=font(21,True),fill='#90ccff' if v in looks else '#79dfc9')
            d.text((x+w-22,y+25),f'{im.width} x {im.height}',font=font(17),fill='#bfcede',anchor='rm')
            scale=min((w-44)/im.width,376/im.height)
            im=im.resize((round(im.width*scale),round(im.height*scale)),
                         Image.Resampling.NEAREST if v in ('gba','guest') else Image.Resampling.LANCZOS)
            canvas.paste(im,(x+(w-im.width)//2,y+47+(376-im.height)//2))
    canvas.save(GALLERY/'sheets'/f'{key}.png',compress_level=2)
    canvas.thumbnail((1200,720))
    canvas.save(GALLERY/'preview'/f'{key}.jpg',quality=91,subsampling=0)
    return dict(id=key,group=group,name=name,note=note(name),sources=sources,
                capture={v:cases[name,v] for v in ports})

def build():
    refs=json.loads(Path('tools/screen_references.json').read_text())
    if 'wide' in sys.argv:
        refs={v:{k:p for k,p in entries.items() if k in sample} for v,entries in refs.items()}
    for sub in ('sheets','frames','preview'):
        (GALLERY/sub).mkdir(parents=True,exist_ok=True)
    for name,v in cases:
        if name=='Seat disconnected' or name.startswith('_'):
            continue
        refs.setdefault(v,{})[name]=str((OUT/f'{name}.{v}.png').as_posix())
    all_names=dict.fromkeys(n for data in refs.values() for n in data)
    jobs=[]
    for group,names in grouping(all_names).items():
        for n in names:
            sources={v:refs[v][n] for v in labels if n in refs[v]}
            if sources:
                jobs.append((len(jobs)+1,group,n,sources))
    assert len(jobs)==len(all_names)
    for *_,sources in jobs:
        for p in sources.values():
            if not Path(p).is_file():
                raise FileNotFoundError(p)
    with concurrent.futures.ThreadPoolExecutor(4) as pool:
        data=list(pool.map(sheet,jobs))
    (GALLERY/'sources.json').write_text(json.dumps(data,indent=2),encoding='utf8')
    index(data)
    print(GALLERY/'index.html',len(data),'sheets',sum(len(d['sources']) for d in data),'frames')

def review(data):
    ids={item['name']:item['id'] for item in data}
    wide=GALLERY/'wide/sources.json'
    extra={item['name']:item['id'] for item in json.loads(wide.read_text(encoding='utf8'))} if wide.exists() else {}
    page=['<!doctype html><html lang="en"><meta charset="utf-8">',
          '<meta name="viewport" content="width=device-width,initial-scale=1">',
          '<title>Layout review</title><style>body{margin:auto;padding:2em 5%;max-width:82ch;background:#101923;color:#ecf2fa;font:17px/1.6 system-ui}h2{color:#79dfc9;margin-top:2em}a{color:#90ccff}p{margin-bottom:1.3em}strong{color:white}</style>',
          '<a href="index.html">All screens</a>']
    for line in Path('docs/layout_review.md').read_text(encoding='utf8').splitlines():
        if not line:
            continue
        tag='h1' if line.startswith('# ') else 'h2' if line.startswith('## ') else 'p'
        msg=escape(line.lstrip('# -'))
        if msg.startswith('**'):
            _,name,rest=msg.split('**',2)
            links=f'<a href="sheets/{ids[name]}.png">Source comparison</a>'
            if name in extra:
                links+=f' / <a href="wide/sheets/{extra[name]}.png">Wide</a>'
            msg=f'<strong>{name}</strong>{rest}<br>{links}'
        page.append(f'<{tag}>{msg}</{tag}>')
    page.append('</html>')
    (GALLERY/'review.html').write_text('\n'.join(page),encoding='utf8')


def related_sheets(data):
    """Connect different steps in the same workflow without counting them as pairs."""
    ids={row['name']:row['id'] for row in data}
    result={}

    def group(names, reason, *targets):
        links=' · '.join(f'<a href="sheets/{ids[t]}.png">{ids[t]} {escape(t)}</a>'
                         for t in targets if t in ids)
        for name in names.split('|'):
            if name in result:
                raise ValueError(f'Duplicate comparison note for {name}')
            result[name]=f'<p>{escape(reason)} Related sheets · {links}</p>'

    group('Dreamcast BIOS', 'Console startup precedes the game.', 'Startup', 'Title')
    group('First language choice', 'Compare the language menu separately from first boot.', 'Language')
    group('Memory card setup', 'The shared comparison covers the card prompt only.', 'Memory card')
    group('Start method', 'Follow the player setup path for local and linked games.', 'Players', 'Linked players')
    group('Editor tools', 'Direct entry to an iOS editor outside the retail menus.', 'Puzzle editor', 'Editor pit')
    group('Puzzle editor check|Puzzle editor warning',
          'The Dreamcast data check and a port disk write failure are different events.',
          'Puzzle editor saving', 'Puzzle editor load')
    group('Settings|Settings row 9|Settings row 17|Settings row 24',
          'The port combines settings from several menus and adds layout choices.',
          'Options', 'General', 'Control method', 'Battle rules')
    group('Exchange data|Exchange contents|Waiting link|Stage to send|Character to send|Sending|Receiving|Sent|'
          'Stage destination|Stage received|Character destination|Character received|Send failure|Receive failure',
          'GBA cable exchange. The editor slots show where data is stored. File handling is a separate workflow.',
          'Stage save populated', 'Character save')
    group('Link search|Program transfer|Program transfer error|Linked download|Linked quick start',
          'GBA connection and boot steps. The port comparisons start with local players. Physical link timing remains open.',
          'Linked players', 'Linked stage', 'Linked round')
    group('Game Center|Upsell', 'Original mobile service or store prompt.', 'Main menu', 'Options')
    group('Host choices|Join choices|Network confirmation',
          'Connection methods differ. Compare the entry point and the port server list.',
          'Online', 'Online Servers', 'Server search')
    group('Homepage memory card|Disc homepage', 'The port omits the Dream Passport browser.', 'Main menu')
    group('Download puzzles|Pack prompt|Pack extraction|VMU read',
          'The port installs the packs during setup. Compare the stages after loading.',
          'Puzzle select', 'PuzzleP intro', 'DEPuzzle intro')
    group('User regions|User blocks', 'The port combines region and block in one group number.', 'User puzzles')
    group('Online Servers|Online Rooms|Discovered game|Locked host|Password entry',
          'Port server and room browser. The iOS chooser and search show different steps.',
          'Join choices', 'Server search', 'Guest room')
    group('Online Room|Online Seat|Online Rules|Open seat|Occupied seat',
          'Port room controls. Compare the player cards with a populated roster.',
          'Host room', 'Guest room', 'Full lobby')
    group('Online Leave|Guest leave', 'Leaving a room and losing the host have different triggers.',
          'Guest room', 'Host closed')
    group('Online History|Online Player|Online Report|Online Warning',
          'Port player management. Original live service screens remain untested.', 'Online', 'Full lobby')
    group('Recent players|Known player|Blocked player',
          'Player management with a populated local profile.', 'Online History', 'Online Player', 'Online Warning')
    group('Connecting',
          'Direct server address with no reply. iOS searches for peers instead.',
          'Server search', 'Before roster', 'Guest room', 'Online connection error', 'After timeout')
    return result


def audit_one_sided(data, related):
    """Require an explanation for every unpaired sheet in the main inventory."""
    groups = [
        ('Platform or excluded screen',
         'Console firmware, the unreachable iOS editor, platform services and the removed Dream Passport route.',
         'Dreamcast BIOS|Editor tools|Game Center|Upsell|Homepage memory card|Disc homepage'),
        ('Different startup or file handling',
         'Options follows the system language. The A1 slot maps to local storage. The editor reads files without a VMU scan. Setup extracts the packs. User stages share one group selector.',
         'First language choice|Memory card setup|Puzzle editor check|Download puzzles|User regions|User blocks|Pack prompt|Pack extraction|VMU read'),
        ('GBA cable workflows',
         'Local setup and Next Board replace cable startup. The port stores stages and characters as files. Cable transfer screens belong to the ROM.',
         'Start method|Exchange data|Exchange contents|Waiting link|Link search|Program transfer|Program transfer error|Stage to send|Character to send|Sending|Receiving|Sent|Stage destination|Stage received|Character destination|Character received|Send failure|Receive failure|Linked download|Linked quick start'),
        ('Port settings and storage',
         'The unified settings list and local disk error have no direct original screen.',
         'Settings|Settings row 9|Settings row 17|Settings row 24|Puzzle editor warning'),
        ('Different network menus',
         'The rollback server, password and seat controls replace original transport choices. See the roster and match comparisons for shared states.',
         'Host choices|Join choices|Network confirmation|Online Servers|Online Rooms|Online Room|Online Seat|Online Rules|Online Leave|Discovered game|Open seat|Guest leave|Locked host|Password entry|Occupied seat'),
        ('Port player management',
         'Local history, blocking and server reports were added for this port. Original live services remain unverified.',
         'Online History|Online Player|Online Report|Online Warning|Recent players|Known player|Blocked player'),
        ('Direct connection',
         'Port address entry has no exact counterpart in the iOS peer search. See Before roster for the accepted connection.',
         'Connecting'),
    ]
    singles = {r['name']:r for r in data if not (looks.keys() & r['sources'].keys() and r['sources'].keys() - looks.keys())}
    if singles.keys() != related.keys():
        raise ValueError(f'Check related sheets for {singles.keys() ^ related.keys()}')
    html = [f'<details><summary>Why {len(singles)} sheets have only one side</summary>']
    for title, reason, names in groups:
        rows = [singles.pop(n) for n in names.split('|')]
        html.append(f'<h3>{title} ({len(rows)})</h3><p>{escape(reason)}</p><p>')
        html.append(' &middot; '.join(f'<a href="sheets/{r["id"]}.png">{r["id"]} {escape(r["name"])}</a>' for r in rows))
        html.append('</p>')
    if singles:
        raise ValueError(f'Unclassified screens: {sorted(singles)}')
    return ''.join(html) + '</details>'


def index(data):
    counts={v:sum(v in row['sources'] for row in data) for v in labels}
    matched=sum(any(v in looks for v in d['sources']) and any(v not in looks for v in d['sources']) for d in data)
    port_sheets=sum(bool(row['capture']) for row in data)
    pairs = {
        'all7': ('All seven versions', {'fly','gba','ipad','iphone','dc','pad','phone'}),
        'dreamcast': ('Flycast and Dreamcast look', {'fly','dc'}),
        'tablet': ('iPad and tablet look', {'ipad','pad'}),
        'mobile': ('iPhone and phone look', {'iphone','phone'}),
        'handheld': ('GBA and three port looks', {'gba','dc','pad','phone'}),
    }
    comparisons = {key:[row['id'] for row in data if required.issubset(row['sources'])]
                   for key,(_,required) in pairs.items()}
    pair_options = ''.join(f'<option value="{key}">{label} ({len(comparisons[key])})</option>'
                           for key,(label,_) in pairs.items() if comparisons[key])
    matrix=['<details><summary>Coverage by screen and version</summary><div style="overflow:auto"><table><thead><tr><th>Screen</th>']
    matrix.extend(f'<th>{label}</th>' for label in labels.values())
    matrix.append('</tr></thead><tbody>')
    cards=[]
    related=related_sheets(data) if 'wide' not in sys.argv else {}
    for row in data:
        k,g,n,src=(row[t] for t in ('id','group','name','sources'))
        matrix.append(f'<tr><td><a href="sheets/{k}.png">{k} {n}</a></td>')
        for v in labels:
            matrix.append(f'<td><a href="frames/{k}-{v}.png" aria-label="{labels[v]} {n}">View</a></td>' if v in src else '<td>—</td>')
        matrix.append('</tr>')
        state='paired' if row['capture'] and len(src)>len(row['capture']) else 'port' if row['capture'] else 'reference'
        links=''.join(f'<a href="frames/{k}-{v}.png" title="{p}">{labels[v]}</a>' for v,p in src.items())
        matches=' '.join(key for key,ids in comparisons.items() if k in ids)
        context=related.get(n,'') if state!='paired' else ''
        cards.append(f"""<article id="s{k}" data-group="{g}" data-state="{state}" data-versions="{' '.join(src)}" data-pairs="{matches}">
        <h2><a href="#s{k}">{k}</a> {n} <small>{g}</small></h2>
        <a href="sheets/{k}.png"><img loading="lazy" alt="{n}" width="1920" height="{1016 if state=='paired' else 562}" src="preview/{k}.jpg"></a>
        <footer>{links}</footer>{context}</article>""")
    page="""<!doctype html><html lang="en"><meta charset="utf-8">
    <meta name="viewport" content="width=device-width,initial-scale=1">
    <title>ChuChu Rocket! · Screen comparison</title>
    <style>
    *{box-sizing:border-box}body{margin:0;background:#0b1119;color:#ecf2fa;font:16px/1.5 system-ui}
    main{max-width:1320px;margin:auto;padding:0 4% 60px}h1{font-size:clamp(24px,4vw,42px);letter-spacing:-.04em;margin:32px 0 8px}
    p,details{color:#c4d3e3;max-width:88ch}details:first-of-type{max-width:none}table{width:100%;text-align:center;font-size:14px}td:first-child{text-align:left}tbody tr:nth-child(odd){background:#172636}th{position:sticky;top:0;background:#0b1119}details div{max-height:65vh}summary{cursor:pointer;color:#79dfc9}
    nav{position:sticky;top:0;z-index:1;background:#0b1119f7;padding:14px 0;display:flex;flex-wrap:wrap;gap:8px;align-items:center}
    select,input,footer a{font:inherit;background:#1b2939;color:#edf5ff;border:1px solid #36516c;border-radius:6px;padding:8px;max-width:100%}
    input{min-width:100px;flex:1}article{scroll-margin-top:110px;margin:14px 0 50px}
    a{color:#79dfc9;text-decoration:none}a:hover{color:white;text-decoration:underline}
    h2{font-size:22px}small{float:right;color:#a8bad0;font-weight:400}img{display:block;width:100%;height:auto;border-radius:10px}
    footer{display:flex;flex-wrap:wrap;gap:7px;margin-top:10px}footer a{font-size:14px;color:#a7ceff}footer a:hover{background:#283c52}
    @media(max-width:700px){nav{position:static}article{scroll-margin-top:0}small{display:none}}
    </style><main id="top"><h1>ChuChu Rocket! · Screen comparison</h1>"""
    if 'wide' in sys.argv:
        page+='<p>Widescreen sample · PC 1920x1080, tablet 1920x1200, phone 2340x1080. <a href="../index.html">All screens</a></p>'
    elif (GALLERY/'wide/index.html').exists():
        page+='<p><a href="wide/index.html">Compare widescreen layouts</a></p>'
    if 'wide' not in sys.argv:
        review(data)
        (GALLERY/'inventory.html').write_text(inventory(data),encoding='utf8')
        page+='<p><a href="inventory.html">Browse by original mode, GBA callback or mobile screen class</a></p>'
        page+='<p><a href="review.html">Read the PC and mobile layout review and plan</a></p>'
        # The local inspection notes apply only to the reviewed PNGs.
        manifest=GALLERY/'inspection.json'
        if manifest.exists() and (GALLERY/'inspection.html').exists():
            from hashlib import sha256
            frames=dict(json.loads(manifest.read_text(encoding='utf8')))
            reviewed_count=len(frames)
            known={(row['name'],v):f"frames/{row['id']}-{v}.png"
                   for row in data for v in row['sources']}
            expected=set(known.values())
            wide=GALLERY/'wide/sources.json'
            if wide.exists():
                for row in json.loads(wide.read_text(encoding='utf8')):
                    for v in row['sources']:
                        path=f"wide/frames/{row['id']}-{v}.png"
                        expected.add(path)
                        # Wide sheets reuse inspected originals. Verify the
                        # copies too, in case only one gallery was rebuilt.
                        if v not in looks and (row['name'],v) in known:
                            frames.setdefault(path,frames.get(known[row['name'],v]))
            if expected == frames.keys() and all(
                    (GALLERY/p).is_file() and sha256((GALLERY/p).read_bytes()).hexdigest()==digest
                    for p,digest in frames.items()):
                page+=f'<p><a href="inspection.html">Native-resolution inspection notes · {reviewed_count} frames</a></p>'
    matrix.append('</tbody></table></div></details>')
    page+=''.join(matrix)
    if 'wide' not in sys.argv:
        page+=audit_one_sided(data, related)
    page+='<p>Each column shows the frames available for that version. A dash means no capture in this set. Some features are exclusive.</p>'
    page+=f"""<strong>{matched} comparisons &middot; {port_sheets-matched} port only &middot; {len(data)-port_sheets} original only &middot; {sum(counts.values())} local frames</strong>
    <p>{matched/len(data):.1%} of these {len(data)} sheets show both an original and a port.
    That covers {matched} of the {port_sheets} sheets with port captures. A comparison may use a different version or state.
    Exclusive screens count on one side only. These figures measure the current gallery, not completion of the game audit.</p>
    <p>Open a sheet for a larger view. The links below it open individual frames at capture size. Originals appear above port captures when both are available.</p>
    <details open><summary>Sources and gaps</summary>
    <p>Partial coverage. Dreamcast uses local Flycast snapshots. GBA uses ROM emulator renders, including scripted states.
    Mobile uses iPad HD 1.0 and iPhone 1.1.2 screen routines replayed in software. iPhone 480 uses the standard phone branch. Its editor requires direct entry and is absent from retail menus. These are approximate, especially gameplay, split views, text and effects.
    Stage, unlock state, language and animation timing can differ. This is a visual inventory, without pixel parity scores.</p>
    <p>Missing versions are omitted. A missing frame can mean an exclusive screen or an open capture.
    Gaps include live original network sessions, hardware link timing and some transitions. The editor disk error is exclusive to the port.
    Port captures use a software renderer and isolated test data. <a href="sources.json">View sources and port recipes</a>.</p></details>
    <nav><input type="search" id="q" aria-label="Search" placeholder="Search screens or numbers">
    <select id="group" aria-label="Section"><option value="">All sections</option>{''.join(f'<option>{s}</option>' for s in sections)}</select>
    <select id="version" aria-label="Version"><option value="">All versions</option>{''.join(f'<option value="{v}">{labels[v]} ({c})</option>' for v,c in counts.items())}</select>
    <select id="state" aria-label="Coverage"><option value="">All sheets</option><option value="paired">Comparisons</option><option value="reference">Original only</option><option value="port">Port only</option></select>
    <select id="pairs" aria-label="Compare versions"><option value="">Any combination</option>{pair_options}</select>
    <output></output> <a href="#top">Top</a></nav>"""
    page+=''.join(cards)+"""</main><script>
    const el=id=>document.getElementById(id)
    function filter(){
      let count=0
      for(const a of document.querySelectorAll('article')){
        a.hidden=!a.querySelector('h2').textContent.toLowerCase().includes(el('q').value.trim().toLowerCase())||
          ['group','state'].some(id=>el(id).value&&a.dataset[id]!==el(id).value)||
          (el('version').value&&!a.dataset.versions.split(' ').includes(el('version').value))||
          (el('pairs').value&&!a.dataset.pairs.split(' ').includes(el('pairs').value))
        if(!a.hidden)count++
      }
      document.querySelector('output').textContent=count+' sheets'
    }
    document.querySelector('nav').oninput=()=>{filter();document.querySelector('nav').scrollIntoView()}
    filter()
    </script></html>"""
    (GALLERY/'index.html').write_text(page,encoding='utf8')

def audit():
    """Check the local inventory against the recipes, sources and review ledger."""
    from hashlib import sha256
    import re
    root = Path('private/screens')
    def read(p):
        return json.loads(p.read_text(encoding='utf8'))

    def require(ok, detail):
        if not ok:
            raise ValueError(detail)

    rows = read(GALLERY/'sources.json')
    refs = read(Path('tools/screen_references.json'))
    expected = {(n,v):path for v,sources in refs.items() for n,path in sources.items()
                if GALLERY == root or n in sample}
    recipes = {(n,v):list(recipe) for (n,v),recipe in cases.items()
               if not n.startswith('_') and n != 'Seat disconnected'}
    expected.update({(n,v):(OUT/f'{n}.{v}.png').as_posix() for n,v in recipes})
    inspected = read(root/'inspection.json')
    hashes = dict(inspected)
    require(len(hashes) == len(inspected), 'Repeated review path')
    main = {(r['name'],v):f"frames/{r['id']}-{v}.png"
            for r in read(root/'sources.json') for v in r['sources']}
    wide = {f"wide/frames/{r['id']}-{v}.png"
            for r in read(root/'wide/sources.json') for v in r['capture']}
    require(set(hashes) == set(main.values()) | wide, 'Review inventory differs')
    if GALLERY == root:
        audit_one_sided(rows, related_sheets(rows))
        require((root/'inventory.html').read_text(encoding='utf8') == inventory(rows), 'Outdated source inventory')
    total = 0
    for i,r in enumerate(rows,1):
        n,k = r['name'],r['id']
        require(k == f'{i:03}', n)
        require(r['capture'] == {v:recipes[n,v] for v in r['sources'] if v in looks}, n)
        for v,src in r['sources'].items():
            require(expected.pop((n,v)) == src, src)
            frame = GALLERY/'frames'/f'{k}-{v}.png'
            path = frame.relative_to(root).as_posix() if v in looks else main[n,v]
            require(sha256(frame.read_bytes()).hexdigest() == hashes[path], frame)
            with Image.open(src) as a, Image.open(frame) as b:
                require(a.size == b.size and a.convert('RGB').tobytes() == b.convert('RGB').tobytes(), src)
            total += 1
        height = 1016 if 0 < len(r['capture']) < len(r['sources']) else 562
        with Image.open(GALLERY/'sheets'/f'{k}.png') as sheet:
            require(sheet.size == (1920,height), k)
            sheet.verify()
        with Image.open(GALLERY/'preview'/f'{k}.jpg') as thumb:
            thumb.load()
            require(thumb.width == 1200, k)
    require(not expected, list(expected))
    pages = ['index.html'] if GALLERY != root else ['index.html','review.html','inspection.html','inventory.html']
    for page in pages:
        html = (GALLERY/page).read_text(encoding='utf8')
        for link in re.findall(r'(?:href|src)="([^"#]+)"', html):
            require((GALLERY/link).is_file(), link)
    print(GALLERY, len(rows), 'sheets,', total, 'frames checked against local files')


if __name__ == '__main__' and 'audit' in sys.argv:
    audit()

if __name__=='__main__' and 'build' in sys.argv:
    build()
