"""Link source checklist entries to related gallery frames, without inferring execution."""
import csv
from collections import defaultdict
from hashlib import sha256
from html import escape
import json
from pathlib import Path
import re
from PIL import Image

# The keys here are checked against the project's inventories on every build.
# Names identify a screen family. Never treat a neighboring state as a trace.
DC = {
    '00': 'Startup', '01': 'Studio', '02': 'Title|Demo', '03': 'Memory card',
    '04': '', '05': 'Main menu', '06': 'Help', '07': 'Players|Challenge select|Puzzle select',
    '08': 'Puzzle editor', '09': 'Online', '10': '', '11': 'Options',
    '12': 'Battle play|Team battle', '13': 'Battle play|Team battle',
    '14': 'Challenge play', '15': 'Puzzle running', '16': '', '17': 'Staff roll',
    '18': '', '19': '', '20': '', '21': '', '22': '',
}

MOBILE = {
    'AppScreen': '', 'BHScreen': 'Binary Hammer', 'SegaScreen': 'Startup',
    'SonicTeamScreen': 'Studio', 'MenuScreen': 'Main menu', 'TitleScreen': 'Title',
    'ChallengeGameScreen': 'Challenge play', 'ChallengeSelectScreen': 'Challenge select',
    'CreditsScreen': 'Credits', 'EndScreen': 'Unlock 1', 'FourBattleGameScreen': 'Battle play',
    'GameCenterScreen': 'Game Center', 'GameScreen': '', 'HelpOptionsScreen': 'Options|Sounds|Costumes',
    'HelpScreen': 'Help', 'NetFourBattleGameScreen': 'Match host|Match guest|Online connection error',
    'PlayerSelectScreen': 'Players|Battle settings',
    'PuzzleGameScreen': 'Puzzle running|Tutorial', 'SplitFourBattleGameScreen': 'Split battle',
    'SplitTeamBattleGameScreen': 'Split team', 'StageSelectScreen': 'Puzzle select',
    'TeamBattleGameScreen': 'Team battle', 'EditorGameScreen': 'Editor tools',
    'UpsellScreen': 'Upsell', 'DownloadScreen': '',
}

GBA = {
    'Battle play|Battle ranking': '005514 0057b4 005838 0059a4 005b58 005d34 005f38',
    'Challenge play|Challenge clear': '007dfc 007e80 007ea8 007ebc 007fdc 008214 0082e4',
    'Puzzle planning|Puzzle running': '00aec0 00aff4 00b018 00b030 00b044 00b094 00b210 00b294',
    'Challenge stage trial': '00c248 00c2c4 00c2ec',
    'First language choice': '00c3d4 00c4d8',
    'Startup|Studio|Title': '00c58c 00c5b8 00c68c 00c6e8 00c774 00c9a0 01e8f0',
    'Main menu': '00cabc 00cd98',
    'Start method': '00cf90 00d0bc 020c08',
    'Players': '00d314 00de70',
    'Battle stages|Team stages': '00e2d0 00e4b8 00e9f4 00ebdc',
    'Challenge select': '00f11c 00f53c',
    'Puzzle select|User regions': '00fc88 010468',
    'Four player editor|Challenge board loaded': '010ff8',
    'Stage warning|Stage cat limit': '0114c8',
    'Stage confirmation|Stage pause': '011504 011600',
    'Challenge types': '0116b4',
    'Stage types': '01179c',
    'Stage types|Stage files': '0118e4 011c34',
    'Character editor|Character pause': '014240 014424 0144cc 01460c 014800 014974',
    'Exchange data|Sending|Receiving': '0158ac 0159c0 015af8 016324 0167fc 01d718 01dcb4 01e104',
    'Options': '016ac4 01713c',
    'General': '0172fc', 'Battle rules': '017768', 'Control method': '017b88',
    'Records': '017eb8', 'Language': '018520',
    'GBA connected|GBA home|Download Corner 2': '01874c 0192b8 019358',
    'Stage comment|Character name': '01a4e0 01b104',
    'GBA credits|GBA unlock|GBA completion': '01b56c 01b694 01ba38',
    'Stage files|Challenge load preview': '01bb4c 01bc4c 01bca4 01be1c 01c360',
    'Character files|Download destination': '01ccf8 01cde0 01ce3c 01cfa0 01d4a0',
    'Demo': '01e70c',
    'Link search|Program transfer': '020c9c 020ecc 020f5c 020f94 020fd4 021018 021070 021218',
}


def checklist(version, kind):
    path = Path('docs/checklists') / f'content_{version}.tsv'
    with path.open(encoding='utf8') as f:
        return [r for r in csv.DictReader(f, delimiter='\t') if r['kind'] == kind]


