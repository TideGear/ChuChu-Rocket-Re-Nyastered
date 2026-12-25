#!/usr/bin/env python3
"""The content checklists: everything the original games hold, read from their own code and data, and what the port does with each item.

  content_audit.py                      write docs/checklists/content_<version>.tsv again (keeps every status and evidence, adds what is new as `todo`)
  content_audit.py --check              exit 0 only when nothing is `todo` or `missing` and every row is sound; prints the totals
  content_audit.py --list V [S] [K]     rows of version V, with status S and kind K
  content_audit.py --set V STATUS EVIDENCE ID...   judge rows; an ID may be a pattern (screen/*), `S:pattern` takes only rows with status S

Needs capstone and the extracted originals in analysis/ (docs/full_audit.md has the rules). `--check` without them checks the rows only and says so.
Evidence is one line. What it cites is checked: `game/app/main.cpp#Name` (file, and the name in it), `test:name` (a test program or tools/test_*.py),
`commit:hash`, and `same:<version>/<id>` (another row, which must be closed too)."""
import collections, fnmatch, importlib, os, re, subprocess, sys
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__))); LISTS = os.path.join(ROOT, 'docs', 'checklists')
sys.path.insert(0, os.path.join(ROOT, 'tools', 'content'))
VERSIONS = ('gba', 'dreamcast', 'ipad', 'iphone', 'android')
STATUSES = ('port', 'fixed', 'unused', 'replaced', 'declined', 'owner', 'missing', 'todo'); OPEN = ('missing', 'todo')
HEAD = ('id', 'kind', 'name', 'address', 'status', 'evidence')


def path(version): return os.path.join(LISTS, 'content_%s.tsv' % version)


def read(version):
    rows = collections.OrderedDict()
    if os.path.exists(path(version)):
        for line in open(path(version), encoding='utf-8').read().splitlines()[1:]:
            c = (line.split('\t') + [''] * 6)[:6]
            if c[0] in rows: raise SystemExit('%s: %s is there twice' % (version, c[0]))
            rows[c[0]] = c
    return rows


def write(version, rows):
    os.makedirs(LISTS, exist_ok=True)
    with open(path(version), 'w', encoding='utf-8', newline='\n') as f:
        f.write('\t'.join(HEAD) + '\n')
        for r in rows.values(): f.write('\t'.join(re.sub(r'\s+', ' ', c).strip() for c in r) + '\n')


def source(version):
    """Rows (id, kind, name, address) from the original, or None when its files are not here."""
    if not os.path.exists(os.path.join(ROOT, 'tools', 'content', version + '.py')): return []
    m = importlib.import_module(version)
    return list(m.items(ROOT)) if m.present(ROOT) else None


def merge(version):
    old, new = read(version), source(version)
    if new is None: print(version, 'originals not found: list left alone'); return
    rows = collections.OrderedDict((i, [i, k, n, a] + (old[i][4:6] if i in old else ['todo', ''])) for i, k, n, a in new)
    if len(rows) != len(new): raise SystemExit(version + ': the source gave an id twice: %s' % [i for i, n in collections.Counter(r[0] for r in new).items() if n > 1][:5])
    gone = [i for i in old if i not in rows]
    for i in gone:
        if old[i][4] != 'todo': rows[i] = old[i]; print('%s: %s is no longer found in the original; kept' % (version, i))
    write(version, rows); print('%-10s %5d rows, %d new' % (version, len(rows), sum(i not in old for i in rows)))


