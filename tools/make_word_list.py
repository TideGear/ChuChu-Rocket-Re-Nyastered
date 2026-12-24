#!/usr/bin/env python3
"""Writes game/core/net_word_list.hpp, the words that player and room names may not use.

usage: make_word_list.py <folder with the files en, fr, de, it, es>

The files come from https://github.com/LDNOOBW/List-of-Dirty-Naughty-Obscene-and-Otherwise-Bad-Words
(Creative Commons Attribution 4.0). Changed here: names have 16 ASCII letters, so longer and other entries
are left out, and so are words that are ordinary ones in another meaning or language (DROP).
"""
import os
import sys

DROP = {
    'en': '''alaskan pipeline|auto erotic|baby batter|baby juice|babeland|ball gravy|ball kicking|bangbus|bareback|barely legal|barenaked|bastinado|big black|big knockers|birdlock|blonde action|
        blue waffle|bondage|booty call|brown showers|brunette action|bullet vibe|busty|butt|camel toe|circlejerk|clover clamps|cornhole|creampie|dingleberry|dingleberries|dirty pillows|dolcett|domination|
        dommes|donkey punch|dp action|dvda|ecchi|escort|eunuch|fecal|figging|fingering|girl on|girl on top|girls gone wild|god damn|golden shower|goo girl|goodpoop|grope|guro|hard core|hardcore|hooker|
        horny|hot carl|hot chick|huge fat|humping|intercourse|jelly donut|juggs|kinbaku|kinky|knobbing|lemon party|lovemaking|menage a trois|mong|mound of venus|mr hands|nawashi|negro|nutten|octopussy|one guy one jar|
        panties|panty|playboy|pleasure chest|poof|poon|quim|reverse cowgirl|rosy palm|rusty trombone|sadism|santorum|scat|scissoring|shibari|shota|shrimping|skeet|snatch|snowballing|splooge moose|
        spunk|strappado|strip club|style doggy|suicide girls|sultry women|swinger|tainted love|taste my|tied up|tight white|tongue in a|topless|tosser|tushy|twinkie|undressing|violet wand|voyeur|
        voyuer|venus mound|wet dream|wrapping men|xx|how to kill|make me come|yellow showers|beaver cleaver|dirty sanchez|fuck buttons|nude|sexy|sexual|sexually|sexuality''',
    'fr': 'bander|bigornette|bite|bitte|bloblos|bordel|brackmard|caca|chatte|con|conne|folle|gerbe|gerber|grande folle|gueule|jouir|malpt|meuf|negro|palucher|pipi|pisser|ramoner|suce|tanche|teuch|tringler|trique|turlute|zigounette|zizi',
    'de': 'bimbo|bonze|bratze|fratze|hackfresse|ische|kimme|mufti|muschi|nackt|pimpern|pinkeln|popel|poppen|reudig|rosette|schabracke|schiesser|schnackeln|pisser|kampflesbe',
    'it': '''allupato|ammucchiata|arrapato|assatanato|bagnarsi|balle|battere|battona|belino|biga|bofilo|boiata|bordello|brinca|cacca|cadavere|caciocappella|cagna|casci|cesso|checca|chiappa|ciospo|cornuto|cozza|fava|
        femminuccia|finocchio|goldone|guardone|imbecille|ingoio|lecchino|lofare|loffa|loffare|mannaggia|mona|monta|montare|mussa|nave scuola|padulo|palle|palloso|patacca|patonza|pecorina|pesce|picio|pincare|
        pippa|pippone|pistolotto|pisello|pomiciare|pompa|pompino|porca|porca miseria|porco|porco due|porco zio|potta|quaglia|regina|rizzarsi|ruffiano|sbattere|sbattersi|sega|soccia|socmel|sorca|spagnola|sveltina|
        tarzanello|terrone|tirare|topa|trombare|vacca|vangare|zinne|zio cantante|succhione''',
    'es': 'asesinato|asno|caca|chupada|concha|drogas|esperma|idiota|infierno|maciza|macizorra|maldito|martillo|orina|pedo|pervertido|pinche|pis|prostituta|racista|ramera|semen|trio|verga|mamada',
}
MORE = ['nazi', 'nazis', 'hitler', 'kkk', 'heil hitler', 'sieg heil', 'niggers', 'niggas', 'fags', 'faggots', 'cunts', 'sluts', 'whores', 'dicks', 'pussies', 'retard', 'retards', 'chink', 'gook', 'kys', 'kill yourself',
        'shithead', 'dickhead', 'fck', 'fuk', 'fuq', 'wtf', 'stfu', 'encule', 'enculer', 'ntm', 'nique ta mere', 'polla', 'pollas', 'maricon', 'cabron', 'nutten', 'bastard']
# Found anywhere in a name, with the letters apart or not. Only words that no ordinary word or name contains.
ANYWHERE = ['fuck', 'nigger', 'nigga', 'faggot', 'motherfuck']
# Found anywhere inside one word.
INSIDE = ['asshole', 'arsehole', 'bitch', 'blowjob', 'bullshit', 'pedophil', 'paedophil', 'pornhub', 'whore', 'hurensohn', 'arschloch', 'schwuchtel', 'vaffanculo', 'puttana', 'gilipollas', 'hijoputa', 'hijodeputa',
          'connard', 'enculeur', 'filsdepute', 'jigaboo', 'gangbang', 'cumshot', 'dildo', 'rapist']
FINE = ['therapist', 'therapists']


def letters(text):
    return ''.join(c for c in text if c.isalnum())


def main():
    words = set()
    for lang, dropped in DROP.items():
        drop = {w.strip() for w in dropped.split('|')}
        for line in open(os.path.join(sys.argv[1], lang), encoding='utf-8'):
            w = line.strip().lower()
            if w and w.isascii() and len(w) <= 16 and w not in drop:
                words.add(letters(w))
    words |= {letters(w) for w in MORE}
    words = sorted(w for w in words if len(w) > 2)
    out = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'game', 'core', 'net_word_list.hpp')

    def table(name, items):
        text, line = f'inline const char* const {name}[] = {{\n', '   '
        for w in items:
            if len(line) + len(w) > 170:
                text, line = text + line + '\n', '   '
            line += f' "{w}",'
        return text + line + ' nullptr};\n'
    with open(out, 'w', encoding='ascii', newline='\n') as f:
        f.write('// Offensive words that names may not use (net_words.hpp). Written by tools/make_word_list.py.\n'
                '// From "List of Dirty, Naughty, Obscene, and Otherwise Bad Words" (github.com/LDNOOBW), CC BY 4.0\n'
                '// (creativecommons.org/licenses/by/4.0), changed: shortened to what fits in a name, ordinary words left out, some added.\n'
                '#pragma once\nnamespace ccr { namespace net {\n')
        f.write(table('kBadWords', words) + table('kBadAnywhere', ANYWHERE) + table('kBadInside', INSIDE) + table('kFineWords', FINE))
        f.write('} } // namespace ccr::net\n')
    print(len(words), 'words')


if __name__ == '__main__':
    main()