def vmu_transition():
    """Paired Flycast RGB and mode samples, separate from menu comparisons."""
    folder = Path('local/modecap/m20')
    samples = []
    for frame,mode in [(1512,3), (1514,20), (1516,20), (1518,5), (1520,5)]:
        ram = folder / f'm_{frame:05}.ram'
        bmp = folder / f'm__{frame:05}.bmp'
        if not ram.exists() or not bmp.exists():
            return 'VMU transition samples unavailable'
        with ram.open('rb') as f:
            f.seek(0x1af108)
            if int.from_bytes(f.read(4),'little') != mode:
                raise ValueError(f'Unexpected mode at {ram}')
        with Image.open(bmp) as im:
            blank = im.convert('RGB').getbbox() is None
        if blank != (frame != 1512):
            raise ValueError(f'Unexpected VMU transition at {bmp}')
        samples.append(f'<a href="../../{bmp.as_posix()}">{frame} (mode {mode})</a>')
    return ('VMU write. Both mode 20 samples are black. The port saves to disk. '
            'No separate menu observed.<br>' + ' &middot; '.join(samples))


# Read from the ROM. A loader or handoff runs one frame and installs the callback
# named here (080006e0), so it has no screen of its own to compare.
installs = {a: b for b, group in {
    '08007ebc': '08007dfc 08007e80', '0800f11c': '0800f53c', '0800f53c': '08007ea8',
    '0800b044': '0800aec0 0800aff4', '0800b094': '0800b018', '08010468': '0800b030',
    '08007e80, 08007ea8 or 0801ba38': '080082e4', '0800aff4, 0800b030 or 0801ba38': '0800b294',
    '0800c3d4': '0800c4d8', '0800c58c': '0800c5b8', '0800c68c': '0800c6e8', '0800c774': '0800c9a0',
    '0800c2ec': '0800c248', '08010ff8': '0800c2c4 080118e4', '0801179c': '08011c34',
    '0800cf90': '0800d0bc', '0800d314': '0800de70', '0800fc88': '08010468',
    '0801874c': '080192b8 08019358', '080158ac': '080159c0', '0801b56c': '0801ba38',
    '0801ccf8': '0801ce3c', '080057b4': '08005514', '08005b58': '080059a4', '08005f38': '08005d34',
}.items() for a in group.split()}


def gba_evidence(data, keys):
    """Separate the dispatch during a frame from a pointer sampled after it."""
    scripts = {}
    ran = defaultdict(list)
    for group in ('help', 'pause', 'stage', 'link', 'boot'):
        folder = Path('private') / ('gba_' + group)
        report = folder / 'dispatch.json'
        if report.exists():
            scripts[folder] = json.loads(report.read_text(encoding='utf8'))
            for addr in scripts[folder]['dispatched']:
                ran[addr].append(group)
    frames = defaultdict(list)
    walks = defaultdict(list)
    paused = []
    for x in data:
        if 'gba' not in x['sources']:
            continue
        path = Path(x['sources']['gba'])
        key = x['id']
        link = f'<a href="frames/{key}-gba.png" title="{escape(x["name"])}">{key}</a>'
        if re.fullmatch(r'8[0-9a-f]{6}_\d+_\d+\.png', path.name):
            walks['0'+path.name[:7]].append(link)
        if path.parent in scripts:
            record = scripts[path.parent]['images'][path.name]
            with Image.open(path) as im:
                if sha256(im.convert('RGB').tobytes()).hexdigest() != record['rgb']:
                    raise ValueError(f'Replay no longer matches {path}. Run gba_gallery_trace.py again.')
            addr = record['callback']
            if addr is None:
                paused.append(link)
            elif addr not in scripts[path.parent]['dispatched']:
                raise ValueError(f'Missing dispatch for {path}')
            else:
                frames[addr].append(f'{link} (frame {record["frame"]})')

    recorded = keys & frames.keys()
    sampled = keys & walks.keys() - recorded
    earlier = keys & ran.keys() - recorded - sampled
    missing = keys - recorded - sampled - earlier
    summary = [f'<p>Of {len(keys)} listed callbacks, {len(recorded)} ran on a reviewed frame, '
               f'{len(sampled)} more appear in walk filenames, {len(earlier)} more ran during a replay '
               f'without a matching frame and {len(missing)} have neither record. These are callbacks, '
               'including setup and transitions. Several can serve a single screen.</p>',
               f'<p>Replayed {len(scripts)} of 5 scripts. Replay links show the emulator frame number. '
               'The ROM dispatched the callback within that frame and RGB pixels matched the original capture. '
               'Walk links identify the pointer sampled after a frame. Neither proves which routine drew each layer.</p>']
    if paused:
        summary.append('<p>Pixels matched without a same-frame dispatch at 080006c4 &middot; '
                       + ', '.join(paused) + '</p>')
    evidence = {}
    for addr in sorted(keys | ran.keys() | walks.keys()):
        notes = []
        if addr in frames:
            notes.append('Replay ' + ', '.join(frames[addr]))
        if addr in walks:
            notes.append('Walk ' + ', '.join(walks[addr]))
        if addr in earlier or (addr not in keys and addr in ran):
            notes.append('Session only &middot; ' + ', '.join(ran[addr]))
        if addr not in keys:
            summary.append(f'<p>Outside checklist &middot; {addr} &middot; ' + ' '.join(notes) + '</p>')
        if addr in installs:
            notes.append('Loader or handoff, installs ' + installs[addr])
        evidence[addr] = '<br>'.join(notes) or 'No dispatch or walk record'
    return ''.join(summary), evidence