class Evidence:
    """Checks what a line of evidence cites."""
    def __init__(self, lists): self.lists, self.files, self.commits, self.tests = lists, {}, {}, None

    def text(self, p):
        if p not in self.files:
            f = os.path.join(ROOT, p); self.files[p] = open(f, encoding='utf-8', errors='replace').read() if os.path.isfile(f) else None
        return self.files[p]

    def problems(self, text):
        for p, name in re.findall(r'\b((?:game|tools|docs|android)/[\w./-]+\.\w+)(?:#([\w:~]+))?', text):
            t = self.text(p)
            if t is None: yield p + ' does not exist'
            elif name and not re.search(r'(?<!\w)' + re.escape(name.split('::')[-1]) + r'(?!\w)', t): yield '%s has no %s' % (p, name)
        for t in re.findall(r'\btest:(\w+)', text):
            if self.tests is None:
                self.tests = set(re.findall(r'\b(\w+)\b', self.text('game/CMakeLists.txt') or '')) | {f[:-3] for f in os.listdir(os.path.join(ROOT, 'tools')) if f.startswith('test_')}
            if t not in self.tests: yield 'no test ' + t
        for c in re.findall(r'\bcommit:([0-9a-f]+)', text):
            if c not in self.commits: self.commits[c] = subprocess.run(['git', '-C', ROOT, 'cat-file', '-e', c + '^{commit}'], capture_output=True).returncode == 0
            if not self.commits[c]: yield 'no commit ' + c
        for v, i in re.findall(r'\bsame:(\w+)/(\S+?)(?=[;,\s]|$)', text):
            r = self.lists.get(v, {}).get(i)
            if r is None: yield 'no row %s/%s' % (v, i)
            elif r[4] in OPEN: yield '%s/%s is still open' % (v, i)


def check():
    lists = {v: read(v) for v in VERSIONS}; ev = Evidence(lists); bad = []; total = collections.Counter()
    for v in VERSIONS:
        rows, src = lists[v], source(v); count = collections.defaultdict(collections.Counter)
        if not rows: bad.append(v + ': no list')
        if src is None: print(v + ': originals not here, only the rows are checked')
        for i in {s[0] for s in src or ()} - set(rows): bad.append('%s: %s is in the original and has no row' % (v, i))
        for r in rows.values():
            count[r[1]][r[4]] += 1; total[r[4]] += 1
            if r[4] not in STATUSES: bad.append('%s: %s has status "%s"' % (v, r[0], r[4]))
            elif r[4] in OPEN: bad.append('%s: %s is %s' % (v, r[0], r[4]))
            elif not r[5]: bad.append('%s: %s has no evidence' % (v, r[0]))
            bad += ['%s: %s: %s' % (v, r[0], p) for p in ev.problems(r[5])]
        print('\n%s: %d rows' % (v, len(rows)))
        for k, c in count.items(): print('  %-12s %5d  %s' % (k, sum(c.values()), ', '.join('%s %d' % (s, c[s]) for s in STATUSES if c[s])))
    print('\nall: %d rows  %s' % (sum(total.values()), ', '.join('%s %d' % (s, total[s]) for s in STATUSES if total[s])))
    for b in bad[:40]: print('  ' + b)
    print('%d problems' % len(bad) if bad else 'nothing open'); return 1 if bad else 0


def judge(version, status, evidence, ids):
    if status not in STATUSES: raise SystemExit('status: ' + ', '.join(STATUSES))
    rows = read(version); n = 0; problems = list(Evidence({v: read(v) for v in VERSIONS}).problems(evidence))
    if problems: raise SystemExit('; '.join(problems))
    for pattern in ids:
        only, _, p = pattern.rpartition(':') if pattern.partition(':')[0] in STATUSES else ('', '', pattern); hit = 0
        for i, r in rows.items():
            if (i == p or fnmatch.fnmatchcase(i, p)) and (not only or r[4] == only): r[4], r[5] = status, evidence; hit += 1
        if not hit: print('no row for', pattern)
        n += hit
    write(version, rows); print(n, 'rows', status)


def main(a):
    if a[:1] == ['--check']: return check()
    if a[:1] == ['--list']:
        for r in read(a[1]).values():
            if (len(a) < 3 or r[4] == a[2]) and (len(a) < 4 or r[1] == a[3]): print('\t'.join(r))
        return 0
    if a[:1] == ['--set']: judge(a[1], a[2], a[3], a[4:]); return 0
    if a and a[0].startswith('-'): print(__doc__); return 2
    for v in a or VERSIONS: merge(v)
    return 0


if __name__ == '__main__': sys.exit(main(sys.argv[1:]))
