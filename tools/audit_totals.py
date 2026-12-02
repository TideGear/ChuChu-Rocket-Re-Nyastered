#!/usr/bin/env python3
"""Print progress totals from the code-derived checklists in docs/checklists/ (goal.md: progress = these totals).

usage: audit_totals.py [--list] [--file docs/checklists/dc_puzzle.md]
Each checklist is a markdown table `| id | kind | what | status | evidence |`. Closed statuses: verified, accepted (residue with a named cause),
untestable (with a reason), not-in-mode. Open statuses: partial, open. The milestone is done when no row is open or partial.
--list also prints every row that is not closed, with its evidence, so the next step can be chosen from it. Exit code 1 while rows remain open."""
import glob, os, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CLOSED = ('verified', 'accepted', 'untestable', 'not-in-mode')
ORDER = ('verified', 'accepted', 'untestable', 'not-in-mode', 'partial', 'open')


def rows_of(path):
    rows = []
    for line in open(path, encoding='utf-8'):
        if not line.startswith('|'): continue
        cells = [c.strip() for c in line.strip().strip('|').split('|')]
        if len(cells) < 5 or cells[0] in ('id', '---') or set(cells[0]) <= {'-'}: continue
        rows.append(cells)
    return rows


def main():
    a = sys.argv[1:]
    files = [a[a.index('--file') + 1]] if '--file' in a else sorted(glob.glob(os.path.join(ROOT, 'docs', 'checklists', '*.md')))
    remaining = 0
    for f in files:
        rows = rows_of(f)
        count = {s: 0 for s in ORDER}
        bad = []
        for r in rows:
            s = r[3].split()[0].rstrip(':;,').lower() if r[3] else ''
            if s in count: count[s] += 1
            else: bad.append(r)
        closed = sum(count[s] for s in CLOSED)
        print(f'{os.path.basename(f)}: {len(rows)} rows, {closed} closed ({closed * 100 // max(1, len(rows))}%), ' + ', '.join(f'{count[s]} {s}' for s in ORDER if count[s]))
        for r in bad: print(f'  unrecognised status in row {r[0]}: {r[3]!r}')
        remaining += len(rows) - closed
        if '--list' in a:
            for r in rows:
                if r[3].split()[0].rstrip(':;,').lower() not in CLOSED: print(f'  [{r[3].split()[0]}] {r[0]} {r[2]} :: {r[4]}')
    return 1 if remaining else 0


if __name__ == '__main__':
    sys.exit(main())