def inventory(data):
    by_name = {x['name']: x for x in data}
    parts = ['''<!doctype html><html lang="en"><meta charset="utf-8">
    <meta name="viewport" content="width=device-width, initial-scale=1">
    <title>Source inventory</title><style>
    body{font:16px/1.55 system-ui;max-width:1100px;margin:auto;padding:2em;background:#101928;color:#edf4ff}
    a{color:#8fd6ff}table{border-collapse:collapse;width:100%}td,th{padding:.6em;border-bottom:1px solid #36485e;text-align:left}
    td:first-child{font-family:monospace}th{background:#19283e}summary{cursor:pointer}details{font-size:.9em;color:#bfcbdf}
    </style><a href="index.html">All screens</a><h1>Source inventory</h1>
    <p>Use this list to find related comparisons by mode, callback or class. A link does not establish
    execution of every callback or coverage of every state. Select checklist notes for the project's
    separate implementation assessment.</p>
    <p><a href="#dreamcast">Dreamcast</a> &middot; <a href="#gba">GBA</a> &middot;
    <a href="#ipad">iPad</a> &middot; <a href="#iphone">iPhone</a> &middot; <a href="#android">Android</a></p>''']
    gba = {'08'+addr: name for name, group in GBA.items() for addr in group.split()}
    if len(gba) != sum(len(group.split()) for group in GBA.values()):
        raise ValueError('Repeated GBA callback')
    for v, title, source in [('dreamcast','Dreamcast modes','fly'), ('gba','GBA callbacks','gba'),
                             ('ipad','iPad classes','ipad'), ('iphone','iPhone classes','iphone'),
                             ('android','Android classes','android')]:
        if v in ('dreamcast','gba'):
            mapping = DC if v == 'dreamcast' else gba
            rows = {r['id'].split('/')[-1]:r for r in checklist(v, 'mode' if v == 'dreamcast' else 'screen')}
            if rows.keys() != mapping.keys():
                raise ValueError((v, rows.keys() ^ mapping.keys()))
        else:
            mapping = MOBILE
            rows = {}
            for r in checklist(v, 'function'):
                for key in re.findall(r'\b(\w+Screen)\b', r['id']):
                    if key not in rows or r['id'].endswith('::render'):
                        rows[key] = r
        parts.append(f'<h2 id="{v}">{title} ({len(rows)})</h2>')
        if v == 'android':
            parts.append('<p>Original mobile comparisons use iOS. Android classes are listed for follow-up. No native Android captures are counted.</p>')
        if v == 'gba':
            summary, evidence = gba_evidence(data, rows.keys())
            parts.append(summary)
        extra = '<th>Callback evidence</th>' if v == 'gba' else ''
        parts.append(f'<table><tr><th>Source</th>{extra}<th>Related comparisons</th><th>Checklist</th></tr>')
        for key,r in rows.items():
            names = mapping[key].split('|') if mapping[key] else []
            links = []
            extra = f'<td>{evidence[key]}</td>' if v == 'gba' else ''
            for name in names:
                x = by_name[name]
                if source in x['sources']:
                    links.append(f'<a href="sheets/{x["id"]}.png">{escape(name)}</a>')
            label = ' &middot; '.join(links) or ('Unused' if r['status']=='unused' else 'No direct comparison')
            if v == 'dreamcast' and key == '20':
                label = vmu_transition()
            parts.append(f'<tr><td>{key}</td>{extra}<td>{label}</td><td><details><summary>Notes</summary>'
                         f'{escape(r["id"])} ({escape(r["address"])}) {escape(r["evidence"])}</details></td></tr>')
        parts.append('</table>')
    return '\n'.join(parts) + '</html>'
