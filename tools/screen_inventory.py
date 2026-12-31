"""Link source checklist entries to related gallery frames, without inferring execution."""
import csv
from html import escape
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
            parts.append('<p>Walk files identify a callback by address in the original capture filename. Other links show related screens, including scripted ROM sessions.</p>')
        parts.append('<table><tr><th>Source</th><th>Related comparisons</th><th>Checklist</th></tr>')
        for key,r in rows.items():
            names = mapping[key].split('|') if mapping[key] else []
            links = []
            if v == 'gba':
                for x in data:
                    if Path(x['sources'].get('gba','')).name.startswith(key[1:]+'_'):
                        links.append(f'<a href="frames/{x["id"]}-gba.png">Walk {x["id"]}</a>')
            for name in names:
                x = by_name[name]
                if source in x['sources']:
                    links.append(f'<a href="sheets/{x["id"]}.png">{escape(name)}</a>')
            label = ' &middot; '.join(links) or ('Unused' if r['status']=='unused' else 'No direct comparison')
            if v == 'dreamcast' and key == '20':
                label = vmu_transition()
            parts.append(f'<tr><td>{key}</td><td>{label}</td><td><details><summary>Notes</summary>'
                         f'{escape(r["id"])} ({escape(r["address"])}) {escape(r["evidence"])}</details></td></tr>')
        parts.append('</table>')
    return '\n'.join(parts) + '</html>'
