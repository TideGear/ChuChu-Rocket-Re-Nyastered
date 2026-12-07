#!/usr/bin/env python3
"""Print progress totals from the code-derived checklists in docs/checklists/ (goal.md: progress = these totals).

usage: audit_totals.py [--list] [--next] [--file docs/checklists/dc_puzzle.md]
Each checklist is a markdown table `| id | kind | what | status | evidence | tries | next |`.
Closed statuses: verified, accepted (residue with a named cause), untestable (with a reason), not-in-mode.
Open statuses: partial, open, blocked (waiting on a user decision; the question is in `next`). The milestone is done when no row is open.
tries = work sessions spent on the row without closing it. At TRY_CAP the next session on that row must close it
(verified / accepted / untestable) or set it to blocked with one question for the user; it may not trace further.
--list prints every open row with its tries and next action.
--next prints the single row to work on: rows whose next action starts with VISIBLE: (a defect a player can see) first,
then rows at the try cap, then table order; blocked rows are skipped. Exit code 1 while rows remain open."""
import glob, os, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CLOSED = ('verified', 'accepted', 'untestable', 'not-in-mode')
ORDER = ('verified', 'accepted', 'untestable', 'not-in-mode', 'partial', 'open', 'blocked')
TRY_CAP = 2


def rows_of(path):
    rows = []
    for line in open(path, encoding='utf-8'):
        if not line.startswith('|'): continue
        cells = [c.strip() for c in line.strip().strip('|').split('|')]
        if len(cells) < 5 or cells[0] in ('id', '---') or set(cells[0]) <= {'-'}: continue
        while len(cells) < 7: cells.append('')
        rows.append(cells)
    return rows


def status(r): return r[3].split()[0].rstrip(':;,').lower() if r[3] else ''


def tries(r):
    try: return int(r[5])
    except ValueError: return 0


def main():
    a = sys.argv[1:]
    files = [a[a.index('--file') + 1]] if '--file' in a else sorted(glob.glob(os.path.join(ROOT, 'docs', 'checklists', '*.md')))
    remaining = 0
    for f in files:
        rows = rows_of(f)
        count = {s: 0 for s in ORDER}
        bad = []
        for r in rows:
            s = status(r)
            if s in count: count[s] += 1
            else: bad.append(r)
        closed = sum(count[s] for s in CLOSED)
        print(f'{os.path.basename(f)}: {len(rows)} rows, {closed} closed ({closed * 100 // max(1, len(rows))}%), ' + ', '.join(f'{count[s]} {s}' for s in ORDER if count[s]))
        for r in bad: print(f'  unrecognised status in row {r[0]}: {r[3]!r}')
        opened = [r for r in rows if status(r) not in CLOSED]
        for r in opened:
            if status(r) != 'blocked' and not r[6]: print(f'  row {r[0]} has no next action: give it one')
        remaining += len(opened)
        if '--list' in a:
            for r in opened: print(f'  [{status(r)} tries {tries(r)}] {r[0]} {r[2]} :: next: {r[6]}')
        if '--next' in a:
            work = [r for r in opened if status(r) != 'blocked']
            work.sort(key=lambda r: (not r[6].startswith('VISIBLE:'), tries(r) < TRY_CAP, rows.index(r)))
            if work:
                r = work[0]
                must = ' (at the try cap: close it as verified/accepted/untestable or set it blocked with one question; no more tracing)' if tries(r) >= TRY_CAP else ''
                print(f'NEXT ROW {r[0]} [{status(r)}, tries {tries(r)}/{TRY_CAP}]{must}\n  what: {r[2]}\n  next: {r[6]}')
            blocked = [r for r in opened if status(r) == 'blocked']
            for r in blocked: print(f'BLOCKED {r[0]}: {r[6]}')
    return 1 if remaining else 0


if __name__ == '__main__':
    sys.exit(main())
