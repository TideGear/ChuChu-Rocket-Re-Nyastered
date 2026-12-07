# Handoff — Dreamcast Puzzle milestone

**Keep this file under 6,000 characters.** State, the work loop, blocked items, backlog and commands only. Evidence goes in `docs/roadmap.md` (one line per change); coverage in `docs/checklists/dc_puzzle.md`. The previous long-form handoff is archived at `docs/archive/handoff_2026-12-06.md`. Search it and the roadmap archive before re-deriving anything.

## Work loop (every session, in order)

1. `tools/audit_totals.py --next` names the row. Work on that row only. Do not switch rows because another looks easier.
2. Read the row's evidence and the decompile at its addresses (`analysis/decomp/dc_1st/1ST_READ.BIN.c`, `tools/shdis.py`) before any capture.
3. Do the row's `next` action. The session ends with the row in exactly one of these states:
   - **closed**: status verified / accepted / untestable, with the evidence and numbers in the row;
   - **progressed**: tries +1, evidence updated, `next` rewritten to the single new action;
   - **blocked**: status blocked, and `next` holds one question for the user.
4. A row at tries 2 must be closed or blocked. No further tracing on it.
5. Commit once per row: code + test + checklist row + one roadmap line, together. Never make a commit that only records notes. Run the full suite first, then push.
6. Report: the row, its new status, and the totals line. Nothing else.

## State (2026-12-06, `44c78cc` + process reset)

- `dc_puzzle.md: 59 rows, 17 closed (28%), 5 verified, 12 not-in-mode, 42 partial`. No change from 2026-12-02 to 2026-12-06 despite ~100 commits; that is why the loop above exists.
- Full suite 31/31; CI green; `main` = `origin/main`; untracked `.vscode/` is the user's: leave it.
- First rows by `--next`: P16 (frame pacing; see the benchmark below), then T8c01c26e (dome crops 27.8–38.3 at age -1 on the current cache: a visible regression or a broken baseline), then the tries-2 rows.
- P16 is a real, visible problem: stage 92 at 1080p runs a median 18.2 ms CPU draw with 428 of 588 frames over budget (2026-12-07, CLEAN). The older 10.27 ms baseline does not reproduce.

## Blocked (needs the user)

- none

## Backlog (outside the milestone; touch only if it blocks a row)

- Mobile Stage Select seam scan; HD Stage Select original-loop pixel check (from P17).
- Challenge angle Stage 2 tick 367 needs aligned Flycast evidence.
- Battle/Challenge launch-body and cursor parity follow-ups (roadmap 2026-11-30..12-02).

## Commands

- Python: `local/tools/windows/python-3.12.10-pillow-12.2.0/python.exe` (plain `python`/`py` is not on PATH).
- Build: `ZIG_GLOBAL_CACHE_DIR="C:/Dev/ChuChu Rocket/local/tools/windows/zig-cache" local/tools/windows/ninja-1.12.1/ninja.exe -j 2 -C build/game-zig ccr input_regression_test` (PowerShell: set `$env:ZIG_GLOBAL_CACHE_DIR` first).
- Full tests: `<python> tools/run_tests.py --assets local/cache/assets` (must be 31/31 or more before a commit).
- Progress: `<python> tools/audit_totals.py --next` and `--list`.
- Parity: `CCR_GPU=1 <python> tools/parity.py local/cache/assets --only <case>` (cases in `tools/parity_manifest.json`). Pass bar: goal.md.
- Port frame: `CCR_GPU=1 CCR_SIZE=640x480 CCR_MODELS=1 CCR_KEYS=<keys> CCR_KEY_TICK=<n> CCR_TICKS=<n> CCR_GLOBAL_TIME=<flycast clock RAM 0x1ae8d8> CCR_SHOT=<bmp> build/game/ccr.exe local/cache/assets puzzle <stage>`. `CCR_KEYS_UP` / `CCR_KEYUP_TICK` release keys.
- Flycast frame: `build/game/flyhost.exe <core dll> <disposable system dir> <disposable save dir> <USA .cue> <frames> <out prefix> [shots] [keys "X@5-7"]`. Core path, BIOS copy and RAM pokes: memory note "Flyhost pokes". `FLYHOST_STATE=<.state>` resumes (frames restart at 0); `FLY_DUMP=1` writes RAM. Existing references: `local/dc_ref/`. Full command lines: search the roadmap archive for `flyhost`. Never use a persistent save dir; never launch visibly.
- Frame timing (PowerShell): `$env:CCR_GPU='1'; $env:CCR_SIZE='1920x1080'; .\tools\quiet.ps1 -Run "build\game\playthrough_test.exe local\cache\assets --stages 92 --look dreamcast --device mouse --time" -Wait 600`. Use backslash paths (it runs through cmd). quiet.ps1 prints CLEAN even if the command failed to start: check that timing output appeared. Never keep TAINTED runs.
- Audio session (S-* rows): voices are already sample-exact (S-voices), so only the trigger frame is open. Flycast: `FLYHOST_WAV=<wav>` (+ `.frames.csv` maps frames to samples; see `docs/audio.md`). Port: `CCR_SFX_LOG=1` prints `sfx cue N at globalTime T` for the same scripted inputs. One session covers every cue row: script Go, place, reject (no stock), Cancel, pause, menu move, resume, clear (Normal 01) and failure (Hard 05).
