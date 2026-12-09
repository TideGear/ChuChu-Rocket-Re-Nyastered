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
then rows at the try cap, then table order; blocked rows are skipped. --next --visible considers VISIBLE rows only. Exit code 1 while rows remain open.
--check [--base REV] compares the checklist with git revision REV (default HEAD) and fails when: more than one row changed,
a row's tries rose by more than 1 or was lowered while open, a row was newly blocked while VISIBLE or below the cap
(unless its next starts with "NEEDS:", naming a file, hardware or decision only the user can supply),
a blocked question asks to reset or raise the try cap, or an open row has no next action. tools/hooks/pre-commit runs it."""
import glob, os, re, subprocess, sys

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


CAP_QUESTION = re.compile(r'(tr(y|ies)|cap)\b.{0,40}\b(reset|rais|extend|lift|more)|\b(reset|rais|extend|lift)\w*\b.{0,40}\b(tr(y|ies)|cap)\b', re.I)


def git_rows(spec):
    text = subprocess.run(['git', 'show', spec], cwd=ROOT, capture_output=True, text=True, encoding='utf-8').stdout
    rows = []
    for line in text.splitlines():
        if line.startswith('|'):
            cells = [c.strip() for c in line.strip().strip('|').split('|')]
            if len(cells) >= 5 and cells[0] not in ('id', '---') and not set(cells[0]) <= {'-'}:
                while len(cells) < 7: cells.append('')
                rows.append(cells)
    return rows


def check(path, base, staged=False):
    """Fail (exit 1) when the checklist (staged copy with --staged, else the working file) breaks the work-loop rules relative to `base`."""
    rel = os.path.relpath(path, ROOT).replace(os.sep, '/')
    old = {r[0]: r for r in git_rows(f'{base}:{rel}')}
    errors = []
    changed = []
    for r in (git_rows(f':{rel}') if staged else rows_of(path)):
        o = old.get(r[0])
        if o is None or o != r: changed.append(r[0])
        if o is None: continue
        if tries(r) > tries(o) + 1: errors.append(f'{r[0]}: tries rose {tries(o)} -> {tries(r)}; one cycle adds at most 1')
        if tries(r) < tries(o) and status(r) not in CLOSED: errors.append(f'{r[0]}: tries lowered {tries(o)} -> {tries(r)}; only the user resets tries')
        if status(r) == 'blocked' and status(o) != 'blocked':
            if tries(r) < TRY_CAP and not r[6].startswith('NEEDS:'): errors.append(f'{r[0]}: blocked at tries {tries(r)}; block below the cap ({TRY_CAP}) only for something only the user can supply, written as "NEEDS: <file/hardware/decision>"')
            if o[6].startswith('VISIBLE:'): errors.append(f'{r[0]}: a VISIBLE row may not be blocked; fix the defect')
        if status(r) == 'blocked' and CAP_QUESTION.search(r[6]): errors.append(f'{r[0]}: the blocked question asks to reset/raise the try cap; ask for something only the user can supply (a file, hardware, a product decision) or close the row')
        if status(r) not in CLOSED and status(r) != 'blocked' and not r[6]: errors.append(f'{r[0]}: open row without a next action')
    if len(changed) > 1: errors.append(f'{len(changed)} rows changed ({", ".join(changed)}); commit one row per commit')
    for e in errors: print('CHECK FAIL', e)
    if not errors: print(f'check ok: {len(changed)} row(s) changed vs {base}' + (f' ({changed[0]})' if changed else ''))
    return 1 if errors else 0


def main():
    a = sys.argv[1:]
    if '--check' in a:
        base = a[a.index('--base') + 1] if '--base' in a else 'HEAD'
        files = [a[a.index('--file') + 1]] if '--file' in a else sorted(glob.glob(os.path.join(ROOT, 'docs', 'checklists', '*.md')))
        return max([check(f, base, '--staged' in a) for f in files] or [0])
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
            work = [r for r in opened if status(r) != 'blocked' and ('--visible' not in a or r[6].startswith('VISIBLE:'))]
            if not work and '--visible' in a: print('NO VISIBLE ROW: the visible-only loop is done (goal.md: residue waits for the recomp decision)')
            work.sort(key=lambda r: (not r[6].startswith('VISIBLE:'), tries(r) < TRY_CAP, rows.index(r)))
            if work:
                r = work[0]
                if r[6].startswith('VISIBLE:'): must = ' (VISIBLE: fix the defect this session; a VISIBLE row is never blocked or accepted)'
                elif tries(r) >= TRY_CAP: must = ' (at the try cap: close it as verified/accepted/untestable, or set it blocked with "DECIDE: <numbers>; accept as <cause> or keep open?"; no new tracing)'
                else: must = ''
                print(f'NEXT ROW {r[0]} [{status(r)}, tries {tries(r)}/{TRY_CAP}]{must}\n  what: {r[2]}\n  next: {r[6]}')
            blocked = [r for r in opened if status(r) == 'blocked']
            for r in blocked: print(f'BLOCKED {r[0]}: {r[6]}')
    return 1 if remaining else 0


if __name__ == '__main__':
    sys.exit(main())
